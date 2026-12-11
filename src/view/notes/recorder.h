// Zero Notes' engine: the notes folder, the microphone, playback and speech-to-text.
//
// A note is <dir>/<YYYYMMDD-HHMMSS>.wav (16 kHz mono, what the microphone recorded) with, once
// transcribed, <stem>.txt next to it; <stem>.fail marks one the speech engine couldn't do.
// Everything runs as child processes pumped from tick(), so the UI never waits:
//   record:     parecord (PulseAudio / PipeWire), its raw samples written into the .wav here
//   play:       mpv (else paplay), paused with SIGSTOP / SIGCONT, seeking = starting again later
//   transcribe: whisper.cpp's whisper-cli, one note at a time, in the order they were made
// Demo mode (ZNOTES_DEMO=1, or no microphone): made-up levels and transcripts, for the UI.
#pragma once

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <sys/types.h>
#include <vector>

namespace notes {

struct Note {
    std::string stem;            // file name without .wav: 20261203-142233
    std::string path;            // full path without extension
    std::time_t when{0};
    float secs{0};
    std::string text;            // the transcript ("" until done)
    enum class St { Queued, Working, Done, Failed, NoEngine } st{St::Queued};
    int progress{0};             // 0..100 while Working
};

class Engine {
public:
    explicit Engine(std::string dir);
    ~Engine();

    void tick();                               // call often (every frame is fine)
    const std::vector<Note>& notes() const { return notes_; }   // newest first
    void reload();
    bool remove(const std::string& stem);
    void retry(const std::string& stem);       // transcribe it again
    bool set_text(const std::string& stem, const std::string& text);   // the user's edit replaces the words
    std::string dir() const { return dir_; }
    bool demo() const { return demo_; }
    std::string engine_name() const;           // "whisper tiny.en", "demo", "" (none)
    int queued() const;                        // notes waiting or being transcribed

    // recording
    bool rec_start();
    std::string rec_stop(bool keep);           // the new note's stem ("" when discarded)
    bool recording() const { return rec_pid_ > 0 || demo_rec_ || rec_dead_; }
    float rec_secs() const;
    const std::vector<float>& levels() const { return levels_; }   // 0..1, one per 50 ms, newest last
    static constexpr float kMaxSecs = 600;     // ten minutes

    // playing
    bool play(const std::string& stem, float from = 0);
    void pause_toggle();
    void stop();
    bool playing() const { return play_pid_ > 0; }
    bool paused() const { return paused_; }
    float pos() const;
    std::string playing_stem() const { return play_stem_; }

private:
    void scan_transcriber();
    void finish_transcribe(bool ok);
    void pump_rec();
    void fix_wav_header(const std::string& path, uint32_t data_bytes);
    uint32_t level_wav(const std::string& path, uint32_t bytes);

    std::string dir_;
    bool demo_{false};
    std::vector<Note> notes_;

    // recording
    pid_t rec_pid_{-1};
    int rec_fd_{-1};
    FILE* rec_file_{nullptr};
    std::string rec_path_;
    uint32_t rec_bytes_{0};
    uint32_t rec_started_{0};
    bool demo_rec_{false};
    // capture: 0 = parecord (a sound server), 1 = arecord on the hardware, 2 = arecord default
    int rec_way_{0};
    int64_t rec_way_since_{0};
    bool spawn_capture(int way);
    static bool sound_server_up();
public:
    bool last_rec_silent() const { return last_rec_silent_; }   // the mic gave no sound at all
private:
    bool last_rec_silent_{false};
    bool rec_dead_{false};   // every way to record failed: still "recording" (silence) until OK / ESC
    std::vector<float> levels_;
    double acc_sq_{0};
    int acc_n_{0};

    // playing
    pid_t play_pid_{-1};
    std::string play_stem_;
    float play_from_{0};
    uint32_t play_started_{0}, paused_at_{0}, paused_total_{0};
    bool paused_{false};

    // transcribing
    std::string whisper_, model_;
    pid_t tr_pid_{-1};
    int tr_err_fd_{-1};
    std::string tr_stem_, tr_buf_;
    uint32_t tr_started_{0}, tr_next_check_{0};
    uint32_t last_reload_{0};
};

}  // namespace notes
