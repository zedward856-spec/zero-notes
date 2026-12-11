// Zero Notes' screens, in the Optic look of the CardputerZero launcher: black, white pills, one
// bitmap font family (Terminus: every letter one solid colour), red only while recording.
#include "notes_ui.h"

#include "../velvet/keys.h"
#include "../velvet/sound.h"
#include "clock_font.h"

#include <png.h>
#include <unistd.h>

#include "src/libs/freetype/lv_freetype.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>

extern const lv_font_t velvet_ter_12;
extern const lv_font_t velvet_ter_b14;
extern const lv_font_t velvet_ter_b16;
extern const lv_font_t velvet_ter_b18;

namespace notes {
namespace {

constexpr int W = 320, H = 170;
constexpr uint32_t kBg = 0x000000, kInk = 0xFFFFFF, kDim = 0x8C8C8C, kFaint = 0x2C2C2C, kPill = 0x1C1C1C;
constexpr uint32_t kRed = 0xFF3B30, kRedDim = 0x5A1512;
constexpr int kTop = 26, kRowH = 30, kRows = 4, kHintY = 153;

lv_font_t g_f12, g_f14, g_f16, g_f18;
bool g_fonts_ready = false;

lv_font_t* ft_load(const std::vector<const char*>& paths, uint32_t px) {
    for (const char* p : paths)
        if (access(p, R_OK) == 0)
            if (lv_font_t* f = lv_freetype_font_create(p, LV_FREETYPE_FONT_RENDER_MODE_BITMAP, px, LV_FREETYPE_FONT_STYLE_NORMAL))
                return f;
    return nullptr;
}

// Terminus holds printable ASCII; anything else falls back to DejaVu Sans Mono (bitmap mode)
void init_fonts() {
    if (g_fonts_ready) return;
    g_fonts_ready = true;
    g_f12 = velvet_ter_12; g_f14 = velvet_ter_b14; g_f16 = velvet_ter_b16; g_f18 = velvet_ter_b18;
    const std::vector<const char*> mono = {"/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
                                           "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"};
    lv_font_t* bases[] = {&g_f12, &g_f14, &g_f16, &g_f18};
    const uint32_t sizes[] = {12, 14, 16, 18};
    for (int i = 0; i < 4; ++i)
        if (lv_font_t* m = ft_load(mono, sizes[i])) bases[i]->fallback = m;
}
const lv_font_t* F12() { return &g_f12; }
const lv_font_t* F14() { return &g_f14; }
const lv_font_t* F16() { return &g_f16; }
const lv_font_t* F18() { return &g_f18; }

lv_color_t C(uint32_t h) { return lv_color_hex(h); }

uint32_t u8next(const std::string& s, size_t& i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
    if (n < 0 || i + n >= s.size() + (n ? 0 : 1)) { ++i; return n == 0 ? c : 0xFFFD; }
    uint32_t cp = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
    for (int k = 1; k <= n; ++k) {
        const unsigned char d = static_cast<unsigned char>(s[i + k]);
        if ((d & 0xC0) != 0x80) { ++i; return 0xFFFD; }
        cp = cp << 6 | (d & 0x3F);
    }
    i += 1 + n;
    return cp;
}

int tw(const lv_font_t* f, const std::string& s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) {
        const uint32_t c = u8next(s, i);
        size_t j = i;
        const uint32_t nx = j < s.size() ? u8next(s, j) : 0;
        w += static_cast<int>(lv_font_get_glyph_width(f, c, nx));
    }
    return w;
}

void fill(lv_layer_t* l, int x, int y, int w, int h, uint32_t col, lv_opa_t opa) {
    if (w <= 0 || h <= 0) return;
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_color = C(col);
    r.bg_opa = opa;
    const lv_area_t a{x, y, x + w - 1, y + h - 1};
    lv_draw_rect(l, &r, &a);
}

// How far in the rounded corner starts on row `dy` (0 = the top row) of a corner of radius r:
// a pixel is drawn when its centre is inside the circle, so every pixel shown is the full colour.
// (LVGL's own rounded rectangles soften the curve with dimmer pixels, even with anti-aliasing off.)
int corner_inset(int r, int dy) {
    const float cy = r - (dy + 0.5f);                     // from the circle's centre to this row's centre
    const float half = std::sqrt(std::max(0.f, static_cast<float>(r) * r - cy * cy));
    return std::max(0, static_cast<int>(std::ceil(r - half - 0.5f)));
}

void box(lv_layer_t* l, int x, int y, int w, int h, uint32_t col, int radius = 0, lv_opa_t opa = LV_OPA_COVER) {
    if (w <= 0 || h <= 0) return;
    radius = std::min(radius, std::min(w, h) / 2);
    if (radius <= 0) { fill(l, x, y, w, h, col, opa); return; }
    for (int dy = 0; dy < radius; ++dy) {                 // the curved rows, top and bottom
        const int in = corner_inset(radius, dy);
        fill(l, x + in, y + dy, w - 2 * in, 1, col, opa);
        fill(l, x + in, y + h - 1 - dy, w - 2 * in, 1, col, opa);
    }
    fill(l, x, y + radius, w, h - 2 * radius, col, opa);  // the straight middle
}

// a rounded outline: the shape in its colour, then the inside again in the background
void frame(lv_layer_t* l, int x, int y, int w, int h, uint32_t col, int radius, int bw = 1, uint32_t inside = 0x000000) {
    box(l, x, y, w, h, col, radius);
    box(l, x + bw, y + bw, w - 2 * bw, h - 2 * bw, inside, std::max(0, radius - bw));
}

void text(lv_layer_t* l, int x, int y, const std::string& s, const lv_font_t* f, uint32_t col) {
    if (s.empty()) return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.color = C(col);
    d.font = f;
    d.text = s.c_str();
    d.text_local = 1;
    const lv_area_t a{x, y, x + tw(f, s) + 2, y + lv_font_get_line_height(f)};
    lv_draw_label(l, &d, &a);
}
void text_r(lv_layer_t* l, int right, int y, const std::string& s, const lv_font_t* f, uint32_t col) { text(l, right - tw(f, s), y, s, f, col); }
void text_c(lv_layer_t* l, int cx, int y, const std::string& s, const lv_font_t* f, uint32_t col) { text(l, cx - tw(f, s) / 2, y, s, f, col); }

// cut to width, "..." at the end when it had to be cut
std::string fit(const lv_font_t* f, const std::string& s, int w) {
    if (tw(f, s) <= w) return s;
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const size_t at = i;
        u8next(s, i);
        if (tw(f, s.substr(0, i) + "...") > w) return s.substr(0, at) + "...";
        out = s.substr(0, i);
    }
    return out;
}

