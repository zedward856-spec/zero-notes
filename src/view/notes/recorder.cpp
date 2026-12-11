// Zero Notes' engine. See recorder.h.
#include "recorder.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

namespace notes {
namespace {

uint32_t now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint32_t>(ts.tv_sec * 1000ull + ts.tv_nsec / 1000000);
}

bool file_exists(const std::string& p) { struct stat st{}; return ::stat(p.c_str(), &st) == 0; }
long file_size(const std::string& p) { struct stat st{}; return ::stat(p.c_str(), &st) == 0 ? st.st_size : -1; }

std::string read_file(const std::string& p) {
    std::ifstream f(p);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

// whisper.cpp writes one line per segment, each starting with a space: one paragraph of text
std::string tidy_transcript(const std::string& raw) {
    std::string out;
    std::istringstream in(raw);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line == "[BLANK_AUDIO]" || line == "(silence)") continue;
        if (!out.empty()) out += ' ';
        out += line;
    }
    return out;
}

std::string find_in_path(const std::string& name) {
    const char* path = std::getenv("PATH");
    if (!path) return "";
    std::stringstream ss(path);
    std::string d;
    while (std::getline(ss, d, ':'))
        if (!d.empty() && access((d + "/" + name).c_str(), X_OK) == 0) return d + "/" + name;
    return "";
}

