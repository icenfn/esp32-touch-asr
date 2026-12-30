#include "ui.hpp"
#include "ui_internal.hpp"

#include "audio.hpp"
#include "board.hpp"
#include "ime.hpp"
#include "settings.hpp"

#include "bsp/esp-bsp.h"
#include "bsp/display.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace app {
namespace ui {

lv_obj_t *body = nullptr;
lv_timer_t *ui_timer = nullptr;

namespace {
Page page = Page::Record;
void (*leave_page)() = nullptr;

lv_obj_t *clock_label = nullptr;
lv_obj_t *battery_fill = nullptr;
lv_obj_t *battery_text = nullptr;
lv_obj_t *charge_icon = nullptr;
lv_obj_t *toast_obj = nullptr;
lv_obj_t *toast_text = nullptr;
uint32_t toast_until = 0;
uint32_t seen_audio_rev = UINT32_MAX;
uint32_t last_clock = 0;
bool screen_off = false;
lv_obj_t *wake_catcher = nullptr;  // full-screen touch layer while the screen is off
lv_point_t wake_press_pt{};
uint32_t wake_press_tick = 0;
bool wake_press_ok = false;
lv_obj_t *modal = nullptr;
}  // namespace

Page current_page() { return page; }
bool modal_open() { return modal != nullptr; }

void apply_brightness(int value) {
    if (!screen_off) (void)bsp_display_brightness_set(value);
}

void show_toast(const std::string &text) {
    if (!toast_obj || !toast_text || text.empty()) return;
    lv_label_set_text(toast_text, text.c_str());
    lv_obj_remove_flag(toast_obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(toast_obj);
    toast_until = lv_tick_get() + 2800;
}

void close_modal() {
    if (!modal) return;
    lv_obj_delete(modal);
    modal = nullptr;
}

lv_obj_t *dialog(int width, int height) {
    modal = make_card(lv_layer_top(), 0, 0, 0);
    lv_obj_set_size(modal, BSP_LCD_H_RES, BSP_LCD_V_RES);
    lv_obj_set_style_bg_opa(modal, LV_OPA_60, 0);
    lv_obj_add_flag(modal, LV_OBJ_FLAG_CLICKABLE);
    auto *panel = make_card(modal, kCard, 22, kOutline);
    lv_obj_set_size(panel, width, height);
    lv_obj_center(panel);
    return panel;
}

void start_page(Page next, void (*on_leave)()) {
    // Detach overlays while their fields still exist, then release page state.
    ime::close();
    close_modal();
    // Clear the old toast first so a save error on exit remains visible.
    lv_obj_add_flag(toast_obj, LV_OBJ_FLAG_HIDDEN);
    toast_until = 0;
    if (leave_page) leave_page();
    leave_page = on_leave;
    page = next;
    lv_obj_invalidate(body);
    lv_obj_clean(body);
}

namespace {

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
    board::set_pwr_wake(false);
    lv_timer_resume(ui_timer);
    lv_timer_ready(ui_timer);
    refresh_status_bar(true);
    lv_display_trigger_activity(nullptr);
    apply_brightness(settings.s.brightness);
}

void enter_screen_off() {
    if (screen_off) return;
    if (page == Page::Settings && !flush_settings(true)) return;
    board::set_pwr_wake(settings.s.wake_method == kWakePwr);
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

void on_boot_press() {
    if (screen_off) wake_screen();
    ui_boot_press();
}

void ui_pwr_press() {
    if (screen_off && settings.s.wake_method == kWakePwr) wake_screen();
}

// ---------------------------------------------------------------------------
// Timer

void on_tick(lv_timer_t *timer) {
    const uint32_t now = lv_tick_get();
    AudioStatus a = audio.status();
    if (a.revision != seen_audio_rev) {
        seen_audio_rev = a.revision;
        if (!a.notice.empty()) show_toast(a.notice);
    }

    // A finished recording can open the result page during this tick.
    if (page == Page::Record) update_record_page(a);
    if (page == Page::Memos) update_memos_page();
    if (page == Page::Settings) flush_settings(false);
    const bool asr_working = page == Page::Result && update_result_page(a);

    if (lv_tick_elaps(last_clock) >= 1000) {
        last_clock = now;
        refresh_status_bar();
        if (page == Page::Settings && !modal) refresh_settings_clock();
    }

    if (toast_until && static_cast<int32_t>(now - toast_until) >= 0) {
        lv_obj_add_flag(toast_obj, LV_OBJ_FLAG_HIDDEN);
        toast_until = 0;
    }

    const bool busy = recording_active() || asr_working || a.state == AudioState::Playing;
    lv_timer_set_period(timer, busy ? 100 : 500);
    const bool keep_awake = busy || record_press_pending() || modal_open();
    if (keep_awake) lv_display_trigger_activity(nullptr);

    const uint32_t timeout_ms =
        static_cast<uint32_t>(std::clamp<int32_t>(settings.s.screen_timeout_s, 5, 30)) * 1000u;
    if (!keep_awake && lv_display_get_inactive_time(nullptr) >= timeout_ms) enter_screen_off();
}

}  // namespace
}  // namespace ui

void ui_start() {
    using namespace ui;
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(kBg), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(screen, lv_color_hex(kWhite), 0);
    lv_obj_set_style_text_font(screen, font_sc_16(), 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

    if (lv_indev_t *indev = bsp_display_get_input_dev()) {
        lv_indev_set_long_press_time(indev, 500);
    }

    board::set_button_events({on_boot_press, ui_boot_long_press, ui_boot_release, ui_pwr_press});

    clock_label = make_label(screen, "--:--", kWhite, &lv_font_montserrat_20);
    lv_obj_align(clock_label, LV_ALIGN_TOP_MID, 0, 9);

    constexpr int battery_x = BSP_LCD_H_RES - 60 - 54;
    charge_icon = make_label(screen, LV_SYMBOL_CHARGE, kAccent, &lv_font_montserrat_16);
    lv_obj_set_pos(charge_icon, battery_x - 22, 11);
    lv_obj_add_flag(charge_icon, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *battery = lv_obj_create(screen);
    make_plain(battery);
    lv_obj_set_pos(battery, battery_x, 9);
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
    lv_obj_set_pos(tip, battery_x + 52, 17);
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