// word wrap to width (long words are broken)
std::vector<std::string> wrap(const lv_font_t* f, const std::string& s, int w) {
    std::vector<std::string> lines;
    std::string line, word;
    auto push_word = [&]() {
        if (word.empty()) return;
        const std::string t = line.empty() ? word : line + " " + word;
        if (tw(f, t) <= w) { line = t; word.clear(); return; }
        if (!line.empty()) { lines.push_back(line); line.clear(); }
        while (tw(f, word) > w) {           // a word wider than the line
            size_t i = 0, cut = 0;
            while (i < word.size()) { size_t j = i; u8next(word, j); if (tw(f, word.substr(0, j)) > w) break; cut = i = j; }
            if (!cut) cut = 1;
            lines.push_back(word.substr(0, cut));
            word.erase(0, cut);
        }
        line = word;
        word.clear();
    };
    for (char c : s) {
        if (c == ' ' || c == '\n') { push_word(); if (c == '\n') { lines.push_back(line); line.clear(); } }
        else word += c;
    }
    push_word();
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// Word wrap that remembers where each line is in the text ([start, end) byte ranges; the space a
// line was broken at belongs to no line), so a cursor can be placed and moved up and down.
std::vector<std::pair<size_t, size_t>> layout(const lv_font_t* f, const std::string& s, int w) {
    std::vector<std::pair<size_t, size_t>> out;
    size_t i = 0;
    while (true) {
        size_t end = i, last_space = std::string::npos;
        int width = 0;
        while (end < s.size() && s[end] != '\n') {
            size_t nx = end;
            const uint32_t c = u8next(s, nx);
            const int cw = static_cast<int>(lv_font_get_glyph_width(f, c, 0));
            if (width + cw > w) break;
            if (c == ' ') last_space = end;
            width += cw;
            end = nx;
        }
        if (end < s.size() && s[end] != '\n') {             // the line is full
            if (last_space != std::string::npos && last_space > i) { out.push_back({i, last_space}); i = last_space + 1; }
            else { out.push_back({i, end}); i = end; }       // one long word: broken where it fills
            continue;
        }
        out.push_back({i, end});
        if (end >= s.size()) break;
        i = end + 1;                                          // past the newline
    }
    return out;
}

int cursor_line(const std::vector<std::pair<size_t, size_t>>& lines, size_t cur) {
    int li = 0;
    for (int k = 0; k < static_cast<int>(lines.size()); ++k)
        if (lines[k].first <= cur) li = k;
    return li;
}

std::string mmss(float secs) {
    const int s = std::max(0, static_cast<int>(secs + 0.5f));
    char b[16];
    std::snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60);
    return b;
}

