#include "ui.hpp"

#include "asr.hpp"
#include "audio.hpp"
#include "board.hpp"
#include "fonts.hpp"
#include "ime.hpp"
#include "memo.hpp"
#include "settings.hpp"

#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "lvgl.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace app {
namespace {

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
constexpr uint32_t kRec = 0xE5484D;

enum class Page { Record, Result, Settings, Memos, Editor };
Page page = Page::Record;

lv_obj_t *body = nullptr;
lv_obj_t *clock_label = nullptr;
lv_obj_t *battery_fill = nullptr;
lv_obj_t *battery_text = nullptr;
lv_obj_t *charge_icon = nullptr;
lv_obj_t *toast_obj = nullptr;
lv_obj_t *toast_text = nullptr;
uint32_t toast_until = 0;
uint32_t seen_audio_rev = UINT32_MAX;
lv_timer_t *ui_timer = nullptr;
uint32_t last_clock = 0;
bool screen_off = false;
lv_obj_t *wake_catcher = nullptr;  // full-screen touch layer while the screen is off
lv_point_t wake_press_pt{};
uint32_t wake_press_tick = 0;
bool wake_press_ok = false;
bool boot_owned_press = false;  // BOOT press is showing the press hint
bool boot_active = false;       // capture was started by BOOT

// Record page widgets and state.
lv_obj_t *rec_arc = nullptr;
lv_obj_t *rec_button = nullptr;
lv_obj_t *rec_mic = nullptr;
lv_obj_t *rec_mic_capsule = nullptr;
lv_obj_t *rec_mic_holder = nullptr;
lv_obj_t *rec_mic_stem = nullptr;
lv_obj_t *rec_mic_base = nullptr;
lv_obj_t *rec_stop = nullptr;
lv_obj_t *rec_hint = nullptr;
lv_obj_t *rec_sub = nullptr;
bool rec_active = false;
bool rec_stop_requested = false;
bool rec_pressed_short = false;
uint32_t record_start_id = 0;
uint32_t rec_limit_ms = 0;
uint32_t rec_notice_rev = 0;

// Result page widgets, shared recording and view caches.
lv_obj_t *res_duration_label = nullptr;
lv_obj_t *res_play_label = nullptr;
lv_obj_t *res_progress = nullptr;
lv_obj_t *res_spinner = nullptr;
lv_obj_t *res_content = nullptr;
lv_obj_t *res_text_label = nullptr;
lv_obj_t *res_progress_label = nullptr;
lv_obj_t *res_retry_btn = nullptr;
std::shared_ptr<Recording> current_rec;
lv_obj_t *res_save = nullptr;
AsrStatus last_result;
bool last_play_playing = false;
std::string last_duration_text;

// Settings page widgets.
lv_obj_t *settings_date_label = nullptr;
lv_obj_t *settings_time_label = nullptr;
lv_obj_t *modal = nullptr;

lv_obj_t *search_box = nullptr, *memo_rows = nullptr, *memo_page_label = nullptr;
std::string query;
std::vector<int> matches;
size_t memo_page = 0;
bool search_pending = false;

void open_record_page();
void open_result_page(std::shared_ptr<Recording> rec);
void open_settings_page();
void start_page(Page next);
void open_memos();
void open_editor(int id);
bool save_note(int id, const char *text);
void go_record_from_result();
void show_toast(const std::string &text);
void save_settings();
void close_modal();
void refresh_result_view(const AsrStatus &st, bool force = false);

// ---------------------------------------------------------------------------
// Small LVGL helpers

template <typename Fn>
void bind_event(lv_obj_t *obj, lv_event_code_t code, Fn fn) {
    auto *data = new std::function<void(lv_event_t *)>(std::move(fn));
    lv_obj_add_event_cb(
        obj,
        [](lv_event_t *e) {
            auto *f = static_cast<std::function<void(lv_event_t *)> *>(lv_event_get_user_data(e));
            // Navigation may delete the widget (and its stored callback).
            auto callback = *f;
            callback(e);
        },
        code, data);
    lv_obj_add_event_cb(
        obj,
        [](lv_event_t *e) {
            delete static_cast<std::function<void(lv_event_t *)> *>(lv_event_get_user_data(e));
        },
        LV_EVENT_DELETE, data);
}

// Container with transparent background, no border/padding, and no input.
void make_plain(lv_obj_t *o) {
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
}

void set_fill(lv_obj_t *o, uint32_t color, int radius) {
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
}

lv_obj_t *make_label(lv_obj_t *parent, const char *text, uint32_t color,
                     const lv_font_t *font) {
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(l, font, 0);
    return l;
}

lv_obj_t *make_card(lv_obj_t *parent, uint32_t bg, int radius,
                    uint32_t border_color) {
    lv_obj_t *o = lv_obj_create(parent);
    make_plain(o);
    set_fill(o, bg, radius);
    if (border_color != 0) {
        lv_obj_set_style_border_width(o, 1, 0);
        lv_obj_set_style_border_color(o, lv_color_hex(border_color), 0);
    }
    lv_obj_set_style_shadow_width(o, 0, 0);
    return o;
}

lv_obj_t *button(lv_obj_t *parent, const char *text, int width, int height,
                 std::function<void()> action, uint32_t bg = kCard, uint32_t fg = kAccent) {
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, width, height);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(b, bg == kCard ? 1 : 0, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(kOutline), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_t *l = make_label(b, text, fg, font_sc_16());
    lv_obj_center(l);
    bind_event(b, LV_EVENT_CLICKED, [action = std::move(action)](lv_event_t *) { action(); });
    return b;
}

void heading(const char *title, std::function<void()> back) {
    lv_obj_set_pos(button(body, LV_SYMBOL_LEFT, 40, 40, std::move(back), kCard, kWhite), 0, 2);
    lv_obj_set_pos(make_label(body, title, kWhite, font_sc_24()), 52, 4);
}

std::string format_duration_sec(uint32_t ms) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f 秒", static_cast<double>(ms) / 1000.0);
    return buf;
}

std::string format_clock(uint32_t ms) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%lu:%02lu",
                  static_cast<unsigned long>(ms / 60000),
                  static_cast<unsigned long>((ms / 1000) % 60));
    return buf;
}

