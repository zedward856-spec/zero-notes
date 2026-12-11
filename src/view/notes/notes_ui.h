// Zero Notes: voice notes for the CardputerZero, with the words written out by speech-to-text.
// Screens: the list of notes, recording, one note (its text + playback), search, delete check.
#pragma once

#include "lvgl.h"
#include "recorder.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace velvet { class Sound; enum class Sfx; }

namespace notes {

class NotesUI {
public:
    using QuitFn = void (*)(void* user);
    NotesUI(QuitFn quit, void* quit_user, lv_display_t* display);
    ~NotesUI();
    void build();
    bool handle_key(uint32_t key, bool long_pressed);
    void handle_key_release(uint32_t key) { (void)key; }
    void mod_tap(int which) { (void)which; }
    void start_autoshot(const std::string& dir);

    enum class Scr { List, Record, Note, Edit };

private:
    void draw(lv_layer_t* l);
    void draw_top(lv_layer_t* l, const std::string& left, const std::string& right, bool left_red = false);
    void draw_hints(lv_layer_t* l, const std::vector<std::pair<const char*, const char*>>& items, const std::string& left = "");
    void draw_list(lv_layer_t* l);
    void draw_empty(lv_layer_t* l);
    void draw_record(lv_layer_t* l);
    void draw_note(lv_layer_t* l);
    void draw_edit(lv_layer_t* l);
    bool edit_key(uint32_t key);
    void draw_confirm(lv_layer_t* l);
    void draw_toast(lv_layer_t* l);

    static void tick_cb(lv_timer_t* t);
    void tick();
    void go(Scr s);
    void sfx(velvet::Sfx s);
    void toast(const std::string& t, uint32_t ms = 1600);
    std::vector<int> visible() const;          // indexes of notes_ that match the search
    const Note* current() const;               // the note open in Scr::Note
    void start_recording();
    void save_recording(bool keep);
    void play_toggle(const std::string& stem);
    void seek(float delta);

    QuitFn quit_;
    void* quit_user_;
    lv_display_t* display_;
    lv_obj_t* root_{};
    lv_obj_t* canvas_{};
    lv_timer_t* timer_{};
    std::unique_ptr<Engine> eng_;
    std::unique_ptr<velvet::Sound> snd_;

    Scr scr_{Scr::List};
    uint32_t scr_since_{0};
    int sel_{0}, top_{0};                      // list selection / first row shown
    std::string open_stem_;                    // Scr::Note
    int text_top_{0};                          // first transcript line shown
    bool searching_{false};
    std::string query_;
    bool confirm_{false};
    // Scr::Edit: the words being edited, the cursor (a byte offset), the first line shown
    std::string edit_text_, edit_orig_;
    size_t edit_cur_{0};
    int edit_top_{0};
    uint32_t edit_esc_until_{0};             // ESC once more before this throws the changes away
    std::string toast_;
    uint32_t toast_until_{0};

    // autoshot (ZNOTES_SHOTS=dir)
    void save_screen(const std::string& path);
    static void shot_cb(lv_timer_t* t);
    struct Step { const char* shot; uint32_t wait_ms; std::function<void()> act; };
    std::string shot_dir_;
    std::vector<Step> script_;
    size_t shot_step_{0};
    uint32_t shot_at_{0};
    lv_timer_t* shot_timer_{};
};

}  // namespace notes