// "Today 14:22", "Yesterday 09:10", "Mon 14:22", "Nov 28 14:22"
std::string when(std::time_t t) {
    std::tm a{}, now{};
    localtime_r(&t, &a);
    const std::time_t n = std::time(nullptr);
    localtime_r(&n, &now);
    char hm[8];
    std::strftime(hm, sizeof hm, "%H:%M", &a);
    std::tm day0 = now;
    day0.tm_hour = day0.tm_min = day0.tm_sec = 0;
    const std::time_t midnight = std::mktime(&day0);
    char b[32];
    if (t >= midnight) return std::string("Today ") + hm;
    if (t >= midnight - 86400) return std::string("Yesterday ") + hm;
    if (t >= midnight - 6 * 86400) { std::strftime(b, sizeof b, "%a ", &a); return b + std::string(hm); }
    std::strftime(b, sizeof b, "%b %-d ", &a);
    return b + std::string(hm);
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// numbers in the Optic launcher's clock font (Play, pre-rendered 1-bit glyphs: every pixel full colour)
void clock_text(lv_layer_t* layer, const std::string& s, int32_t cx, int32_t y, uint32_t col) {
    auto find = [](char c) -> const ClockGlyph* {
        for (const ClockGlyph& g : kClockGlyphs) if (g.ch == c) return &g;
        return nullptr;
    };
    int32_t width = 0;
    for (char c : s) if (const ClockGlyph* g = find(c)) width += g->adv;
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_color = C(col);
    int32_t pen = cx - width / 2;
    for (char c : s) {
        const ClockGlyph* g = find(c);
        if (!g) continue;
        const int32_t stride = (g->w + 7) / 8;
        auto bit = [&](int32_t x, int32_t yy) { return (g->bits[yy * stride + x / 8] >> (7 - x % 8)) & 1; };
        for (int32_t py = 0; py < g->h; ++py) {
            for (int32_t px = 0; px < g->w; ++px) {
                if (!bit(px, py)) continue;
                int32_t run = 1;   // a run of set pixels on this row: one rectangle
                while (px + run < g->w && bit(px + run, py)) ++run;
                const int32_t x0 = pen + g->x + px, y0 = y + g->y + py;
                const lv_area_t a{x0, y0, x0 + run - 1, y0};
                lv_draw_rect(layer, &r, &a);
                px += run - 1;
            }
        }
        pen += g->adv;
    }
}

bool is_up(uint32_t k) { return k == LV_KEY_UP || k == ';' || k == 'f' || k == 'F'; }
bool is_down(uint32_t k) { return k == LV_KEY_DOWN || k == '.' || k == 'x' || k == 'X'; }
bool is_left(uint32_t k) { return k == LV_KEY_LEFT || k == ',' || k == 'z' || k == 'Z'; }
bool is_right(uint32_t k) { return k == LV_KEY_RIGHT || k == '/' || k == 'c' || k == 'C'; }
bool is_enter(uint32_t k) { return k == LV_KEY_ENTER || k == '\r' || k == '\n'; }
bool is_back(uint32_t k) { return k == LV_KEY_BACKSPACE || k == 8 || k == 127; }

// a microphone: capsule, cradle and stand
void mic_icon(lv_layer_t* l, int cx, int cy, int s, uint32_t col) {
    box(l, cx - 3 * s, cy - 7 * s, 6 * s, 11 * s, col, 3 * s);
    frame(l, cx - 5 * s, cy - 2 * s, 10 * s, 9 * s, col, 5 * s, std::max(1, s));
    box(l, cx - 5 * s, cy - 3 * s, 10 * s, 4 * s, kBg);          // open top of the cradle
    box(l, cx - 3 * s, cy - 7 * s, 6 * s, 11 * s, col, 3 * s);
    box(l, cx - s / 2 - (s == 1 ? 0 : 0), cy + 7 * s, std::max(1, s), 3 * s, col);
    box(l, cx - 3 * s, cy + 10 * s, 6 * s, std::max(1, s), col);
}

bool write_png(const std::string& path, lv_draw_buf_t* snap) {
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    if (!png || !info || setjmp(png_jmpbuf(png))) {
        if (png) png_destroy_write_struct(&png, info ? &info : nullptr);
        std::fclose(fp);
        return false;
    }
    const auto w = snap->header.w, h = snap->header.h;
    png_init_io(png, fp);
    png_set_IHDR(png, info, w, h, 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    std::vector<uint8_t> row(w * 4);
    const auto* src = static_cast<const uint8_t*>(snap->data);
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* s = src + y * snap->header.stride;
        for (uint32_t x = 0; x < w; ++x) {
            row[x * 4 + 0] = s[x * 4 + 2];
            row[x * 4 + 1] = s[x * 4 + 1];
            row[x * 4 + 2] = s[x * 4 + 0];
            row[x * 4 + 3] = 255;
        }
        png_write_row(png, row.data());
    }
    png_write_end(png, nullptr);
    png_destroy_write_struct(&png, &info);
    std::fclose(fp);
    return true;
}

std::string notes_dir() {
    if (const char* d = std::getenv("ZNOTES_DIR"); d && *d) return d;
    if (const char* demo = std::getenv("ZNOTES_DEMO"); demo && *demo && *demo != '0') return "/tmp/zero-notes-demo";
    const char* home = std::getenv("HOME");
    return std::string(home ? home : "/tmp") + "/Notes/Audio";
}

std::string conf_dir() {
    const char* home = std::getenv("HOME");
    return std::string(home ? home : "/tmp") + "/.config/zero-notes";
}

}  // namespace

NotesUI::NotesUI(QuitFn quit, void* quit_user, lv_display_t* display) : quit_(quit), quit_user_(quit_user), display_(display) {}

NotesUI::~NotesUI() {
    if (shot_timer_) lv_timer_delete(shot_timer_);
    if (timer_) lv_timer_delete(timer_);
}