void show_toast(const std::string &text) {
    if (!toast_obj || !toast_text || text.empty()) return;
    lv_label_set_text(toast_text, text.c_str());
    lv_obj_remove_flag(toast_obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(toast_obj);
    toast_until = lv_tick_get() + 2800;
}

void save_settings() {
    if (!settings.save()) show_toast("保存失败，请检查 NVS 存储");
}

void close_modal() {
    if (!modal) return;
    lv_obj_delete(modal);
    modal = nullptr;
}

// ---------------------------------------------------------------------------
// Status bar

void refresh_status_bar(bool force = false) {
    char clock[8] = "--:--";
    if (board::clock_valid()) {
        const time_t now = time(nullptr);
        tm t{};
        localtime_r(&now, &t);
        strftime(clock, sizeof(clock), "%H:%M", &t);
    }
    if (std::strcmp(clock, lv_label_get_text(clock_label))) lv_label_set_text(clock_label, clock);
    static int last_pct = -2;
    static uint32_t last_power = 0;
    if (!force && lv_tick_elaps(last_power) < 5000) return;
    last_power = lv_tick_get();
    if (board::charging()) lv_obj_remove_flag(charge_icon, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(charge_icon, LV_OBJ_FLAG_HIDDEN);
    const int pct = board::battery_percent();
    if (pct == last_pct) return;
    last_pct = pct;
    const int clamped = pct < 0 ? 0 : std::clamp(pct, 0, 100);
    lv_obj_set_width(battery_fill, clamped * 46 / 100);
    lv_obj_set_style_bg_color(battery_fill,
                              lv_color_hex(pct >= 0 && pct < 20 ? kDanger : kAccent), 0);
    char text[16];
    if (pct < 0) {
        std::snprintf(text, sizeof(text), "--");
    } else {
        std::snprintf(text, sizeof(text), "%d", pct);
    }
    lv_label_set_text(battery_text, text);
}

// ---------------------------------------------------------------------------
// Record page

void set_mic_color(uint32_t color) {
    if (rec_mic_capsule) set_fill(rec_mic_capsule, color, 17);
    if (rec_mic_stem) set_fill(rec_mic_stem, color, 3);
    if (rec_mic_base) set_fill(rec_mic_base, color, 3);
    if (rec_mic_holder) {
        lv_obj_set_style_arc_color(rec_mic_holder, lv_color_hex(color), LV_PART_INDICATOR);
    }
}

void set_record_visual(bool recording) {
    if (!rec_button) return;
    const uint32_t color = recording ? kRec : kAccent;
    lv_obj_set_style_bg_color(rec_button, lv_color_hex(color), 0);
    lv_obj_set_style_shadow_color(rec_button, lv_color_hex(color), 0);
    lv_obj_set_style_arc_color(rec_arc, lv_color_hex(color), LV_PART_INDICATOR);
    set_mic_color(recording ? kWhite : kOnAccent);
    if (recording) {
        lv_obj_add_flag(rec_mic, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(rec_stop, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(rec_mic, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(rec_stop, LV_OBJ_FLAG_HIDDEN);
    }
}

void show_record_idle() {
    if (!rec_button) return;
    set_record_visual(false);
    lv_arc_set_value(rec_arc, 1000);
    lv_obj_set_style_text_color(rec_hint, lv_color_hex(kWhite), 0);
    lv_label_set_text(rec_hint, "长按说话");
    lv_label_set_text(rec_sub, "松手后自动离线识别，无需联网");
}

void begin_recording(bool vibrate_first = true) {
    if (page != Page::Record || rec_active || !rec_button) return;
    rec_pressed_short = false;
    const AudioStatus s = audio.status();
    if (s.state != AudioState::Idle) {
        show_record_idle();
        show_toast("音频通道忙，请稍后再试");
        return;
    }
    const uint32_t limit_s = audio.record_limit_seconds();
    if (limit_s < 1) {
        show_record_idle();
        show_toast("可用内存不足，无法开始录音");
        return;
    }
    record_start_id = s.recording_id;
    rec_limit_ms = limit_s * 1000;
    rec_notice_rev = s.revision;
    if (vibrate_first && settings.s.vibration_enabled) {
        board::vibrate(settings.s.vibration_ms);
    }
    if (!audio.start_record(limit_s)) {
        show_record_idle();
        show_toast("音频任务忙，请稍后再试");
        return;
    }
    rec_active = true;
    rec_stop_requested = false;
    set_record_visual(true);
    lv_arc_set_value(rec_arc, 1000);
    lv_obj_set_style_text_color(rec_hint, lv_color_hex(kWhite), 0);
    lv_label_set_text(rec_hint, "正在启动…");
    lv_label_set_text(rec_sub, "请对着麦克风说话");
}

void end_press() {
    if (page != Page::Record || !rec_button) return;
    if (rec_active) {
        if (!rec_stop_requested) {
            rec_stop_requested = true;
            (void)audio.stop_record();
            lv_obj_set_style_text_color(rec_hint, lv_color_hex(kWhite), 0);
            lv_label_set_text(rec_hint, "正在处理…");
            lv_label_set_text(rec_sub, "即将进入识别结果");
        }
        return;
    }
    if (rec_pressed_short) {
        rec_pressed_short = false;
        show_record_idle();
        show_toast("长按按钮开始录音");
    }
}

void destroy_wake_catcher() {
    if (wake_catcher) {
        lv_obj_delete(wake_catcher);
        wake_catcher = nullptr;
    }
}

void wake_screen() {
    destroy_wake_catcher();
    if (!screen_off) return;
    screen_off = false;
    lv_timer_resume(ui_timer);
    lv_timer_ready(ui_timer);
    refresh_status_bar(true);
    lv_display_trigger_activity(nullptr);
    (void)bsp_display_brightness_set(settings.s.brightness);
}

void enter_screen_off() {
    if (screen_off) return;
    screen_off = true;
    lv_timer_pause(ui_timer);
    (void)bsp_display_brightness_set(0);
    if (wake_catcher) return;

    // While dimmed off, a transparent full-screen layer swallows touches so
    // widgets underneath cannot be activated in the dark, and evaluates the
    // configured wake gesture (tap or upward swipe). PWR wake is handled by
    // the board button task.
    lv_obj_t *c = lv_obj_create(lv_layer_top());
    make_plain(c);
    lv_obj_set_pos(c, 0, 0);
    lv_obj_set_size(c, BSP_LCD_H_RES, BSP_LCD_V_RES);
    lv_obj_set_style_radius(c, 0, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(c, LV_OBJ_FLAG_IGNORE_LAYOUT);
    wake_catcher = c;

    bind_event(c, LV_EVENT_PRESSED, [](lv_event_t *) {
        lv_indev_t *indev = lv_indev_active();
        if (indev) lv_indev_get_point(indev, &wake_press_pt);
        wake_press_tick = lv_tick_get();
        wake_press_ok = indev != nullptr;
    });
    bind_event(c, LV_EVENT_RELEASED, [](lv_event_t *) {
        if (!wake_press_ok) return;
        wake_press_ok = false;
        lv_indev_t *indev = lv_indev_active();
        if (!indev) return;
        lv_point_t p{};
        lv_indev_get_point(indev, &p);
        const int dx = p.x - wake_press_pt.x;
        const int dy = p.y - wake_press_pt.y;
        const uint32_t dt = lv_tick_elaps(wake_press_tick);
        bool wake = false;
        if (settings.s.wake_method == kWakeTap) {
            wake = dt <= 450 && std::abs(dx) <= 30 && std::abs(dy) <= 30;
        } else if (settings.s.wake_method == kWakeSwipeUp) {
            wake = dy <= -50 && std::abs(dx) <= 120;
        }
        if (wake) wake_screen();
    });
    bind_event(c, LV_EVENT_PRESS_LOST, [](lv_event_t *) { wake_press_ok = false; });
}

// Physical buttons (invoked from the board polling task with the display lock
// held): BOOT mirrors the on-screen record button and vibrates immediately on
// press; PWR wakes the screen only when it is the configured wake method.
void ui_boot_press() {
    if (screen_off) wake_screen();
    if (page != Page::Record || !rec_button || rec_active || rec_pressed_short) return;
    boot_owned_press = true;
    rec_pressed_short = true;
    lv_obj_set_style_text_color(rec_hint, lv_color_hex(kAccent), 0);
    lv_label_set_text(rec_hint, "继续按住…");
    lv_label_set_text(rec_sub, "按住约半秒开始录音");
    if (settings.s.vibration_enabled) board::vibrate(settings.s.vibration_ms);
}

void ui_boot_long_press() {
    if (!boot_owned_press) return;
    boot_owned_press = false;
    if (page != Page::Record || rec_active || !rec_button) return;
    boot_active = true;
    begin_recording(false);  // already vibrated at the moment of press
}

void ui_boot_release() {
    const bool owned = boot_owned_press || boot_active;
    boot_owned_press = false;
    boot_active = false;
    if (owned && page == Page::Record) end_press();
}

void ui_pwr_press() {
    if (screen_off && settings.s.wake_method == kWakePwr) wake_screen();
}

void build_record_page() {
    lv_obj_t *title = make_label(body, "语音速记", kWhite, font_sc_24());
    lv_obj_set_pos(title, 4, 0);
    lv_obj_t *subtitle = make_label(body, "LingASR 离线识别，录音仅驻留内存", kMuted, font_sc_14());
    lv_obj_set_pos(subtitle, 4, 37);

    rec_arc = lv_arc_create(body);
    lv_obj_set_size(rec_arc, 226, 226);
    lv_obj_align(rec_arc, LV_ALIGN_TOP_MID, 0, 62);
    lv_obj_remove_flag(rec_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_style(rec_arc, nullptr, LV_PART_KNOB);
    lv_obj_set_style_bg_opa(rec_arc, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(rec_arc, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(rec_arc, 0, LV_PART_MAIN);
    lv_obj_set_style_arc_width(rec_arc, 6, LV_PART_MAIN);
    lv_obj_set_style_arc_color(rec_arc, lv_color_hex(kOutline), LV_PART_MAIN);
    lv_obj_set_style_arc_width(rec_arc, 6, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(rec_arc, lv_color_hex(kAccent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(rec_arc, true, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(rec_arc, 0, 360);
    lv_arc_set_rotation(rec_arc, 270);
    lv_arc_set_range(rec_arc, 0, 1000);
    lv_arc_set_value(rec_arc, 1000);

    rec_button = lv_button_create(body);
    lv_obj_set_size(rec_button, 184, 184);
    lv_obj_align(rec_button, LV_ALIGN_TOP_MID, 0, 83);
    lv_obj_set_style_radius(rec_button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(rec_button, lv_color_hex(kAccent), 0);
    lv_obj_set_style_bg_opa(rec_button, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(rec_button, 0, 0);
    lv_obj_set_style_shadow_width(rec_button, 10, 0);
    lv_obj_set_style_shadow_color(rec_button, lv_color_hex(kAccent), 0);
    lv_obj_set_style_shadow_opa(rec_button, LV_OPA_30, 0);
    lv_obj_set_style_shadow_offset_y(rec_button, 8, 0);
    lv_obj_set_style_pad_all(rec_button, 0, 0);

    rec_mic = lv_obj_create(rec_button);
    make_plain(rec_mic);
    lv_obj_set_size(rec_mic, 64, 88);
    lv_obj_center(rec_mic);

    rec_mic_capsule = lv_obj_create(rec_mic);
    make_plain(rec_mic_capsule);
    lv_obj_set_pos(rec_mic_capsule, 15, 0);
    lv_obj_set_size(rec_mic_capsule, 34, 58);
    set_fill(rec_mic_capsule, kOnAccent, 17);

    rec_mic_holder = lv_arc_create(rec_mic);
    lv_obj_set_size(rec_mic_holder, 48, 48);
    lv_obj_set_pos(rec_mic_holder, 8, 24);
    lv_obj_remove_flag(rec_mic_holder, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_style(rec_mic_holder, nullptr, LV_PART_KNOB);
    lv_obj_set_style_pad_all(rec_mic_holder, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(rec_mic_holder, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(rec_mic_holder, 0, LV_PART_MAIN);
    lv_obj_set_style_arc_width(rec_mic_holder, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(rec_mic_holder, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(rec_mic_holder, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(rec_mic_holder, lv_color_hex(kOnAccent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(rec_mic_holder, true, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(rec_mic_holder, 0, 180);
    lv_arc_set_rotation(rec_mic_holder, 0);
    lv_arc_set_range(rec_mic_holder, 0, 100);
    lv_arc_set_value(rec_mic_holder, 100);

    rec_mic_stem = lv_obj_create(rec_mic);
    make_plain(rec_mic_stem);
    lv_obj_set_pos(rec_mic_stem, 29, 70);
    lv_obj_set_size(rec_mic_stem, 6, 12);
    set_fill(rec_mic_stem, kOnAccent, 3);

    rec_mic_base = lv_obj_create(rec_mic);
    make_plain(rec_mic_base);
    lv_obj_set_pos(rec_mic_base, 19, 81);
    lv_obj_set_size(rec_mic_base, 26, 5);
    set_fill(rec_mic_base, kOnAccent, 3);

    rec_stop = lv_obj_create(rec_button);
    make_plain(rec_stop);
    lv_obj_set_size(rec_stop, 38, 38);
    set_fill(rec_stop, kWhite, 10);
    lv_obj_center(rec_stop);
    lv_obj_add_flag(rec_stop, LV_OBJ_FLAG_HIDDEN);

    rec_hint = make_label(body, "长按说话", kWhite, font_sc_24());
    lv_obj_set_width(rec_hint, 370);
    lv_obj_set_style_text_align(rec_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(rec_hint, LV_ALIGN_TOP_MID, 0, 296);

    rec_sub = make_label(body, "松手后自动离线识别，无需联网", kMuted, font_sc_14());
    lv_obj_set_width(rec_sub, 370);
    lv_obj_set_style_text_align(rec_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(rec_sub, LV_ALIGN_TOP_MID, 0, 338);

    lv_obj_set_pos(button(body, LV_SYMBOL_LIST " 备忘录", 150, 46, [] {
        if (rec_active || rec_pressed_short) return;
        query.clear();
        memo_page = 0;
        open_memos();
    }), 32, 370);
    lv_obj_set_pos(button(body, LV_SYMBOL_SETTINGS " 设置", 150, 46, [] {
        if (!rec_active && !rec_pressed_short) open_settings_page();
    }), 196, 370);

    // Record button long-press (LVGL) and the BOOT side button long-press both
    // map to the same capture flow; the BOOT path starts the vibration first.
    bind_event(rec_button, LV_EVENT_PRESSED, [](lv_event_t *) {
        if (rec_active || rec_pressed_short) return;
        rec_pressed_short = true;
        lv_obj_set_style_text_color(rec_hint, lv_color_hex(kAccent), 0);
        lv_label_set_text(rec_hint, "继续按住…");
        lv_label_set_text(rec_sub, "按住约半秒开始录音");
    });
    bind_event(rec_button, LV_EVENT_LONG_PRESSED, [](lv_event_t *) { begin_recording(); });
    bind_event(rec_button, LV_EVENT_RELEASED, [](lv_event_t *) { end_press(); });
    bind_event(rec_button, LV_EVENT_PRESS_LOST, [](lv_event_t *) { end_press(); });
}

void update_record_page(const AudioStatus &s) {
    if (!rec_button || !rec_active) return;

    if (s.recording_id != record_start_id) {
        // The worker finalized the take (release, memory limit or read error).
        auto finished = audio.take_recording();
        rec_active = false;
        rec_stop_requested = false;
        if (finished) {
            open_result_page(std::move(finished));
        } else {
            show_record_idle();
        }
        return;
    }

    if (rec_stop_requested) return;

    if (s.state == AudioState::Recording) {
        const int64_t remaining_ms =
            std::max<int64_t>(0, static_cast<int64_t>(rec_limit_ms) - static_cast<int64_t>(s.recorded_ms));
        char hint[48];
        std::snprintf(hint, sizeof(hint), "剩余 %.1f 秒", static_cast<double>(remaining_ms) / 1000.0);
        lv_label_set_text(rec_hint, hint);
        lv_obj_set_style_text_color(rec_hint,
                                    lv_color_hex(remaining_ms <= 3000 ? kDanger : kWhite), 0);
        lv_label_set_text(rec_sub, "松手结束并自动识别");
        if (rec_limit_ms > 0) {
            const int32_t permille = static_cast<int32_t>(
                std::clamp<int64_t>(remaining_ms * 1000 / rec_limit_ms, 0, 1000));
            lv_arc_set_value(rec_arc, permille);
        }
    } else if (!rec_pressed_short && s.revision != rec_notice_rev) {
        // Start was rejected by the audio worker (busy, not ready, no memory).
        rec_active = false;
        rec_stop_requested = false;
        show_record_idle();
    }
}

// ---------------------------------------------------------------------------
// Result page

void on_play_clicked() {
    if (page != Page::Result || !current_rec) return;
    const AudioStatus s = audio.status();
    if (s.state == AudioState::Playing) {
        if (!audio.stop_playback()) show_toast("音频任务忙，请稍后再试");
    } else if (s.state == AudioState::Recording) {
        show_toast("正在录音，暂时无法回放");
    } else if (!audio.play(current_rec)) {
        show_toast("音频任务忙，请稍后再试");
    }
}

void on_retry_clicked() {
    if (page != Page::Result || !current_rec) return;
    asr.submit(current_rec);
    refresh_result_view(asr.status(), true);
}

void build_result_page() {
    heading("识别结果", go_record_from_result);
    res_save = button(body, "存入备忘录", 112, 40, [] {
        if (last_result.state != AsrState::Done || last_result.text.empty()) return;
        if (audio.status().state == AudioState::Playing) {
            show_toast("请先停止回放");
            return;
        }
        if (save_note(0, last_result.text.c_str())) {
            lv_obj_add_flag(res_save, LV_OBJ_FLAG_HIDDEN);
            show_toast("已存入备忘录");
        }
    });
    lv_obj_set_pos(res_save, 266, 2);

    lv_obj_t *play_card = make_card(body, kSurface, 22, kOutline);
    lv_obj_set_pos(play_card, 0, 50);
    lv_obj_set_size(play_card, 378, 102);

    lv_obj_t *icon_box = lv_obj_create(play_card);
    make_plain(icon_box);
    lv_obj_set_pos(icon_box, 14, 14);
    lv_obj_set_size(icon_box, 40, 40);
    set_fill(icon_box, kHigh, 14);
    lv_obj_t *icon = make_label(icon_box, LV_SYMBOL_VOLUME_MAX, kAccent, font_sc_16());
    lv_obj_center(icon);

    lv_obj_t *rec_name = make_label(play_card, "刚刚的录音", kWhite, font_sc_16());
    lv_obj_set_pos(rec_name, 66, 13);
    const uint32_t dur_ms = current_rec ? current_rec->duration_ms() : 0;
    const std::string dur_text = "时长 " + format_duration_sec(dur_ms);
    res_duration_label = make_label(play_card, dur_text.c_str(), kMuted, font_sc_14());
    lv_obj_set_pos(res_duration_label, 66, 38);

    auto *res_play_btn = button(play_card, LV_SYMBOL_PLAY " 回放", 110, 42, on_play_clicked, kAccent, kOnAccent);
    lv_obj_set_pos(res_play_btn, 254, 14);
    res_play_label = lv_obj_get_child(res_play_btn, 0);

    res_progress = lv_bar_create(play_card);
    lv_obj_set_pos(res_progress, 14, 80);
    lv_obj_set_size(res_progress, 350, 8);
    lv_obj_remove_flag(res_progress, LV_OBJ_FLAG_CLICKABLE);
    lv_bar_set_range(res_progress, 0, 1000);
    lv_bar_set_value(res_progress, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(res_progress, lv_color_hex(kOutline), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(res_progress, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(res_progress, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(res_progress, lv_color_hex(kAccent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(res_progress, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(res_progress, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);

    lv_obj_t *text_card = make_card(body, kSurface, 22, kOutline);
    lv_obj_set_pos(text_card, 0, 160);
    lv_obj_set_size(text_card, 378, 212);
    lv_obj_t *text_title = make_label(text_card, "识别文本", kMuted, font_sc_14());
    lv_obj_set_pos(text_title, 14, 13);

    res_spinner = lv_spinner_create(text_card);
    lv_obj_set_size(res_spinner, 24, 24);
    lv_obj_set_pos(res_spinner, 340, 9);
    lv_obj_remove_flag(res_spinner, LV_OBJ_FLAG_CLICKABLE);
    lv_spinner_set_anim_params(res_spinner, 1000, 270);
    lv_obj_set_style_arc_width(res_spinner, 3, LV_PART_MAIN);
    lv_obj_set_style_arc_color(res_spinner, lv_color_hex(kOutline), LV_PART_MAIN);
    lv_obj_set_style_arc_width(res_spinner, 3, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(res_spinner, lv_color_hex(kAccent), LV_PART_INDICATOR);
    lv_obj_add_flag(res_spinner, LV_OBJ_FLAG_HIDDEN);

    res_content = lv_obj_create(text_card);
    lv_obj_set_pos(res_content, 14, 38);
    lv_obj_set_size(res_content, 350, 132);
    lv_obj_set_style_bg_opa(res_content, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(res_content, 0, 0);
    lv_obj_set_style_radius(res_content, 0, 0);
    lv_obj_set_style_pad_all(res_content, 0, 0);
    lv_obj_set_style_pad_right(res_content, 6, 0);
    lv_obj_set_style_width(res_content, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(res_content, lv_color_hex(kAccent), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(res_content, LV_OPA_60, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(res_content, 2, LV_PART_SCROLLBAR);
    lv_obj_set_scroll_dir(res_content, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(res_content, LV_SCROLLBAR_MODE_AUTO);

    res_text_label = make_label(res_content, "正在准备语音引擎…", kMuted, font_sc_16());
    lv_obj_set_width(res_text_label, LV_PCT(100));
    lv_label_set_long_mode(res_text_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(res_text_label, 4, 0);

    res_progress_label = make_label(text_card, "", kMuted, font_sc_14());
    lv_obj_set_pos(res_progress_label, 14, 176);

    lv_obj_t *actions = lv_obj_create(body);
    lv_obj_set_pos(actions, 0, 380);
    lv_obj_set_size(actions, 378, 44);
    make_plain(actions);
    lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(actions, 12, 0);

    res_retry_btn = button(actions, LV_SYMBOL_REFRESH " 重新识别", 0, 44, on_retry_clicked, kHigh);
    lv_obj_set_flex_grow(res_retry_btn, 1);
    lv_obj_t *again = button(actions, "再次录音", 0, 44, go_record_from_result, kAccent, kOnAccent);
    lv_obj_set_flex_grow(again, 1);
}

void refresh_result_view(const AsrStatus &st, bool force) {
    if (page != Page::Result || !res_text_label) return;
    if (!force && st.state == last_result.state && st.job_id == last_result.job_id &&
        st.segments_done == last_result.segments_done && st.segments_total == last_result.segments_total) return;
    last_result = st;
    if (st.state == AsrState::Done && !st.text.empty()) lv_obj_remove_flag(res_save, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(res_save, LV_OBJ_FLAG_HIDDEN);

    switch (st.state) {
        case AsrState::Working: {
            lv_obj_remove_flag(res_spinner, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(res_retry_btn, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_text_color(res_text_label, lv_color_hex(kMuted), 0);
            lv_label_set_text(res_text_label, "正在识别语音…");
            char buf[64];
            if (st.segments_total > 0) {
                const int cur = std::min(st.segments_done + 1, st.segments_total);
                std::snprintf(buf, sizeof(buf), "正在识别第 %d / %d 段", cur, st.segments_total);
            } else {
                std::snprintf(buf, sizeof(buf), "正在准备语音引擎…");
            }
            lv_label_set_text(res_progress_label, buf);
            lv_obj_scroll_to_y(res_content, 0, LV_ANIM_OFF);
            break;
        }
        case AsrState::Done: {
            lv_obj_add_flag(res_spinner, LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(res_retry_btn, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(res_progress_label, "");
            if (st.text.empty()) {
                lv_obj_set_style_text_color(res_text_label, lv_color_hex(kMuted), 0);
                lv_label_set_text(res_text_label, "未识别到清晰语音，请重试");
            } else {
                lv_obj_set_style_text_color(res_text_label, lv_color_hex(kWhite), 0);
                lv_label_set_text(res_text_label, st.text.c_str());
            }
            lv_obj_scroll_to_y(res_content, 0, LV_ANIM_OFF);
            break;
        }
        case AsrState::Error: {
            lv_obj_add_flag(res_spinner, LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(res_retry_btn, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(res_progress_label, "");
            lv_obj_set_style_text_color(res_text_label, lv_color_hex(kDanger), 0);
            lv_label_set_text(res_text_label, st.error.empty() ? "识别失败，请重试" : st.error.c_str());
            lv_obj_scroll_to_y(res_content, 0, LV_ANIM_OFF);
            break;
        }
        default: {
            lv_obj_add_flag(res_spinner, LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(res_retry_btn, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(res_progress_label, "");
            lv_obj_set_style_text_color(res_text_label, lv_color_hex(kMuted), 0);
            lv_label_set_text(res_text_label, "等待识别任务");
            break;
        }
    }
}

void refresh_playback_view(const AudioStatus &s) {
    if (page != Page::Result || !res_play_label) return;
    const bool playing = s.state == AudioState::Playing;
    if (!playing && !last_play_playing && !last_duration_text.empty()) return;
    if (playing != last_play_playing) {
        last_play_playing = playing;
        lv_label_set_text(res_play_label, playing ? LV_SYMBOL_STOP " 停止" : LV_SYMBOL_PLAY " 回放");
    }
    int32_t value = 0;
    if (playing && s.total_ms > 0) {
        value = static_cast<int32_t>(
            std::clamp<int64_t>(static_cast<int64_t>(s.position_ms) * 1000 / s.total_ms, 0, 1000));
    }
    lv_bar_set_value(res_progress, value, LV_ANIM_OFF);

    std::string text;
    if (playing) {
        text = format_clock(s.position_ms) + " / " + format_clock(s.total_ms);
    } else {
        const uint32_t ms = current_rec ? current_rec->duration_ms() : 0;
        text = "时长 " + format_duration_sec(ms);
    }
    if (text != last_duration_text) {
        last_duration_text = text;
        lv_label_set_text(res_duration_label, text.c_str());
    }
}

// ---------------------------------------------------------------------------
// Settings page

int days_in_month(int year, int month) {
    static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 31;
    const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    return (month == 2 && leap) ? 29 : kDays[month - 1];
}

void style_slider(lv_obj_t *s) {
    lv_obj_set_style_bg_color(s, lv_color_hex(kOutline), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_border_width(s, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s, lv_color_hex(kAccent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_hex(kWhite), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_pad_all(s, 4, LV_PART_KNOB);
    lv_obj_set_style_border_width(s, 0, LV_PART_KNOB);
    lv_obj_set_style_shadow_width(s, 0, LV_PART_KNOB);
}

lv_obj_t *make_group_card(lv_obj_t *parent) {
    lv_obj_t *card = make_card(parent, kCard, 20, kOutline);
    lv_obj_set_width(card, LV_PCT(100));
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(card, 14, 0);
    lv_obj_set_style_pad_row(card, 12, 0);
    return card;
}

lv_obj_t *make_section_label(lv_obj_t *parent, const char *text) {
    lv_obj_t *l = make_label(parent, text, kMuted, font_sc_14());
    lv_obj_set_style_pad_left(l, 4, 0);
    return l;
}

void add_slider_row(lv_obj_t *card, const char *name, int min, int max, int value,
                    const char *unit, std::function<void(int, bool)> changed) {
    lv_obj_t *row = lv_obj_create(card);
    make_plain(row);
    lv_obj_set_size(row, LV_PCT(100), 58);

    lv_obj_t *name_label = make_label(row, name, kWhite, font_sc_16());
    lv_obj_set_pos(name_label, 0, 0);
    lv_obj_t *value_label = make_label(row, "", kAccent, font_sc_16());
    lv_obj_align(value_label, LV_ALIGN_TOP_RIGHT, 0, 0);

    auto fmt = [unit](int v) { return std::to_string(v) + unit; };
    lv_label_set_text(value_label, fmt(value).c_str());

    lv_obj_t *s = lv_slider_create(row);
    lv_obj_set_pos(s, 0, 30);
    lv_obj_set_size(s, LV_PCT(100), 12);
    style_slider(s);
    lv_slider_set_range(s, min, max);
    lv_slider_set_value(s, value, LV_ANIM_OFF);

    bind_event(s, LV_EVENT_VALUE_CHANGED,
               [s, value_label, fmt, changed](lv_event_t *) {
                   const int v = lv_slider_get_value(s);
                   lv_label_set_text(value_label, fmt(v).c_str());
                   changed(v, false);
               });
    bind_event(s, LV_EVENT_RELEASED, [s, changed](lv_event_t *) {
        changed(lv_slider_get_value(s), true);
    });
}

void refresh_settings_clock() {
    if (!settings_date_label) return;
    if (board::clock_valid()) {
        const time_t now = time(nullptr);
        tm t{};
        localtime_r(&now, &t);
        char date[24], clock[24];
        strftime(date, sizeof(date), "%Y-%m-%d", &t);
        strftime(clock, sizeof(clock), "%H:%M:%S", &t);
        lv_obj_set_style_text_color(settings_date_label, lv_color_hex(kWhite), 0);
        lv_label_set_text(settings_date_label, date);
        lv_obj_set_style_text_color(settings_time_label, lv_color_hex(kMuted), 0);
        lv_label_set_text(settings_time_label, clock);
    } else {
        lv_obj_set_style_text_color(settings_date_label, lv_color_hex(kDanger), 0);
        lv_label_set_text(settings_date_label, "日期与时间未设置");
        lv_obj_set_style_text_color(settings_time_label, lv_color_hex(kMuted), 0);
        lv_label_set_text(settings_time_label, "点击右侧按钮进行调整");
    }
}

void open_datetime_modal() {
    if (page != Page::Settings || modal) return;

    int year = 2026, month = 1, day = 1, hour = 12, minute = 0;
    if (board::clock_valid()) {
        const time_t now = time(nullptr);
        tm t{};
        localtime_r(&now, &t);
        year = std::clamp(t.tm_year + 1900, 2024, 2099);
        month = std::clamp(t.tm_mon + 1, 1, 12);
        day = std::clamp(t.tm_mday, 1, days_in_month(year, month));
        hour = std::clamp(t.tm_hour, 0, 23);
        minute = std::clamp(t.tm_min, 0, 59);
    }

    lv_obj_t *scrim = lv_obj_create(lv_layer_top());
    lv_obj_set_pos(scrim, 0, 0);
    lv_obj_set_size(scrim, BSP_LCD_H_RES, BSP_LCD_V_RES);
    lv_obj_set_style_bg_color(scrim, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scrim, LV_OPA_60, 0);
    lv_obj_set_style_border_width(scrim, 0, 0);
    lv_obj_set_style_radius(scrim, 0, 0);
    lv_obj_set_style_pad_all(scrim, 0, 0);
    lv_obj_remove_flag(scrim, LV_OBJ_FLAG_SCROLLABLE);
    modal = scrim;

    lv_obj_t *panel = lv_obj_create(scrim);
    lv_obj_set_size(panel, 374, LV_SIZE_CONTENT);
    lv_obj_center(panel);
    lv_obj_set_style_bg_color(panel, lv_color_hex(kCard), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(kOutline), 0);
    lv_obj_set_style_radius(panel, 24, 0);
    lv_obj_set_style_shadow_width(panel, 0, 0);
    lv_obj_set_style_pad_all(panel, 16, 0);
    lv_obj_set_style_pad_row(panel, 12, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *heading = make_label(panel, "调整日期与时间", kWhite, font_sc_24());
    lv_obj_set_width(heading, LV_PCT(100));
    lv_obj_set_style_text_align(heading, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *row = lv_obj_create(panel);
    make_plain(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 6, 0);

    auto make_roller = [row](lv_obj_t *&out, int width, const std::string &options,
                             int selected, const char *unit) {
        lv_obj_t *col = lv_obj_create(row);
        make_plain(col);
        lv_obj_set_size(col, width, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(col, 4, 0);

        lv_obj_t *r = lv_roller_create(col);
        lv_obj_set_width(r, LV_PCT(100));
        lv_obj_set_style_bg_color(r, lv_color_hex(kHigh), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_border_width(r, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(r, lv_color_hex(kOutline), LV_PART_MAIN);
        lv_obj_set_style_radius(r, 14, LV_PART_MAIN);
        lv_obj_set_style_text_color(r, lv_color_hex(kMuted), LV_PART_MAIN);
        lv_obj_set_style_text_font(r, font_sc_20(), LV_PART_MAIN);
        lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_style_text_line_space(r, 4, LV_PART_MAIN);
        lv_obj_set_style_pad_hor(r, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_ver(r, 0, LV_PART_MAIN);
        lv_obj_set_style_bg_color(r, lv_color_hex(kAccent), LV_PART_SELECTED);
        lv_obj_set_style_bg_opa(r, LV_OPA_20, LV_PART_SELECTED);
        lv_obj_set_style_text_color(r, lv_color_hex(kWhite), LV_PART_SELECTED);
        lv_obj_set_style_text_font(r, font_sc_20(), LV_PART_SELECTED);
        lv_obj_set_style_radius(r, 10, LV_PART_SELECTED);
        lv_obj_set_style_border_width(r, 0, LV_PART_SELECTED);

        lv_roller_set_options(r, options.c_str(), LV_ROLLER_MODE_NORMAL);
        lv_roller_set_selected(r, selected, LV_ANIM_OFF);
        lv_roller_set_visible_row_count(r, 3);
        out = r;

        lv_obj_t *u = make_label(col, unit, kMuted, font_sc_14());
        lv_obj_set_width(u, LV_PCT(100));
        lv_obj_set_style_text_align(u, LV_TEXT_ALIGN_CENTER, 0);
    };

    std::string year_opts;
    for (int y = 2024; y <= 2099; ++y) {
        if (y > 2024) year_opts += '\n';
        year_opts += std::to_string(y);
    }
    auto numbered = [](int count) {
        std::string s;
        char b[8];
        for (int i = 1; i <= count; ++i) {
            if (i > 1) s += '\n';
            std::snprintf(b, sizeof(b), "%02d", i);
            s += b;
        }
        return s;
    };
    auto numbered_zero = [](int count) {
        std::string s;
        char b[8];
        for (int i = 0; i < count; ++i) {
            if (i > 0) s += '\n';
            std::snprintf(b, sizeof(b), "%02d", i);
            s += b;
        }
        return s;
    };

    lv_obj_t *r_year = nullptr, *r_month = nullptr, *r_day = nullptr;
    lv_obj_t *r_hour = nullptr, *r_minute = nullptr;
    make_roller(r_year, 76, year_opts, year - 2024, "年");
    make_roller(r_month, 54, numbered(12), month - 1, "月");
    make_roller(r_day, 54, numbered(31), day - 1, "日");
    make_roller(r_hour, 54, numbered_zero(24), hour, "时");
    make_roller(r_minute, 54, numbered_zero(60), minute, "分");

    lv_obj_t *buttons = lv_obj_create(panel);
    make_plain(buttons);
    lv_obj_set_size(buttons, LV_PCT(100), 44);
    lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(buttons, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(buttons, 12, 0);

    auto make_dialog_button = [buttons](const char *text, bool accent,
                                        std::function<void()> action) {
        auto *b = button(buttons, text, 0, 44, std::move(action), accent ? kAccent : kHigh,
                         accent ? kOnAccent : kWhite);
        lv_obj_set_flex_grow(b, 1);
    };

    make_dialog_button("取消", false, [] { close_modal(); });
    make_dialog_button("保存", true, [r_year, r_month, r_day, r_hour, r_minute] {
        const int y = 2024 + lv_roller_get_selected(r_year);
        const int mo = 1 + lv_roller_get_selected(r_month);
        int d = 1 + lv_roller_get_selected(r_day);
        const int h = lv_roller_get_selected(r_hour);
        const int mi = lv_roller_get_selected(r_minute);
        d = std::min(d, days_in_month(y, mo));
        if (!board::set_datetime(y, mo, d, h, mi, 0)) {
            show_toast("日期或时间设置失败");
            return;
        }
        close_modal();
        refresh_settings_clock();
        show_toast("日期与时间已更新");
    });
}

void build_settings_page() {
    heading("设置", open_record_page);
    lv_obj_t *auto_save = make_label(body, "自动保存", kMuted, font_sc_14());
    lv_obj_align(auto_save, LV_ALIGN_TOP_RIGHT, 4, 12);

    auto *settings_scroll = lv_obj_create(body);
    lv_obj_set_pos(settings_scroll, 0, 50);
    lv_obj_set_size(settings_scroll, 378, 378);
    lv_obj_set_style_bg_opa(settings_scroll, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(settings_scroll, 0, 0);
    lv_obj_set_style_radius(settings_scroll, 0, 0);
    lv_obj_set_style_pad_all(settings_scroll, 0, 0);
    lv_obj_set_style_pad_row(settings_scroll, 10, 0);
    lv_obj_set_style_pad_bottom(settings_scroll, 24, 0);
    lv_obj_set_scroll_dir(settings_scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(settings_scroll, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(settings_scroll, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(settings_scroll, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);

    make_section_label(settings_scroll, "日期与时间");
    lv_obj_t *time_card = make_card(settings_scroll, kCard, 20, kOutline);
    lv_obj_set_size(time_card, LV_PCT(100), 74);
    settings_date_label = make_label(time_card, "", kWhite, font_sc_16());
    lv_obj_set_pos(settings_date_label, 14, 12);
    settings_time_label = make_label(time_card, "", kMuted, font_sc_14());
    lv_obj_set_pos(settings_time_label, 14, 40);
    lv_obj_t *adjust = button(time_card, "调整", 78, 38, open_datetime_modal, kHigh);
    lv_obj_set_pos(adjust, 286, 18);

    make_section_label(settings_scroll, "声音与显示");
    lv_obj_t *av_card = make_group_card(settings_scroll);
    add_slider_row(av_card, "音量", 0, 100, settings.s.volume, "%", [](int v, bool commit) {
        settings.s.volume = v;
        audio.set_volume(v);
        if (commit) save_settings();
    });
    add_slider_row(av_card, "亮度", 1, 100, settings.s.brightness, "%", [](int v, bool commit) {
        settings.s.brightness = v;
        screen_off = false;
        (void)bsp_display_brightness_set(v);
        if (commit) save_settings();
    });
    add_slider_row(av_card, "息屏超时", 5, 30, settings.s.screen_timeout_s, " 秒",
                   [](int v, bool commit) {
                       settings.s.screen_timeout_s = v;
                       if (commit) {
                           lv_display_trigger_activity(nullptr);
                           save_settings();
                       }
                   });

    make_section_label(settings_scroll, "触感反馈");
    lv_obj_t *vib_card = make_group_card(settings_scroll);
    lv_obj_t *sw_row = lv_obj_create(vib_card);
    make_plain(sw_row);
    lv_obj_set_size(sw_row, LV_PCT(100), 50);
    lv_obj_t *sw_label = make_label(sw_row, "振动反馈", kWhite, font_sc_16());
    lv_obj_align(sw_label, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *sw = lv_switch_create(sw_row);
    lv_obj_set_size(sw, 54, 30);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    if (settings.s.vibration_enabled) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_hex(kOutline), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sw, lv_color_hex(kAccent), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sw, lv_color_hex(kWhite), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_border_width(sw, 0, LV_PART_INDICATOR);
    bind_event(sw, LV_EVENT_VALUE_CHANGED, [sw](lv_event_t *) {
        const bool enabled = lv_obj_has_state(sw, LV_STATE_CHECKED);
        settings.s.vibration_enabled = enabled ? 1 : 0;
        if (enabled) board::vibrate(settings.s.vibration_ms);
        save_settings();
    });
    add_slider_row(vib_card, "振动时长", 10, 500, settings.s.vibration_ms, " ms",
                   [](int v, bool commit) {
                       settings.s.vibration_ms = v;
                       if (commit) {
                           if (settings.s.vibration_enabled) board::vibrate(v);
                           save_settings();
                       }
                   });

    make_section_label(settings_scroll, "屏幕唤醒");
    lv_obj_t *wake_card = make_group_card(settings_scroll);
    lv_obj_t *wm_head = lv_obj_create(wake_card);
    make_plain(wm_head);
    lv_obj_set_size(wm_head, LV_PCT(100), 24);
    lv_obj_t *wm_label = make_label(wm_head, "唤醒方式", kWhite, font_sc_16());
    lv_obj_set_pos(wm_label, 0, 0);
    lv_obj_t *wm_value = make_label(wm_head, "", kAccent, font_sc_16());
    lv_obj_align(wm_value, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_t *wm_row = lv_obj_create(wake_card);
    make_plain(wm_row);
    lv_obj_set_size(wm_row, LV_PCT(100), 44);
    lv_obj_set_flex_flow(wm_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(wm_row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(wm_row, 8, 0);

    static const char *const wake_labels[] = {"点击屏幕", "向上滑动", "电源键"};
    auto wake_refresh = [wm_row, wm_value] {
        const int cur = std::clamp<int32_t>(settings.s.wake_method, kWakeTap, kWakePwr);
        lv_label_set_text(wm_value, wake_labels[cur]);
        uint32_t idx = 0;
        lv_obj_t *child = lv_obj_get_child(wm_row, idx);
        while (child) {
            const bool selected = static_cast<int>(idx) == cur;
            lv_obj_set_style_bg_color(child, lv_color_hex(selected ? kAccent : kHigh), 0);
            lv_obj_set_style_bg_opa(child, LV_OPA_COVER, 0);
            lv_obj_set_style_border_color(
                child, lv_color_hex(selected ? kAccent : kOutline), 0);
            lv_obj_set_style_text_color(child, lv_color_hex(selected ? kOnAccent : kWhite), 0);
            child = lv_obj_get_child(wm_row, ++idx);
        }
    };
    for (int i = 0; i < 3; ++i) {
        lv_obj_t *opt = lv_obj_create(wm_row);
        make_plain(opt);
        lv_obj_set_flex_grow(opt, 1);
        lv_obj_set_height(opt, 44);
        set_fill(opt, kHigh, 14);
        lv_obj_set_style_border_width(opt, 1, 0);
        lv_obj_set_style_border_color(opt, lv_color_hex(kOutline), 0);
        lv_obj_add_flag(opt, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *ol = make_label(opt, wake_labels[i], kWhite, font_sc_14());
        lv_obj_center(ol);
        bind_event(opt, LV_EVENT_CLICKED, [i, wake_refresh](lv_event_t *) {
            settings.s.wake_method = i;
            save_settings();
            wake_refresh();
        });
    }
    wake_refresh();

    lv_obj_t *note = make_label(settings_scroll,
                                "长按录音时会短振提示；息屏后按所选方式唤醒，BOOT 长按录音。",
                                kMuted, font_sc_14());
    lv_obj_set_width(note, LV_PCT(100));
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_pad_left(note, 4, 0);
    lv_obj_set_style_pad_right(note, 4, 0);
}

// ---------------------------------------------------------------------------
// Memos

lv_obj_t *text_field(const char *initial, bool single) {
    auto *field = lv_textarea_create(body);
    lv_obj_set_pos(field, 0, 52);
    lv_textarea_set_one_line(field, single);
    lv_obj_set_size(field, 378, single ? 46 : 362);
    lv_obj_set_style_pad_all(field, 10, 0);
    lv_obj_set_style_radius(field, 18, 0);
    lv_obj_set_style_border_width(field, 1, 0);
    lv_obj_set_style_border_color(field, lv_color_hex(kOutline), 0);
    lv_obj_set_style_bg_color(field, lv_color_hex(kCard), 0);
    lv_obj_set_style_text_font(field, font_sc_16(), 0);
    lv_obj_set_style_text_color(field, lv_color_hex(kWhite), 0);
    lv_obj_set_style_text_color(field, lv_color_hex(kMuted), LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_color(field, lv_color_hex(kAccent), LV_PART_CURSOR);
    lv_obj_set_style_anim_duration(field, 0, LV_PART_CURSOR);
    lv_textarea_set_placeholder_text(field, single ? "全文搜索" : "输入备忘录内容");
    lv_textarea_set_text(field, initial);
    return field;
}

bool save_note(int id, const char *text) {
    if (!*text || std::strspn(text, " \r\n\t") == std::strlen(text)) {
        show_toast("内容不能为空");
        return false;
    }
    if (std::strlen(text) > memo::kMaxBytes) {
        show_toast("内容超过 2000 字节");
        return false;
    }
    auto result = memo::save(id, text, board::clock_valid() ? static_cast<uint32_t>(time(nullptr)) : 0);
    if (result == memo::Result::Saved) return true;
    show_toast(result == memo::Result::Full ? "备忘录已满，请先删除部分内容" : "备忘录保存失败");
    return false;
}

constexpr size_t kRows = 3;

void draw_memos() {
    lv_obj_clean(memo_rows);
    const size_t pages = (matches.size() + kRows - 1) / kRows;
    memo_page = pages ? std::min(memo_page, pages - 1) : 0;
    std::string count = std::to_string(matches.size()) + " 条  ·  " +
        std::to_string(pages ? memo_page + 1 : 0) + " / " + std::to_string(pages);
    lv_label_set_text(memo_page_label, count.c_str());
    if (matches.empty()) {
        auto *empty = make_label(memo_rows, query.empty() ? "暂无备忘录，点击新建" : "没有匹配的备忘录",
                                 kMuted, font_sc_16());
        lv_obj_align(empty, LV_ALIGN_TOP_MID, 0, 16);
        return;
    }
    for (size_t row = 0; row < kRows; ++row) {
        const size_t index = memo_page * kRows + row;
        if (index >= matches.size()) break;
        const int id = matches[index];
        const auto *n = memo::get(id);
        auto *card = make_card(memo_rows, kSurface, 18, kOutline);
        lv_obj_set_pos(card, 0, row * 86);
        lv_obj_set_size(card, 378, 78);
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(card, lv_color_hex(kHigh), LV_STATE_PRESSED);
        bind_event(card, LV_EVENT_CLICKED, [id](lv_event_t *) {
            if (!search_pending) open_editor(id);
        });
        std::string preview(n->text);
        std::replace(preview.begin(), preview.end(), '\n', ' ');
        auto *label = make_label(card, preview.c_str(), kWhite, font_sc_16());
        lv_obj_set_pos(label, 14, 10);
        lv_obj_set_size(label, 322, 26);
        lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
        char date[24] = "时间未设置";
        if (n->timestamp) {
            const time_t stamp = n->timestamp;
            tm t{};
            localtime_r(&stamp, &t);
            strftime(date, sizeof(date), "%Y-%m-%d  %H:%M", &t);
        }
        lv_obj_set_pos(make_label(card, date, kMuted, font_sc_14()), 14, 42);
        lv_obj_align(make_label(card, LV_SYMBOL_RIGHT, kAccent, font_sc_16()), LV_ALIGN_RIGHT_MID, -16, 0);
    }
}

void search_memos() {
    search_pending = false;
    query = lv_textarea_get_text(search_box);
    matches = memo::search(query);
    draw_memos();
}

void open_memos() {
    if (!memo::ready()) { show_toast("备忘录存储不可用"); return; }
    start_page(Page::Memos);
    heading("备忘录", open_record_page);
    lv_obj_set_pos(button(body, "+ 新建", 92, 40, [] { open_editor(0); }, kAccent, kOnAccent), 286, 2);
    search_box = text_field(query.c_str(), true);
    ime::attach(search_box, 128);
    bind_event(search_box, LV_EVENT_VALUE_CHANGED, [](lv_event_t *) {
        search_pending = true;
        memo_page = 0;
    });
    memo_rows = lv_obj_create(body);
    make_plain(memo_rows);
    lv_obj_set_pos(memo_rows, 0, 106);
    lv_obj_set_size(memo_rows, 378, 250);
    memo_page_label = make_label(body, "", kMuted, font_sc_14());
    lv_obj_align(memo_page_label, LV_ALIGN_TOP_MID, 0, 382);
    lv_obj_set_pos(button(body, LV_SYMBOL_LEFT " 上一页", 100, 42, [] {
        if (memo_page) { --memo_page; draw_memos(); }
    }), 8, 372);
    lv_obj_set_pos(button(body, "下一页 " LV_SYMBOL_RIGHT, 100, 42, [] {
        if ((memo_page + 1) * kRows < matches.size()) { ++memo_page; draw_memos(); }
    }), 270, 372);
    search_memos();
}

void confirm(const char *prompt, const char *ok, std::function<void()> action) {
    modal = make_card(lv_layer_top(), 0, 0, 0);
    lv_obj_set_size(modal, BSP_LCD_H_RES, BSP_LCD_V_RES);
    lv_obj_set_style_bg_opa(modal, LV_OPA_60, 0);
    lv_obj_add_flag(modal, LV_OBJ_FLAG_CLICKABLE);
    auto *panel = make_card(modal, kCard, 22, kOutline);
    lv_obj_set_size(panel, 330, 150);
    lv_obj_center(panel);
    lv_obj_align(make_label(panel, prompt, kWhite, font_sc_20()), LV_ALIGN_TOP_MID, 0, 26);
    lv_obj_set_pos(button(panel, "取消", 136, 44, close_modal, kHigh), 20, 82);
    lv_obj_set_pos(button(panel, ok, 136, 44, [action = std::move(action)] {
        close_modal();
        action();
    }, kHigh, kDanger), 172, 82);
}

void open_editor(int id) {
    start_page(Page::Editor);
    auto *note = memo::get(id);
    const char *initial = note ? note->text : "";
    auto *field = text_field(initial, false);
    if (note) lv_textarea_set_cursor_pos(field, 0);
    heading(note ? "备忘录" : "新建", [field, initial] {
        if (std::strcmp(lv_textarea_get_text(field), initial))
            confirm("放弃未保存的内容？", "放弃", open_memos);
        else open_memos();
    });
    if (note) {
        lv_obj_set_pos(button(body, "删除", 74, 40, [id] {
            confirm("删除这条备忘录？", "删除", [id] {
                if (memo::remove(id)) open_memos();
                else show_toast("删除失败");
            });
        }, kCard, kDanger), 210, 2);
    }
    lv_obj_set_pos(button(body, "保存", 84, 40, [id, field] {
        if (!ime::commit() || !save_note(id, lv_textarea_get_text(field))) return;
        query.clear();
        memo_page = 0;
        open_memos();
        show_toast("已保存");
    }, kAccent, kOnAccent), 294, 2);
    ime::attach(field, memo::kMaxBytes, 116, ime::Mode::Letters26, !note);
}

// Navigation

void start_page(Page next) {
    ime::close();
    close_modal();
    page = next;
    rec_active = rec_stop_requested = rec_pressed_short = false;
    boot_owned_press = boot_active = search_pending = false;
    last_result = {};
    lv_obj_add_flag(toast_obj, LV_OBJ_FLAG_HIDDEN);
    toast_until = 0;
    // Invalidate just the common content rectangle before replacing its children.
    lv_obj_invalidate(body);
    lv_obj_clean(body);
}

void open_record_page() {
    start_page(Page::Record);
    build_record_page();
}

void open_result_page(std::shared_ptr<Recording> rec) {
    if (!rec) return;
    start_page(Page::Result);
    current_rec = std::move(rec);
    last_play_playing = false;
    last_duration_text.clear();
    build_result_page();
    asr.submit(current_rec);
    refresh_result_view(asr.status(), true);
    refresh_playback_view(audio.status());
}

void open_settings_page() {
    start_page(Page::Settings);
    build_settings_page();
    refresh_settings_clock();
}

void go_record_from_result() {
    const AudioStatus s = audio.status();
    if (s.state == AudioState::Playing) (void)audio.stop_playback();
    asr.cancel();
    current_rec.reset();
    open_record_page();
}

// ---------------------------------------------------------------------------
// Timer

void on_tick(lv_timer_t *) {
    const uint32_t now = lv_tick_get();
    AudioStatus a = audio.status();
    if (a.revision != seen_audio_rev) {
        seen_audio_rev = a.revision;
        if (!a.notice.empty()) show_toast(a.notice);
    }

    if (page == Page::Record && rec_active) update_record_page(a);
    if (page == Page::Memos && search_pending) search_memos();

    bool asr_working = false;
    if (page == Page::Result) {
        if (last_result.state == AsrState::Working) refresh_result_view(asr.status());
        asr_working = last_result.state == AsrState::Working;
        refresh_playback_view(a);
    }

    if (lv_tick_elaps(last_clock) >= 1000) {
        last_clock = now;
        refresh_status_bar();
        if (page == Page::Settings && !modal) refresh_settings_clock();
    }

    if (toast_until && static_cast<int32_t>(now - toast_until) >= 0) {
        lv_obj_add_flag(toast_obj, LV_OBJ_FLAG_HIDDEN);
        toast_until = 0;
    }

    // Keep the display awake while actively recording, recognizing, playing or
    // editing the date/time dialog. Otherwise honor the configured timeout.
    bool keep_awake = rec_active || rec_pressed_short || modal != nullptr ||
                      asr_working || (page == Page::Result && a.state == AudioState::Playing);
    if (keep_awake) lv_display_trigger_activity(nullptr);

    const uint32_t timeout_ms =
        static_cast<uint32_t>(std::clamp<int32_t>(settings.s.screen_timeout_s, 5, 30)) * 1000u;
    if (!keep_awake && lv_display_get_inactive_time(nullptr) >= timeout_ms) enter_screen_off();
}

}  // namespace

void ui_start() {
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(kBg), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(screen, lv_color_hex(kWhite), 0);
    lv_obj_set_style_text_font(screen, font_sc_16(), 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    if (lv_indev_t *indev = bsp_display_get_input_dev()) {
        lv_indev_set_long_press_time(indev, 500);
    }

    {
        board::ButtonEvents events;
        events.on_boot_press = [] { ui_boot_press(); };
        events.on_boot_long_press = [] { ui_boot_long_press(); };
        events.on_boot_release = [] { ui_boot_release(); };
        events.on_pwr_press = [] { ui_pwr_press(); };
        board::set_button_events(events);
    }

    // Unified status bar: clock on the left, charge symbol (when charging) and
    // a drawn battery icon with percentage on the right. All status-bar widgets
    // are inset so they stay inside the rounded-corner safe area (16 px left /
    // 36 px right / 9 px top) of the 410x502 panel.
    clock_label = make_label(screen, "--:--", kWhite, &lv_font_montserrat_20);
    lv_obj_set_pos(clock_label, 14, 9);

    charge_icon = make_label(screen, LV_SYMBOL_CHARGE, kAccent, &lv_font_montserrat_16);
    lv_obj_set_pos(charge_icon, 298, 11);
    lv_obj_add_flag(charge_icon, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *battery = lv_obj_create(screen);
    make_plain(battery);
    lv_obj_set_pos(battery, 320, 9);
    lv_obj_set_size(battery, 54, 24);
    lv_obj_set_style_radius(battery, 7, 0);
    lv_obj_set_style_border_width(battery, 1, 0);
    lv_obj_set_style_border_color(battery, lv_color_hex(kMuted), 0);
    lv_obj_set_style_bg_opa(battery, LV_OPA_TRANSP, 0);

    battery_fill = lv_obj_create(battery);
    make_plain(battery_fill);
    lv_obj_set_pos(battery_fill, 3, 3);
    lv_obj_set_size(battery_fill, 0, 18);
    set_fill(battery_fill, kAccent, 4);

    battery_text = make_label(battery, "--", kWhite, &lv_font_montserrat_14);
    lv_obj_center(battery_text);

    lv_obj_t *tip = lv_obj_create(screen);
    make_plain(tip);
    lv_obj_set_pos(tip, 372, 17);
    lv_obj_set_size(tip, 2, 10);
    set_fill(tip, kMuted, 2);

    body = lv_obj_create(screen);
    make_plain(body);
    lv_obj_set_pos(body, 16, 50);
    lv_obj_set_size(body, 378, 428);

    toast_obj = lv_obj_create(lv_layer_top());
    make_plain(toast_obj);
    lv_obj_set_size(toast_obj, 370, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(toast_obj, lv_color_hex(kHigh), 0);
    lv_obj_set_style_bg_opa(toast_obj, LV_OPA_90, 0);
    lv_obj_set_style_border_width(toast_obj, 1, 0);
    lv_obj_set_style_border_color(toast_obj, lv_color_hex(kOutline), 0);
    lv_obj_set_style_radius(toast_obj, 18, 0);
    lv_obj_set_style_pad_hor(toast_obj, 14, 0);
    lv_obj_set_style_pad_ver(toast_obj, 10, 0);
    lv_obj_align(toast_obj, LV_ALIGN_BOTTOM_MID, 0, -18);
    toast_text = make_label(toast_obj, "", kWhite, font_sc_14());
    lv_obj_set_width(toast_text, LV_PCT(100));
    lv_label_set_long_mode(toast_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(toast_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_flag(toast_obj, LV_OBJ_FLAG_HIDDEN);

    open_record_page();
    refresh_status_bar(true);
    ui_timer = lv_timer_create(on_tick, 100, nullptr);
}

}  // namespace app