void write_wav_header(FILE* f, uint32_t data_bytes) {
    auto u32 = [f](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [f](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + data_bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(1); u32(16000); u32(32000); u16(2); u16(16);
    std::fwrite("data", 1, 4, f); u32(data_bytes);
}

std::time_t stem_time(const std::string& stem) {
    std::tm tm{};
    if (std::sscanf(stem.c_str(), "%4d%2d%2d-%2d%2d%2d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6)
        return 0;
    tm.tm_year -= 1900; tm.tm_mon -= 1; tm.tm_isdst = -1;
    return std::mktime(&tm);
}

long mem_available_mb() {
    std::ifstream f("/proc/meminfo");
    std::string k;
    long v = -1;
    while (f >> k) {
        if (k == "MemAvailable:") { f >> v; return v / 1024; }
        f.ignore(256, '\n');
    }
    return -1;
}

const char* kDemoText[] = {
    "Buy more solder wick and two USB-C breakout boards. Check if the Pi deck case still fits the new battery.",
    "Idea for the launcher: hold Enter on an app to see how much memory it is using right now.",
    "Remember to ask Davis about the drop rates before the next update goes out.",
    "Chemistry: review the redox chapter, especially balancing half reactions in acidic solution.",
    "The bus is late again. Twenty minutes so far. Note to self, leave five minutes earlier on Thursdays.",
};

}  // namespace

Engine::Engine(std::string dir) : dir_(std::move(dir)) {
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    const char* demo = std::getenv("ZNOTES_DEMO");
    demo_ = demo && *demo && *demo != '0';
    // the speech engine: whisper.cpp's command-line program and a model
    const char* w = std::getenv("ZNOTES_WHISPER");
    for (const std::string& c : {std::string(w ? w : ""), std::string("/usr/lib/zero-notes/whisper-cli"), find_in_path("whisper-cli")})
        if (!c.empty() && access(c.c_str(), X_OK) == 0) { whisper_ = c; break; }
    const char* home = std::getenv("HOME");
    const std::string mine = std::string(home ? home : "") + "/.local/share/zero-notes/models/";
    const char* m = std::getenv("ZNOTES_MODEL");
    for (const std::string& c : {std::string(m ? m : ""), mine + "ggml-tiny.en.bin", mine + "ggml-base.en.bin",
                                 std::string("/usr/share/zero-notes/models/ggml-tiny.en.bin")})
        if (!c.empty() && file_exists(c)) { model_ = c; break; }
    if (demo_) {
        // a few made-up notes so every screen has something in it (silent audio of the right length)
        DIR* d = opendir(dir_.c_str());
        bool empty = true;
        while (dirent* e = d ? readdir(d) : nullptr) if (std::strstr(e->d_name, ".wav")) { empty = false; break; }
        if (d) closedir(d);
        if (empty) {
            const std::time_t now = std::time(nullptr);
            const struct { int ago_min; int secs; int text; } seed[] = {
                {3, 14, -1}, {50, 42, 0}, {60 * 5, 9, 1}, {60 * 26, 31, 2}, {60 * 24 * 3, 76, 3}, {60 * 24 * 9, 22, 4}};
            for (const auto& s : seed) {
                const std::time_t t = now - s.ago_min * 60;
                char stem[32];
                std::strftime(stem, sizeof stem, "%Y%m%d-%H%M%S", std::localtime(&t));
                const std::string p = dir_ + "/" + stem;
                if (FILE* f = std::fopen((p + ".wav").c_str(), "wb")) {
                    const uint32_t n = static_cast<uint32_t>(s.secs) * 32000;
                    write_wav_header(f, n);
                    std::vector<char> zero(32000, 0);
                    for (int i = 0; i < s.secs; ++i) std::fwrite(zero.data(), 1, zero.size(), f);
                    std::fclose(f);
                }
                if (s.text >= 0) std::ofstream(p + ".txt") << kDemoText[s.text] << "\n";
            }
        }
    }
    reload();
}

Engine::~Engine() {
    if (recording()) rec_stop(true);
    stop();
    if (tr_pid_ > 0) { kill(tr_pid_, SIGTERM); waitpid(tr_pid_, nullptr, 0); }
    if (tr_err_fd_ >= 0) close(tr_err_fd_);
}

std::string Engine::engine_name() const {
    if (demo_) return "demo";
    if (whisper_.empty() || model_.empty()) return "";
    std::string m = std::filesystem::path(model_).filename().string();
    if (m.rfind("ggml-", 0) == 0) m = m.substr(5);
    if (m.size() > 4 && m.compare(m.size() - 4, 4, ".bin") == 0) m.resize(m.size() - 4);
    return "whisper " + m;
}

int Engine::queued() const {
    int n = 0;
    for (const auto& x : notes_) n += x.st == Note::St::Queued || x.st == Note::St::Working;
    return n;
}

void Engine::reload() {
    last_reload_ = now_ms();
    std::vector<Note> out;
    DIR* d = opendir(dir_.c_str());
    while (dirent* e = d ? readdir(d) : nullptr) {
        std::string n = e->d_name;
        if (n.size() < 5 || n.compare(n.size() - 4, 4, ".wav")) continue;
        Note x;
        x.stem = n.substr(0, n.size() - 4);
        x.path = dir_ + "/" + x.stem;
        x.when = stem_time(x.stem);
        if (!x.when) continue;
        const long sz = file_size(x.path + ".wav");
        x.secs = sz > 44 ? static_cast<float>(sz - 44) / 32000.f : 0;
        if (file_exists(x.path + ".txt")) { x.st = Note::St::Done; x.text = tidy_transcript(read_file(x.path + ".txt")); }
        else if (file_exists(x.path + ".fail")) x.st = Note::St::Failed;
        else if (x.stem == tr_stem_) { x.st = Note::St::Working; }
        else if (!demo_ && (whisper_.empty() || model_.empty())) x.st = Note::St::NoEngine;
        // keep the progress of the one being worked on
        for (const auto& old : notes_) if (old.stem == x.stem && x.st == Note::St::Working) x.progress = old.progress;
        out.push_back(std::move(x));
    }
    if (d) closedir(d);
    std::sort(out.begin(), out.end(), [](const Note& a, const Note& b) { return a.when > b.when; });
    notes_ = std::move(out);
}

bool Engine::remove(const std::string& stem) {
    if (play_stem_ == stem) stop();
    if (tr_stem_ == stem && tr_pid_ > 0) { kill(tr_pid_, SIGTERM); }
    const std::string p = dir_ + "/" + stem;
    const bool ok = ::unlink((p + ".wav").c_str()) == 0;
    ::unlink((p + ".txt").c_str());
    ::unlink((p + ".fail").c_str());
    reload();
    return ok;
}

bool Engine::set_text(const std::string& stem, const std::string& text) {
    const std::string p = dir_ + "/" + stem;
    if (stem == tr_stem_) return false;                       // still being written out
    {
        std::ofstream f(p + ".txt.new");
        if (!f) return false;
        f << text << "\n";
        if (!f) return false;
    }
    if (::rename((p + ".txt.new").c_str(), (p + ".txt").c_str()) != 0) return false;   // whole or nothing
    ::unlink((p + ".fail").c_str());
    reload();
    return true;
}

void Engine::retry(const std::string& stem) {
    const std::string p = dir_ + "/" + stem;
    ::unlink((p + ".txt").c_str());
    ::unlink((p + ".fail").c_str());
    reload();
}

// ---- recording --------------------------------------------------------------------------------
bool Engine::rec_start() {
    if (recording()) return true;
    stop();
    levels_.clear();
    acc_sq_ = 0; acc_n_ = 0;
    rec_bytes_ = 0;
    rec_started_ = now_ms();
    const std::time_t t = std::time(nullptr);
    char stem[32];
    std::strftime(stem, sizeof stem, "%Y%m%d-%H%M%S", std::localtime(&t));
    rec_path_ = dir_ + "/" + stem;
    rec_file_ = std::fopen((rec_path_ + ".wav.part").c_str(), "wb");
    if (!rec_file_) return false;
    write_wav_header(rec_file_, 0);
    last_rec_silent_ = false;
    // demo mode still records for real (only the words are made up); ZNOTES_FAKE_MIC fakes the sound too
    if (std::getenv("ZNOTES_FAKE_MIC")) { demo_rec_ = true; return true; }
    // a sound server (PulseAudio / PipeWire) first; without one, straight from the hardware
    for (int way = sound_server_up() ? 0 : 1; way <= 2; ++way)
        if (spawn_capture(way)) return true;
    if (find_in_path("parecord").empty() && find_in_path("arecord").empty()) { demo_rec_ = true; return true; }
    return false;
}

// Is a PulseAudio / PipeWire server there to answer parecord?
bool Engine::sound_server_up() {
    if (find_in_path("parecord").empty()) return false;
    const char* rt = std::getenv("XDG_RUNTIME_DIR");
    std::string dir = rt && *rt ? rt : "/run/user/" + std::to_string(getuid());
    struct stat st;
    return ::stat((dir + "/pulse/native").c_str(), &st) == 0;
}

// The first sound card that can record, as an ALSA device: "plughw:CARD=ES8389Audio,DEV=0".
static std::string capture_device() {
    for (int c = 0; c < 8; ++c) {
        const std::string base = "/proc/asound/card" + std::to_string(c);
        std::ifstream idf(base + "/id");
        std::string id;
        if (!(idf >> id)) continue;
        for (int d = 0; d < 8; ++d) {
            struct stat st;
            if (::stat((base + "/pcm" + std::to_string(d) + "c").c_str(), &st) == 0)
                return "plughw:CARD=" + id + ",DEV=" + std::to_string(d);
        }
    }
    return "";
}

bool Engine::spawn_capture(int way) {
    const std::string tool = find_in_path(way == 0 ? "parecord" : "arecord");
    if (tool.empty()) return false;
    const std::string dev = way == 1 ? capture_device() : "";
    if (way == 1 && dev.empty()) return false;
    int p[2];
    if (pipe(p) != 0) return false;
    const pid_t pid = fork();
    if (pid == 0) {
        dup2(p[1], 1);
        close(p[0]); close(p[1]);
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 2); }
        if (way == 0)
            execl(tool.c_str(), "parecord", "--raw", "--format=s16le", "--rate=16000", "--channels=1",
                  "--latency-msec=40", "--client-name=Zero Notes", "--stream-name=Recording", static_cast<char*>(nullptr));
        else if (way == 1)
            execl(tool.c_str(), "arecord", "-q", "-D", dev.c_str(), "-t", "raw", "-f", "S16_LE", "-r", "16000", "-c", "1", "-",
                  static_cast<char*>(nullptr));
        else
            execl(tool.c_str(), "arecord", "-q", "-t", "raw", "-f", "S16_LE", "-r", "16000", "-c", "1", "-", static_cast<char*>(nullptr));
        _exit(127);
    }
    close(p[1]);
    if (pid < 0) { close(p[0]); return false; }
    rec_pid_ = pid;
    rec_fd_ = p[0];
    rec_way_ = way;
    rec_way_since_ = now_ms();
    fcntl(rec_fd_, F_SETFL, fcntl(rec_fd_, F_GETFL) | O_NONBLOCK);
    return true;
}

void Engine::pump_rec() {
    if (demo_rec_) {
        // a voice-like envelope: syllables of different loudness with little pauses
        const uint32_t want = static_cast<uint32_t>(rec_secs() * 20);
        while (levels_.size() < want) {
            const float t = levels_.size() * 0.05f;
            float v = 0.35f + 0.3f * std::sin(t * 7.1f) * std::sin(t * 2.3f) + 0.15f * std::sin(t * 23.f);
            if (std::fmod(t, 3.1f) > 2.6f) v *= 0.12f;
            levels_.push_back(std::clamp(v, 0.02f, 1.f));
            std::vector<char> zero(1600, 0);
            if (rec_file_) std::fwrite(zero.data(), 1, zero.size(), rec_file_);
            rec_bytes_ += 1600;
        }
        return;
    }
    if (rec_fd_ < 0) return;
    // the way it records died before any sound came (no server, device busy...): try the next way
    if (rec_bytes_ == 0 && rec_pid_ > 0 && waitpid(rec_pid_, nullptr, WNOHANG) == rec_pid_) {
        close(rec_fd_);
        rec_fd_ = -1;
        rec_pid_ = -1;
        for (int way = rec_way_ + 1; way <= 2; ++way)
            if (spawn_capture(way)) return;
        last_rec_silent_ = true;
        rec_dead_ = true;
        return;
    }
    char buf[8192];
    for (;;) {
        const ssize_t n = read(rec_fd_, buf, sizeof buf);
        if (n <= 0) break;
        if (rec_file_) std::fwrite(buf, 1, static_cast<size_t>(n), rec_file_);
        rec_bytes_ += static_cast<uint32_t>(n);
        const auto* s = reinterpret_cast<const int16_t*>(buf);
        for (ssize_t i = 0; i < n / 2; ++i) {
            acc_sq_ += static_cast<double>(s[i]) * s[i];
            if (++acc_n_ == 800) {   // 50 ms
                const double rms = std::sqrt(acc_sq_ / acc_n_) / 32768.0;
                const double db = 20 * std::log10(std::max(rms, 1e-6));
                // the CardputerZero's mic is quiet: speech arrives around -55..-40 dBFS, the room
                // around -70, so the meter's range is -68 dB (nothing) to -32 dB (full height)
                levels_.push_back(static_cast<float>(std::clamp((db + 68) / 36, 0.0, 1.0)));
                acc_sq_ = 0; acc_n_ = 0;
            }
        }
    }
    if (levels_.size() > 4000) levels_.erase(levels_.begin(), levels_.begin() + 1000);
}

float Engine::rec_secs() const { return recording() ? (now_ms() - rec_started_) / 1000.f : 0; }

void Engine::fix_wav_header(const std::string& path, uint32_t data_bytes) {
    if (FILE* f = std::fopen(path.c_str(), "r+b")) {
        write_wav_header(f, data_bytes);
        std::fclose(f);
    }
}

// Auto-level a finished recording: the click the microphone makes as it opens (the first 120 ms)
// goes, then the whole note is raised so its speech sits at a normal level (the loudest tenth of
// its 50 ms pieces around -20 dBFS), at most +30 dB, with a soft limiter so peaks never clip.
// Returns the new size of the sound data. Measured on a CardputerZero: speech came in at -55..-45.
uint32_t Engine::level_wav(const std::string& path, uint32_t bytes) {
    FILE* f = std::fopen(path.c_str(), "r+b");
    if (!f) return bytes;
    std::vector<int16_t> s(bytes / 2);
    std::fseek(f, 44, SEEK_SET);
    const size_t n = std::fread(s.data(), 2, s.size(), f);
    s.resize(n);
    const size_t skip = std::min<size_t>(s.size(), 16000 * 12 / 100);
    s.erase(s.begin(), s.begin() + static_cast<long>(skip));
    std::vector<double> rms;
    for (size_t i = 0; i + 800 <= s.size(); i += 800) {
        double acc = 0;
        for (size_t k = i; k < i + 800; ++k) acc += static_cast<double>(s[k]) * s[k];
        rms.push_back(std::sqrt(acc / 800) / 32768.0);
    }
    double gain = 1;
    if (!rms.empty()) {
        std::vector<double> sorted = rms;
        std::sort(sorted.begin(), sorted.end());
        const double loud = sorted[sorted.size() * 9 / 10];          // the loudest tenth: the speech
        if (loud > 1e-5) gain = std::clamp(0.1 / loud, 1.0, 31.6);   // -20 dBFS, at most +30 dB
    }
    if (gain > 1.01) {
        for (auto& v : s) {
            double x = v * gain / 32768.0;
            const double a = std::fabs(x);
            if (a > 0.7) x = (x > 0 ? 1 : -1) * (0.7 + 0.3 * std::tanh((a - 0.7) / 0.3));   // soft knee
            v = static_cast<int16_t>(std::lround(std::clamp(x, -1.0, 1.0) * 32767));
        }
    }
    std::fseek(f, 44, SEEK_SET);
    std::fwrite(s.data(), 2, s.size(), f);
    std::fclose(f);
    const uint32_t out = static_cast<uint32_t>(s.size() * 2);
    if (out < bytes && ::truncate(path.c_str(), 44 + out) != 0) std::perror("truncate");
    return out;
}

std::string Engine::rec_stop(bool keep) {
    if (!recording()) return "";
    if (rec_pid_ > 0) {
        kill(rec_pid_, SIGTERM);
        pump_rec();
        waitpid(rec_pid_, nullptr, 0);
        pump_rec();
    }
    if (rec_fd_ >= 0) close(rec_fd_);
    rec_fd_ = -1; rec_pid_ = -1; demo_rec_ = false; rec_dead_ = false;
    if (rec_file_) std::fclose(rec_file_);
    rec_file_ = nullptr;
    const std::string part = rec_path_ + ".wav.part";
    if (keep && rec_bytes_ == 0 && now_ms() - rec_started_ > 1000) last_rec_silent_ = true;
    if (!keep || rec_bytes_ < 16000) {          // under half a second: nothing worth keeping
        ::unlink(part.c_str());
        reload();
        return "";
    }
    rec_bytes_ = level_wav(part, rec_bytes_);
    fix_wav_header(part, rec_bytes_);
    ::rename(part.c_str(), (rec_path_ + ".wav").c_str());
    reload();
    return std::filesystem::path(rec_path_).filename().string();
}

// ---- playing ----------------------------------------------------------------------------------
bool Engine::play(const std::string& stem, float from) {
    stop();
    const std::string wav = dir_ + "/" + stem + ".wav";
    if (!file_exists(wav)) return false;
    char start[32];
    std::snprintf(start, sizeof start, "--start=%.2f", std::max(0.f, from));
    play_pid_ = fork();
    if (play_pid_ == 0) {
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        if (!std::getenv("ZNOTES_DEMO_SILENT"))
            execlp("mpv", "mpv", "--no-video", "--no-terminal", "--really-quiet", "--no-config", start, wav.c_str(), static_cast<char*>(nullptr));
        if (!std::getenv("ZNOTES_DEMO_SILENT"))
            execlp("paplay", "paplay", wav.c_str(), static_cast<char*>(nullptr));
        execlp("sleep", "sleep", "3600", static_cast<char*>(nullptr));   // no player: the UI still moves
        _exit(127);
    }
    if (play_pid_ < 0) { play_pid_ = -1; return false; }
    play_stem_ = stem;
    play_from_ = std::max(0.f, from);
    play_started_ = now_ms();
    paused_ = false; paused_total_ = 0;
    return true;
}

void Engine::pause_toggle() {
    if (play_pid_ <= 0) return;
    if (paused_) { kill(play_pid_, SIGCONT); paused_total_ += now_ms() - paused_at_; paused_ = false; }
    else { kill(play_pid_, SIGSTOP); paused_at_ = now_ms(); paused_ = true; }
}

void Engine::stop() {
    if (play_pid_ > 0) {
        if (paused_) kill(play_pid_, SIGCONT);
        kill(play_pid_, SIGTERM);
        waitpid(play_pid_, nullptr, 0);
    }
    play_pid_ = -1; paused_ = false; play_stem_.clear();
}

float Engine::pos() const {
    if (play_pid_ <= 0) return 0;
    const uint32_t now = paused_ ? paused_at_ : now_ms();
    return play_from_ + (now - play_started_ - paused_total_) / 1000.f;
}

// ---- transcribing -----------------------------------------------------------------------------
void Engine::scan_transcriber() {
    if (tr_pid_ > 0 || !tr_stem_.empty() || recording()) return;   // one at a time; not while recording
    const Note* next = nullptr;
    for (auto it = notes_.rbegin(); it != notes_.rend(); ++it)    // the oldest waiting one first
        if (it->st == Note::St::Queued) { next = &*it; break; }
    if (!next) return;
    if (demo_) { tr_stem_ = next->stem; tr_started_ = now_ms(); reload(); return; }
    if (whisper_.empty() || model_.empty()) return;
    // whisper tiny peaked at 61 MB on a CardputerZero: wait while the desktop or a browser has the memory
    const long avail = mem_available_mb();
    if (avail >= 0 && avail < 90) return;
    int p[2];
    if (pipe(p) != 0) return;
    tr_stem_ = next->stem;
    const std::string wav = next->path + ".wav", out = next->path;
    tr_pid_ = fork();
    if (tr_pid_ == 0) {
        dup2(p[1], 2);
        close(p[0]); close(p[1]);
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); }
        nice(10);                                  // the UI and the recorder come first
        // greedy decoding (-bs 1 -bo 1) + flash attention: measured on a CardputerZero, 12 s for an
        // 11 s clip with the same words as the default beam search (37 s)
        execl(whisper_.c_str(), "whisper-cli", "-m", model_.c_str(), "-f", wav.c_str(), "-l", "en", "-t", "4",
              "-bs", "1", "-bo", "1", "-fa", "-otxt", "-of", out.c_str(), "-pp", "-np", static_cast<char*>(nullptr));
        _exit(127);
    }
    close(p[1]);
    if (tr_pid_ < 0) { close(p[0]); tr_pid_ = -1; tr_stem_.clear(); return; }
    tr_err_fd_ = p[0];
    fcntl(tr_err_fd_, F_SETFL, fcntl(tr_err_fd_, F_GETFL) | O_NONBLOCK);
    tr_buf_.clear();
    tr_started_ = now_ms();
    reload();
}