void NotesUI::build() {
    init_fonts();
    // every pixel in its full colour: rounded corners and circles without dimmer edge pixels
    if (display_) lv_display_set_antialiasing(display_, false);
    root_ = lv_obj_create(nullptr);
    lv_obj_remove_style_all(root_);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(root_, C(kBg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_screen_load(root_);
    canvas_ = lv_obj_create(root_);
    lv_obj_remove_style_all(canvas_);
    lv_obj_set_size(canvas_, W, H);
    lv_obj_remove_flag(canvas_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(canvas_, [](lv_event_t* e) {
        static_cast<NotesUI*>(lv_event_get_user_data(e))->draw(lv_event_get_layer(e));
    }, LV_EVENT_DRAW_MAIN, this);
    eng_ = std::make_unique<Engine>(notes_dir());
    snd_ = std::make_unique<velvet::Sound>();
    snd_->set_gain(0.6f);
    snd_->set_enabled(access((conf_dir() + "/sound-on").c_str(), F_OK) == 0);   // M turns it on
    timer_ = lv_timer_create(tick_cb, 33, this);
    go(Scr::List);
}

void NotesUI::sfx(velvet::Sfx s) { if (snd_ && !eng_->recording()) snd_->play(s); }

void NotesUI::toast(const std::string& t, uint32_t ms) {
    toast_ = t;
    toast_until_ = lv_tick_get() + ms;
}

void NotesUI::go(Scr s) {
    scr_ = s;
    scr_since_ = lv_tick_get();
    text_top_ = 0;
    confirm_ = false;
}

void NotesUI::tick_cb(lv_timer_t* t) { static_cast<NotesUI*>(lv_timer_get_user_data(t))->tick(); }

void NotesUI::tick() {
    eng_->tick();
    if (scr_ == Scr::Record && eng_->rec_secs() >= Engine::kMaxSecs) save_recording(true);
    if ((scr_ == Scr::Note || scr_ == Scr::Edit) && !current()) go(Scr::List);   // deleted from outside
    const auto v = visible();
    if (sel_ >= static_cast<int>(v.size())) sel_ = std::max(0, static_cast<int>(v.size()) - 1);
    lv_obj_invalidate(canvas_);
}

std::vector<int> NotesUI::visible() const {
    std::vector<int> out;
    const std::string q = lower(query_);
    const auto& n = eng_->notes();
    for (int i = 0; i < static_cast<int>(n.size()); ++i)
        if (q.empty() || lower(n[i].text).find(q) != std::string::npos || lower(when(n[i].when)).find(q) != std::string::npos)
            out.push_back(i);
    return out;
}

const Note* NotesUI::current() const {
    for (const auto& n : eng_->notes()) if (n.stem == open_stem_) return &n;
    return nullptr;
}

void NotesUI::start_recording() {
    if (eng_->rec_start()) go(Scr::Record);
    else toast("Can't record: the microphone didn't open", 2500);
}

void NotesUI::save_recording(bool keep) {
    const std::string stem = eng_->rec_stop(keep);
    go(Scr::List);
    searching_ = false; query_.clear();
    if (!keep) { toast("Recording thrown away"); sfx(velvet::Sfx::Back); return; }
    if (stem.empty()) {
        if (eng_->last_rec_silent()) { toast("The microphone gave no sound: not saved", 3000); sfx(velvet::Sfx::Error); }
        else toast("Too short, not saved");
        return;
    }
    sel_ = 0; top_ = 0;
    toast(eng_->engine_name().empty() ? "Saved" : "Saved. Writing it out...", 2000);
    sfx(velvet::Sfx::Success);
}

void NotesUI::play_toggle(const std::string& stem) {
    if (eng_->playing() && eng_->playing_stem() == stem) eng_->pause_toggle();
    else eng_->play(stem, 0);
}

void NotesUI::seek(float delta) {
    const Note* n = current();
    if (!n) return;
    const bool was = eng_->playing() && eng_->playing_stem() == n->stem;
    const float at = std::clamp((was ? eng_->pos() : 0.f) + delta, 0.f, std::max(0.f, n->secs - 0.5f));
    const bool paused = was && eng_->paused();
    eng_->play(n->stem, at);
    if (paused) eng_->pause_toggle();
}

// ================================================================ keys
bool NotesUI::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        if (key == LV_KEY_ESC && quit_) {
            if (eng_->recording()) eng_->rec_stop(true);   // never lose a recording on the way out
            quit_(quit_user_);
        }
        return true;
    }
    // the delete check
    if (confirm_) {
        if (key == 'y' || key == 'Y' || is_enter(key)) {
            const std::string stem = scr_ == Scr::Note ? open_stem_ : [&] {
                const auto v = visible();
                return sel_ < static_cast<int>(v.size()) ? eng_->notes()[v[sel_]].stem : std::string();
            }();
            confirm_ = false;
            if (!stem.empty() && eng_->remove(stem)) { toast("Deleted"); sfx(velvet::Sfx::Back); }
            if (scr_ == Scr::Note) go(Scr::List);
        } else if (key == 'n' || key == 'N' || key == LV_KEY_ESC || is_back(key)) {
            confirm_ = false;
            sfx(velvet::Sfx::Back);
        }
        return true;
    }
    if (!searching_ && (key == 'm' || key == 'M') && scr_ != Scr::Record) {
        const bool on = !snd_->enabled();
        snd_->set_enabled(on);
        std::error_code ec;
        std::filesystem::create_directories(conf_dir(), ec);
        if (on) std::ofstream(conf_dir() + "/sound-on") << "1\n";
        else std::filesystem::remove(conf_dir() + "/sound-on", ec);
        if (on) sfx(velvet::Sfx::ToggleOn);
        toast(on ? "Sounds on" : "Sounds off", 1000);
        return true;
    }

    if (scr_ == Scr::Edit) return edit_key(key);

    if (scr_ == Scr::Record) {
        if (is_enter(key) || key == ' ' || key == 'r' || key == 'R') save_recording(true);
        else if (key == LV_KEY_ESC || is_back(key)) save_recording(false);
        return true;
    }

    if (scr_ == Scr::Note) {
        const Note* n = current();
        if (!n) { go(Scr::List); return true; }
        const int lines = static_cast<int>(wrap(F14(), n->text, W - 24).size());
        if (key == ' ' || is_enter(key)) play_toggle(n->stem);
        else if (is_left(key)) seek(-5);
        else if (is_right(key)) seek(5);
        else if (is_up(key)) { if (text_top_ > 0) { --text_top_; sfx(velvet::Sfx::Move); } }
        else if (is_down(key)) { if (text_top_ + 5 < lines) { ++text_top_; sfx(velvet::Sfx::Move); } }
        else if (key == 'd' || key == 'D' || key == LV_KEY_DEL) { confirm_ = true; sfx(velvet::Sfx::Alert); }
        else if ((key == 't' || key == 'T') && n->st == Note::St::Failed) { eng_->retry(n->stem); toast("Trying again"); }
        else if (key == 'e' || key == 'E') {
            if (n->st == Note::St::Queued || n->st == Note::St::Working) toast("Wait until it's written out", 1800);
            else {
                edit_orig_ = edit_text_ = n->st == Note::St::Done ? n->text : "";
                edit_cur_ = edit_text_.size();
                edit_top_ = 0;
                edit_esc_until_ = 0;
                sfx(velvet::Sfx::Open);
                go(Scr::Edit);
            }
        }
        else if (key == 'r' || key == 'R') { eng_->stop(); start_recording(); }
        else if (key == LV_KEY_ESC || is_back(key)) { eng_->stop(); sfx(velvet::Sfx::Back); go(Scr::List); }
        return true;
    }

    // the list (and its search)
    const auto v = visible();
    auto move = [&](int d) {
        const int n = static_cast<int>(v.size());
        if (!n) return;
        const int s = std::clamp(sel_ + d, 0, n - 1);
        if (s != sel_) { sel_ = s; sfx(velvet::Sfx::Move); }
        if (sel_ < top_) top_ = sel_;
        if (sel_ >= top_ + kRows) top_ = sel_ - kRows + 1;
    };
    if (searching_) {
        if (key == LV_KEY_UP) move(-1);
        else if (key == LV_KEY_DOWN) move(1);
        else if (key == LV_KEY_ESC) { searching_ = false; query_.clear(); sel_ = top_ = 0; sfx(velvet::Sfx::Back); }
        else if (is_back(key)) { if (!query_.empty()) query_.pop_back(); else searching_ = false; sel_ = top_ = 0; }
        else if (is_enter(key)) {
            if (sel_ < static_cast<int>(v.size())) { open_stem_ = eng_->notes()[v[sel_]].stem; sfx(velvet::Sfx::Open); go(Scr::Note); }
        } else if (key >= 32 && key < 127 && query_.size() < 30) { query_ += static_cast<char>(key); sel_ = top_ = 0; }
        return true;
    }
    if (is_up(key)) move(-1);
    else if (is_down(key)) move(1);
    else if (is_enter(key) || is_right(key)) {
        if (sel_ < static_cast<int>(v.size())) { open_stem_ = eng_->notes()[v[sel_]].stem; sfx(velvet::Sfx::Open); go(Scr::Note); }
    } else if (key == 'r' || key == 'R') start_recording();
    else if (key == 's' || key == 'S') { searching_ = true; query_.clear(); sel_ = top_ = 0; sfx(velvet::Sfx::Open); }
    else if (key == ' ') { if (sel_ < static_cast<int>(v.size())) play_toggle(eng_->notes()[v[sel_]].stem); }
    else if ((key == 'd' || key == 'D' || key == LV_KEY_DEL || is_back(key)) && sel_ < static_cast<int>(v.size())) {
        confirm_ = true; sfx(velvet::Sfx::Alert);
    }
    return true;
}

// ================================================================ drawing
void NotesUI::draw(lv_layer_t* l) {
    box(l, 0, 0, W, H, kBg);
    switch (scr_) {
        case Scr::List: if (eng_->notes().empty() && !searching_) draw_empty(l); else draw_list(l); break;
        case Scr::Record: draw_record(l); break;
        case Scr::Note: draw_note(l); break;
        case Scr::Edit: draw_edit(l); break;
    }
    if (confirm_) draw_confirm(l);
    draw_toast(l);
}

// two pills like the launcher's: a white one on the left, a dark one on the right
void NotesUI::draw_top(lv_layer_t* l, const std::string& left, const std::string& right, bool left_red) {
    const int lw = tw(F14(), left) + 16;
    box(l, 6, 4, lw, 18, left_red ? kRed : kInk, 9);
    text(l, 14, 6, left, F14(), left_red ? kInk : kBg);
    if (!right.empty()) {
        const int rw = tw(F12(), right) + 16;
        box(l, W - 6 - rw, 4, rw, 18, kPill, 9);
        text(l, W - 6 - rw + 8, 7, right, F12(), kInk);
    }
}

// "KEY label" pairs along the bottom, right-aligned like the launcher's hints
void NotesUI::draw_hints(lv_layer_t* l, const std::vector<std::pair<const char*, const char*>>& items, const std::string& left) {
    int x = W - 6;
    for (auto it = items.rbegin(); it != items.rend(); ++it) {
        const int lw = tw(F12(), it->second);
        x -= lw;
        text(l, x, kHintY, it->second, F12(), kDim);
        x -= 4;
        const int kw = tw(F12(), it->first);
        x -= kw;
        text(l, x, kHintY, it->first, F12(), kInk);
        x -= 10;
    }
    if (!left.empty()) text(l, 8, kHintY, left, F12(), kDim);
}

void NotesUI::draw_list(lv_layer_t* l) {
    const auto& notes = eng_->notes();
    const auto v = visible();
    const uint32_t t = lv_tick_get();
    // top: the search line, or the title + what the speech engine is doing
    if (searching_) {
        box(l, 6, 4, W - 12, 18, kInk, 9);
        const std::string q = query_.empty() ? "" : query_;
        text(l, 14, 6, "Search:", F14(), kBg);
        const int qx = 14 + tw(F14(), "Search: ");
        text(l, qx, 6, fit(F14(), q, W - qx - 30), F14(), kBg);
        if ((t / 500) % 2 == 0) box(l, qx + tw(F14(), fit(F14(), q, W - qx - 30)) + 1, 7, 2, 13, kBg);
    } else {
        const int q = eng_->queued();
        std::string right = eng_->engine_name().empty() ? "no speech engine" :
                            q ? std::to_string(q) + " to write out" : std::to_string(notes.size()) + (notes.size() == 1 ? " note" : " notes");
        draw_top(l, "Notes", right);
    }
    if (v.empty()) {
        text_c(l, W / 2, 70, "Nothing matches", F16(), kInk);
        text_c(l, W / 2, 92, "Words from the notes or their day", F12(), kDim);
    }
    for (int r = 0; r < kRows && top_ + r < static_cast<int>(v.size()); ++r) {
        const Note& n = notes[v[top_ + r]];
        const int y = kTop + r * kRowH;
        const bool sel = top_ + r == sel_;
        const uint32_t ink = sel ? kBg : kInk, dim = sel ? 0x555555 : kDim;
        if (sel) box(l, 6, y, W - 12, kRowH - 2, kInk, 8);
        // first line: the words, or where the words are
        std::string title;
        uint32_t tcol = ink;
        switch (n.st) {
            case Note::St::Done: title = n.text.empty() ? "(no words heard)" : n.text; if (n.text.empty()) tcol = dim; break;
            case Note::St::Working: title = "Writing it out " + std::string((t / 400) % 4, '.'); tcol = dim; break;
            case Note::St::Queued: title = "Waiting to be written out"; tcol = dim; break;
            case Note::St::Failed: title = "Couldn't write it out"; tcol = sel ? 0xB0201A : kRed; break;
            case Note::St::NoEngine: title = "Voice note"; break;
        }
        const bool playing = eng_->playing() && eng_->playing_stem() == n.stem;
        const int right_pad = playing ? 30 : 14;
        text(l, 14, y + 2, fit(F14(), title, W - 14 - right_pad - 8), F14(), tcol);
        // second line: when, how long
        text(l, 14, y + 16, when(n.when) + "  " + mmss(n.secs), F12(), dim);
        if (n.st == Note::St::Working) {          // a thin progress bar on the right of the second line
            const int bx = W - 14 - 60, by = y + 21;
            box(l, bx, by, 60, 3, sel ? 0xBBBBBB : kFaint, 1);
            box(l, bx, by, 60 * std::clamp(n.progress, 0, 100) / 100, 3, ink, 1);
        }
        if (playing) {                            // a little equaliser while it plays
            for (int b = 0; b < 3; ++b) {
                const int h = eng_->paused() ? 3 : 3 + static_cast<int>(5 * (0.5f + 0.5f * std::sin(t / 110.f + b * 1.9f)));
                box(l, W - 32 + b * 5, y + 13 - h, 3, h, ink);
            }
        }
    }
    // where in the list (a thin bar on the right edge)
    if (static_cast<int>(v.size()) > kRows) {
        const int track = kRows * kRowH - 2;
        const int h = std::max(8, track * kRows / static_cast<int>(v.size()));
        const int y = kTop + (track - h) * top_ / std::max(1, static_cast<int>(v.size()) - kRows);
        box(l, W - 3, y, 2, h, kDim, 1);
    }
    const std::string count = v.empty() ? "" : std::to_string(sel_ + 1) + "/" + std::to_string(v.size());
    if (searching_) draw_hints(l, {{"OK", "open"}, {"ESC", "done"}}, count);
    else draw_hints(l, {{"R", "record"}, {"OK", "open"}, {"S", "search"}, {"SPC", "play"}}, count);
}

void NotesUI::draw_empty(lv_layer_t* l) {
    draw_top(l, "Notes", eng_->engine_name().empty() ? "no speech engine" : "0 notes");
    mic_icon(l, W / 2, 62, 2, kInk);
    text_c(l, W / 2, 98, "No notes yet", F16(), kInk);
    text_c(l, W / 2, 118, "Say it, and it's written down for you", F12(), kDim);
    draw_hints(l, {{"R", "record"}});
}

void NotesUI::draw_record(lv_layer_t* l) {
    const uint32_t t = lv_tick_get();
    const float secs = eng_->rec_secs();
    const bool near_end = secs > Engine::kMaxSecs - 30;
    // top: a red REC pill whose dot blinks, and how long there is left
    box(l, 6, 4, 62, 18, kRed, 9);
    if ((t / 500) % 2 == 0) box(l, 13, 9, 8, 8, kInk, 4);
    text(l, 26, 6, "REC", F14(), kInk);
    const std::string left = mmss(Engine::kMaxSecs - secs) + " left";
    const int rw = tw(F12(), left) + 16;
    box(l, W - 6 - rw, 4, rw, 18, kPill, 9);
    text(l, W - 6 - rw + 8, 7, left, F12(), near_end ? kRed : kInk);
    // the time, big
    const std::string tm = mmss(secs);
    clock_text(l, tm, W / 2, 34, near_end ? kRed : kInk);
    // the sound so far: bars around a centre line, newest on the right
    const auto& lv = eng_->levels();
    const int cy = 112, maxh = 26, bw = 3, gap = 1, n = (W - 16) / (bw + gap);
    box(l, 8, cy, W - 16, 1, kFaint);
    for (int i = 0; i < n; ++i) {
        const int idx = static_cast<int>(lv.size()) - n + i;
        if (idx < 0) continue;
        const int h = std::max(1, static_cast<int>(lv[idx] * maxh));
        const int x = 8 + i * (bw + gap);
        box(l, x, cy - h, bw, 2 * h + 1, i >= n - 2 ? kRed : kInk, 1);
    }
    draw_hints(l, {{"OK", "save"}, {"ESC", "throw away"}});
}

void NotesUI::draw_note(lv_layer_t* l) {
    const Note* n = current();
    if (!n) return;
    const uint32_t t = lv_tick_get();
    draw_top(l, when(n->when), mmss(n->secs));
    // the words
    const int tx = 12, ty = kTop + 2, lh = 16, lines_shown = 5;
    if (n->st == Note::St::Done && !n->text.empty()) {
        const auto lines = wrap(F14(), n->text, W - 24);
        for (int i = 0; i < lines_shown && text_top_ + i < static_cast<int>(lines.size()); ++i)
            text(l, tx, ty + i * lh, lines[text_top_ + i], F14(), kInk);
        if (static_cast<int>(lines.size()) > lines_shown) {   // more above / below
            const int track = lines_shown * lh;
            const int h = std::max(8, track * lines_shown / static_cast<int>(lines.size()));
            const int y = ty + (track - h) * text_top_ / std::max(1, static_cast<int>(lines.size()) - lines_shown);
            box(l, W - 4, y, 2, h, kDim, 1);
        }
    } else {
        std::string a, b;
        uint32_t col = kInk;
        switch (n->st) {
            case Note::St::Working: a = "Writing it out " + std::string((t / 400) % 4, '.'); b = std::to_string(n->progress) + "%"; break;
            case Note::St::Queued: a = "Waiting to be written out"; b = "after the notes before it"; break;
            case Note::St::Failed: a = "Couldn't write this one out"; b = "T tries again"; col = kRed; break;
            case Note::St::NoEngine: a = "No speech engine installed"; b = "the recording is kept"; break;
            case Note::St::Done: a = "No words heard"; b = "it may be too quiet"; break;
        }
        text_c(l, W / 2, 52, a, F16(), col);
        text_c(l, W / 2, 74, b, F12(), kDim);
        if (n->st == Note::St::Working) {
            box(l, 70, 94, W - 140, 4, kFaint, 2);
            box(l, 70, 94, (W - 140) * std::clamp(n->progress, 0, 100) / 100, 4, kInk, 2);
        }
    }
    // playback: play/pause, the track, the time
    const bool mine = eng_->playing() && eng_->playing_stem() == n->stem;
    const bool going = mine && !eng_->paused();
    const float pos = mine ? std::min(eng_->pos(), n->secs) : 0;
    const int py = 132;
    box(l, 6, py - 4, 22, 18, kInk, 9);
    if (going) { box(l, 13, py, 3, 10, kBg); box(l, 18, py, 3, 10, kBg); }
    else {                                        // a play triangle, built from rows
        for (int r = 0; r < 10; ++r) { const int w = r < 5 ? r + 1 : 10 - r; box(l, 14, py + r, w, 1, kBg); }
    }
    const std::string times = mmss(pos) + " / " + mmss(n->secs);
    const int tw_ = tw(F12(), times);
    const int x0 = 36, x1 = W - 12 - tw_ - 8;
    box(l, x0, py + 3, x1 - x0, 4, kFaint, 2);
    const int fx = x0 + static_cast<int>((x1 - x0) * (n->secs > 0 ? pos / n->secs : 0));
    box(l, x0, py + 3, fx - x0, 4, kInk, 2);
    if (mine) box(l, fx - 4, py + 1, 8, 8, kInk, 4);
    text(l, W - 12 - tw_, py, times, F12(), kDim);
    if (n->st == Note::St::Failed) draw_hints(l, {{"SPC", "play"}, {"T", "retry"}, {"E", "type"}, {"D", "delete"}});
    else draw_hints(l, {{"SPC", "play"}, {"<>", "5s"}, {"E", "edit"}, {"D", "delete"}, {"ESC", "back"}});
}

// ---- editing the words: letters type (F/X/Z/C too), the arrow keys move, Enter saves, ESC cancels
constexpr int kEditW = W - 24, kEditLines = 6, kEditLh = 16, kEditY = kTop + 2;

bool NotesUI::edit_key(uint32_t key) {
    std::string& t = edit_text_;
    auto lines = layout(F14(), t, kEditW);
    const int li = cursor_line(lines, edit_cur_);
    auto back_one = [&](size_t at) { do { --at; } while (at > 0 && (static_cast<unsigned char>(t[at]) & 0xC0) == 0x80); return at; };
    auto fwd_one = [&](size_t at) { size_t n = at; u8next(t, n); return n; };
    auto to_line = [&](int target) {         // the same number of letters in from the start, on another line
        const auto& here = lines[li];
        size_t col = 0;
        for (size_t i = here.first; i < edit_cur_;) { u8next(t, i); ++col; }
        const auto& there = lines[target];
        size_t i = there.first;
        while (col-- > 0 && i < there.second) u8next(t, i);
        edit_cur_ = i;
    };
    if (is_enter(key)) {
        const Note* n = current();
        std::string words = t;
        while (!words.empty() && (words.back() == ' ' || words.back() == '\n')) words.pop_back();
        if (n && words != edit_orig_) {
            if (eng_->set_text(n->stem, words)) { toast("Saved"); sfx(velvet::Sfx::Success); }
            else { toast("Couldn't save the words", 2200); sfx(velvet::Sfx::Error); return true; }
        }
        go(Scr::Note);
        return true;
    }
    if (key == LV_KEY_ESC) {
        if (t == edit_orig_ || lv_tick_get() < edit_esc_until_) { sfx(velvet::Sfx::Back); go(Scr::Note); }
        else { edit_esc_until_ = lv_tick_get() + 2500; toast("ESC again throws the changes away", 2500); }
        return true;
    }
    edit_esc_until_ = 0;
    if (key == LV_KEY_LEFT) { if (edit_cur_ > 0) edit_cur_ = back_one(edit_cur_); }
    else if (key == LV_KEY_RIGHT) { if (edit_cur_ < t.size()) edit_cur_ = fwd_one(edit_cur_); }
    else if (key == LV_KEY_UP) { if (li > 0) to_line(li - 1); else edit_cur_ = 0; }
    else if (key == LV_KEY_DOWN) { if (li + 1 < static_cast<int>(lines.size())) to_line(li + 1); else edit_cur_ = t.size(); }
    else if (key == LV_KEY_HOME) edit_cur_ = lines[li].first;
    else if (key == LV_KEY_END) edit_cur_ = lines[li].second;
    else if (is_back(key)) { if (edit_cur_ > 0) { const size_t a = back_one(edit_cur_); t.erase(a, edit_cur_ - a); edit_cur_ = a; } }
    else if (key == LV_KEY_DEL) { if (edit_cur_ < t.size()) t.erase(edit_cur_, fwd_one(edit_cur_) - edit_cur_); }
    else if (key >= 32 && key < 127 && t.size() < 4000) { t.insert(edit_cur_, 1, static_cast<char>(key)); ++edit_cur_; }
    else return true;
    // keep the cursor's line in view
    lines = layout(F14(), t, kEditW);
    const int nl = cursor_line(lines, edit_cur_);
    if (nl < edit_top_) edit_top_ = nl;
    if (nl >= edit_top_ + kEditLines) edit_top_ = nl - kEditLines + 1;
    return true;
}

void NotesUI::draw_edit(lv_layer_t* l) {
    const Note* n = current();
    const uint32_t t = lv_tick_get();
    draw_top(l, "Edit", n ? when(n->when) : "");
    const auto lines = layout(F14(), edit_text_, kEditW);
    const int li = cursor_line(lines, edit_cur_);
    for (int i = 0; i < kEditLines && edit_top_ + i < static_cast<int>(lines.size()); ++i) {
        const auto& ln = lines[edit_top_ + i];
        text(l, 12, kEditY + i * kEditLh, edit_text_.substr(ln.first, ln.second - ln.first), F14(), kInk);
    }
    if (edit_text_.empty()) text(l, 12, kEditY, "Type the words", F14(), kDim);
    // the cursor: a bar before the letter it's at, blinking (solid while typing)
    if (li >= edit_top_ && li < edit_top_ + kEditLines && ((t / 500) % 2 == 0 || edit_esc_until_)) {
        const auto& ln = lines[li];
        const int cx = 11 + tw(F14(), edit_text_.substr(ln.first, edit_cur_ - ln.first));
        box(l, cx, kEditY + (li - edit_top_) * kEditLh, 2, 15, kInk);
    }
    if (static_cast<int>(lines.size()) > kEditLines) {
        const int track = kEditLines * kEditLh;
        const int h = std::max(8, track * kEditLines / static_cast<int>(lines.size()));
        const int y = kEditY + (track - h) * edit_top_ / std::max(1, static_cast<int>(lines.size()) - kEditLines);
        box(l, W - 4, y, 2, h, kDim, 1);
    }
    draw_hints(l, {{"OK", "save"}, {"ESC", "cancel"}}, edit_text_ != edit_orig_ ? "changed" : "");
}

void NotesUI::draw_confirm(lv_layer_t* l) {
    // its own black screen (a see-through layer over the list would blend everything behind it
    // into in-between greys); the note it's about is named inside, so nothing is lost
    box(l, 0, 0, W, H, kBg);
    const Note* n = nullptr;
    if (scr_ == Scr::Note) n = current();
    else {
        const auto v = visible();
        if (sel_ < static_cast<int>(v.size())) n = &eng_->notes()[v[sel_]];
    }
    const int w = 260, h = 92, x = (W - w) / 2, y = (H - h) / 2 - 8;
    frame(l, x, y, w, h, kInk, 12);
    text_c(l, W / 2, y + 10, "Delete this note?", F16(), kInk);
    if (n) {
        const std::string what = n->st == Note::St::Done && !n->text.empty() ? "\"" + n->text + "\"" : "Voice note";
        text_c(l, W / 2, y + 32, fit(F12(), what, w - 24), F12(), kInk);
        text_c(l, W / 2, y + 46, when(n->when) + "  " + mmss(n->secs), F12(), kDim);
    }
    // the two answers as pills: red to delete, white to keep
    const std::string yes = "Y delete", no = "N keep";
    const int yw = tw(F12(), yes) + 16, nw = tw(F12(), no) + 16, gap = 10;
    const int bx = W / 2 - (yw + gap + nw) / 2, by = y + h - 24;
    box(l, bx, by, yw, 16, kRed, 8);
    text(l, bx + 8, by + 2, yes, F12(), kInk);
    box(l, bx + yw + gap, by, nw, 16, kInk, 8);
    text(l, bx + yw + gap + 8, by + 2, no, F12(), kBg);
}

void NotesUI::draw_toast(lv_layer_t* l) {
    if (toast_.empty() || lv_tick_get() > toast_until_) return;
    const int w = tw(F12(), toast_) + 20;
    box(l, (W - w) / 2, kHintY - 22, w, 18, kInk, 9);
    text_c(l, W / 2, kHintY - 19, toast_, F12(), kBg);
}

// ================================================================ screenshots (ZNOTES_SHOTS=dir)
void NotesUI::save_screen(const std::string& path) {
    lv_draw_buf_t* snap = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_ARGB8888);
    if (snap) {
        std::printf("[notes] shot %s %s\n", path.c_str(), write_png(path, snap) ? "ok" : "FAILED");
        lv_draw_buf_destroy(snap);
    }
}

