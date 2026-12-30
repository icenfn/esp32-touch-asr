#pragma once

#include "fonts.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace app {
struct AudioStatus;
struct Recording;
}

// Private to the UI. All calls, including board callbacks, hold the display lock.
namespace app::ui {

constexpr uint32_t kBg = 0x101318;
constexpr uint32_t kSurface = 0x191C20;
constexpr uint32_t kCard = 0x20242A;
constexpr uint32_t kHigh = 0x292E35;
constexpr uint32_t kOutline = 0x343A40;
constexpr uint32_t kAccent = 0xB7C7FF;
constexpr uint32_t kOnAccent = 0x1D2B4D;
constexpr uint32_t kMuted = 0xAEB5BF;
constexpr uint32_t kWhite = 0xF2F4F8;
constexpr uint32_t kDanger = 0xFFB4AB;

void bind_event(lv_obj_t *obj, lv_event_code_t code, std::function<void(lv_event_t *)> fn);
void make_plain(lv_obj_t *o);
void set_fill(lv_obj_t *o, uint32_t color, int radius);
lv_obj_t *make_label(lv_obj_t *parent, const char *text, uint32_t color, const lv_font_t *font);
lv_obj_t *make_card(lv_obj_t *parent, uint32_t bg, int radius, uint32_t border_color);
lv_obj_t *button(lv_obj_t *parent, const char *text, int width, int height,
                 std::function<void()> action, uint32_t bg = kCard, uint32_t fg = kAccent);
void heading(const char *title, std::function<void()> back);
lv_obj_t *text_field(const char *initial, bool single);

// The shell owns the content area and timer across page changes.
extern lv_obj_t *body;
extern lv_timer_t *ui_timer;
enum class Page { Record, Result, Settings, Memos, Editor };
Page current_page();
void start_page(Page next, void (*on_leave)() = nullptr);
void show_toast(const std::string &text);
bool modal_open();
lv_obj_t *dialog(int width, int height);
void close_modal();
void apply_brightness(int value);

void open_record_page();
void update_record_page(const AudioStatus &audio);
bool recording_active();
bool record_press_pending();
void ui_boot_press();
void ui_boot_long_press();
void ui_boot_release();

void open_result_page(std::shared_ptr<Recording> rec);
bool update_result_page(const AudioStatus &audio);  // true while recognizing

void open_settings_page();
void refresh_settings_clock();
bool flush_settings(bool force);

void open_all_memos();
void open_memos();  // preserve search and pagination when returning from the editor
void update_memos_page();
void open_editor(int id, size_t offset = 0);
bool save_note(int id, const char *text);

}  // namespace app::ui