void Engine::finish_transcribe(bool ok) {
    const std::string p = dir_ + "/" + tr_stem_;
    if (!ok || !file_exists(p + ".txt")) {
        ::unlink((p + ".txt").c_str());
        if (file_exists(p + ".wav")) std::ofstream(p + ".fail") << "speech engine failed\n";
    }
    if (tr_err_fd_ >= 0) close(tr_err_fd_);
    tr_err_fd_ = -1; tr_pid_ = -1; tr_stem_.clear();
    reload();
}

void Engine::tick() {
    if (recording()) pump_rec();
    // the player ended by itself
    if (play_pid_ > 0) {
        int st = 0;
        if (waitpid(play_pid_, &st, WNOHANG) == play_pid_) { play_pid_ = -1; paused_ = false; play_stem_.clear(); }
        else {
            for (const auto& n : notes_)
                if (n.stem == play_stem_ && pos() > n.secs + 0.5f) { stop(); break; }
        }
    }
    // transcription
    const uint32_t now = now_ms();
    if (demo_ && !tr_stem_.empty()) {
        const int pct = static_cast<int>((now - tr_started_) / 40);     // four seconds
        for (auto& n : notes_) if (n.stem == tr_stem_) n.progress = std::min(pct, 100);
        if (pct >= 100) {
            std::ofstream(dir_ + "/" + tr_stem_ + ".txt")
                << "(Demo text) This is where your words appear once Zero Notes has written the recording out. "
                   "On the CardputerZero, whisper does this part, a little after you stop recording.\n";
            tr_stem_.clear();
            reload();
        }
    } else if (tr_pid_ > 0) {
        char buf[1024];
        ssize_t n;
        while ((n = read(tr_err_fd_, buf, sizeof buf)) > 0) tr_buf_.append(buf, static_cast<size_t>(n));
        // "whisper_print_progress_callback: progress =  45%"
        // whisper reports progress per 30 s window (a short note: only "100%" at the end), so between
        // its reports the bar follows the time: about 1.1 x the note's length + 4 s to load
        int pct = 0;
        size_t at = tr_buf_.rfind("progress =");
        if (at != std::string::npos) pct = std::atoi(tr_buf_.c_str() + at + 10);
        for (auto& x : notes_)
            if (x.stem == tr_stem_) {
                const float expect = 4.f + 1.1f * x.secs;
                const int est = static_cast<int>(95.f * std::min(1.f, (now - tr_started_) / 1000.f / expect));
                x.progress = std::clamp(std::max(pct, est), 0, 100);
            }
        if (tr_buf_.size() > 16384) tr_buf_.erase(0, tr_buf_.size() - 4096);
        int st = 0;
        if (waitpid(tr_pid_, &st, WNOHANG) == tr_pid_) finish_transcribe(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    }
    if (now >= tr_next_check_) {
        tr_next_check_ = now + 1000;
        scan_transcriber();
    }
    if (now - last_reload_ > 5000 && !recording()) reload();   // notes added or removed by hand
}

}  // namespace notes