void NotesUI::start_autoshot(const std::string& dir) {
    shot_dir_ = dir;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    auto key = [this](uint32_t k) { return [this, k] { handle_key(k, false); }; };
    script_ = {
        {"01-list", 600, key(LV_KEY_DOWN)},
        {"02-list-2", 300, key(LV_KEY_ENTER)},
        {"03-note", 400, key(' ')},
        {"04-note-playing", 1500, key(LV_KEY_ESC)},
        {nullptr, 300, key(LV_KEY_DOWN)},
        {nullptr, 200, key(' ')},
        {"05-list-playing", 800, key(' ')},
        {nullptr, 200, key('r')},
        {"06-record", 3500, nullptr},
        {nullptr, 2500, key(LV_KEY_ENTER)},
        {"07-saved", 300, nullptr},
        {"08-writing", 1800, key(LV_KEY_ENTER)},
        {"09-note-writing", 300, key(LV_KEY_ESC)},
        {nullptr, 3500, nullptr},
        {"10-written", 300, key('s')},
        {nullptr, 200, [this] { for (char c : std::string("bus")) handle_key(static_cast<uint32_t>(c), false); }},
        {"11-search", 400, key(LV_KEY_ESC)},
        {nullptr, 200, key('d')},
        {"12-delete", 400, key('n')},
        {nullptr, 200, [this] { sel_ = 4; top_ = 1; handle_key(LV_KEY_ENTER, false); }},
        {"13-note-long", 400, key(LV_KEY_DOWN)},
        {"14-note-scrolled", 300, key('e')},
        {"15-edit", 400, [this] { for (int i = 0; i < 5; ++i) handle_key(LV_KEY_LEFT, false); }},
        {nullptr, 200, [this] { for (int i = 0; i < 4; ++i) handle_key(LV_KEY_BACKSPACE, false); }},
        {nullptr, 200, [this] { for (char c : std::string("today")) handle_key(static_cast<uint32_t>(c), false); }},
        {"16-edit-typed", 300, key(LV_KEY_UP)},
        {"17-edit-up", 300, key(LV_KEY_ENTER)},
        {"18-edit-saved", 400, nullptr},
    };
    shot_step_ = 0;
    shot_at_ = lv_tick_get();
    shot_timer_ = lv_timer_create(shot_cb, 50, this);
}

void NotesUI::shot_cb(lv_timer_t* t) {
    auto* self = static_cast<NotesUI*>(lv_timer_get_user_data(t));
    if (self->shot_step_ >= self->script_.size()) {
        lv_timer_delete(t);
        self->shot_timer_ = nullptr;
        if (self->quit_) self->quit_(self->quit_user_);
        return;
    }
    const Step& s = self->script_[self->shot_step_];
    if (lv_tick_elaps(self->shot_at_) < s.wait_ms) return;
    self->tick();
    lv_refr_now(nullptr);
    if (s.shot) self->save_screen(self->shot_dir_ + "/" + s.shot + ".png");
    if (s.act) s.act();
    ++self->shot_step_;
    self->shot_at_ = lv_tick_get();
}

}  // namespace notes
