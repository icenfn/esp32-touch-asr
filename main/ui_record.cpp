#include "ui_internal.hpp"

#include "audio.hpp"
#include "board.hpp"
#include "settings.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace app::ui {
namespace {
constexpr uint32_t kRec = 0xE5484D;

bool boot_owned_press = false;  // BOOT press is showing the press hint
bool boot_active = false;       // capture was started by BOOT

// Record page widgets and state.
lv_obj_t *rec_arc = nullptr;
lv_obj_t *rec_button = nullptr;
lv_obj_t *rec_mic = nullptr;
lv_obj_t *rec_stop = nullptr;
lv_obj_t *rec_hint = nullptr;
lv_obj_t *rec_sub = nullptr;
bool rec_active = false;
bool rec_stop_requested = false;
bool rec_pressed_short = false;
uint32_t record_start_id = 0;
uint32_t rec_limit_ms = 0;
uint32_t rec_notice_rev = 0;

void set_record_visual(bool recording) {
    if (!rec_button) return;
    const uint32_t color = recording ? kRec : kAccent;
    lv_obj_set_style_bg_color(rec_button, lv_color_hex(color), 0);
    lv_obj_set_style_shadow_color(rec_button, lv_color_hex(color), 0);
    lv_obj_set_style_arc_color(rec_arc, lv_color_hex(color), LV_PART_INDICATOR);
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
    if (current_page() != Page::Record || rec_active || !rec_button) return;
    rec_pressed_short = false;
    const AudioStatus s = audio.status();
    if (!s.ready) {
        show_record_idle();
        show_toast("音频尚未就绪");
        return;
    }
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
    lv_timer_set_period(ui_timer, 100);
    rec_stop_requested = false;
    set_record_visual(true);
    lv_arc_set_value(rec_arc, 1000);
    lv_obj_set_style_text_color(rec_hint, lv_color_hex(kWhite), 0);
    lv_label_set_text(rec_hint, "正在启动…");
    lv_label_set_text(rec_sub, "请对着麦克风说话");
}

void end_press() {
    if (current_page() != Page::Record || !rec_button) return;
    if (rec_active) {
        if (!rec_stop_requested) {
            rec_stop_requested = true;
            audio.stop();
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

void leave_record_page() {
    rec_arc = rec_button = rec_mic = rec_stop = rec_hint = rec_sub = nullptr;
    rec_active = rec_stop_requested = rec_pressed_short = false;
    boot_owned_press = boot_active = false;
}
}  // namespace

bool recording_active() { return rec_active; }
bool record_press_pending() { return rec_pressed_short; }

// BOOT mirrors the on-screen record button and vibrates on press.
void ui_boot_press() {
    if (current_page() != Page::Record || !rec_button || rec_active || rec_pressed_short) return;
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
    if (current_page() != Page::Record || rec_active || !rec_button) return;
    boot_active = true;
    begin_recording(false);  // already vibrated at the moment of press
}

void ui_boot_release() {
    const bool owned = boot_owned_press || boot_active;
    boot_owned_press = false;
    boot_active = false;
    if (owned && current_page() == Page::Record) end_press();
}

void open_record_page() {
    start_page(Page::Record, leave_record_page);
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

    auto *rec_mic_capsule = make_card(rec_mic, kOnAccent, 17, 0);
    lv_obj_set_pos(rec_mic_capsule, 15, 0);
    lv_obj_set_size(rec_mic_capsule, 34, 58);

    auto *rec_mic_holder = lv_arc_create(rec_mic);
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

    auto *rec_mic_stem = make_card(rec_mic, kOnAccent, 3, 0);
    lv_obj_set_pos(rec_mic_stem, 29, 70);
    lv_obj_set_size(rec_mic_stem, 6, 12);

    auto *rec_mic_base = make_card(rec_mic, kOnAccent, 3, 0);
    lv_obj_set_pos(rec_mic_base, 19, 81);
    lv_obj_set_size(rec_mic_base, 26, 5);

    rec_stop = make_card(rec_button, kWhite, 10, 0);
    lv_obj_set_size(rec_stop, 38, 38);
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
        open_all_memos();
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
    bind_event(rec_button, LV_EVENT_LONG_PRESSED, [](lv_event_t *) {
        if (rec_pressed_short && !boot_owned_press) begin_recording();
    });
    auto release = [](lv_event_t *) {
        if (!boot_owned_press && !boot_active) end_press();
    };
    bind_event(rec_button, LV_EVENT_RELEASED, release);
    bind_event(rec_button, LV_EVENT_PRESS_LOST, release);
}

void update_record_page(const AudioStatus &s) {
    if (!rec_button || !rec_active) return;

    if (s.recording_id != record_start_id) {
        // The worker finalized the take (release, memory limit or read error).
        auto finished = audio.take_recording();
        rec_active = false;
        rec_stop_requested = false;
        if (finished && finished->samples) {
            open_result_page(std::move(finished));
        } else {
            show_record_idle();
            if (s.revision == rec_notice_rev) show_toast("录音太短，请长按并说话");
        }
        return;
    }

    if (s.state == AudioState::Recording) {
        if (rec_stop_requested) return;
        const int64_t remaining_ms =
            std::max<int64_t>(0, static_cast<int64_t>(rec_limit_ms) - static_cast<int64_t>(s.recorded_ms));
        char hint[48];
        std::snprintf(hint, sizeof(hint), "剩余 %.1f 秒", static_cast<double>(remaining_ms) / 1000.0);
        lv_label_set_text(rec_hint, hint);
        lv_obj_set_style_text_color(rec_hint,
                                    lv_color_hex(remaining_ms <= 3000 ? kDanger : kWhite), 0);
        if (std::strcmp(lv_label_get_text(rec_sub), "松手结束并自动识别"))
            lv_label_set_text(rec_sub, "松手结束并自动识别");
        if (rec_limit_ms > 0) {
            const int32_t permille = static_cast<int32_t>(
                std::clamp<int64_t>(remaining_ms * 1000 / rec_limit_ms, 0, 1000));
            lv_arc_set_value(rec_arc, permille);
        }
    } else if (s.revision != rec_notice_rev) {
        // Start was rejected by the audio worker (busy, not ready, no memory).
        rec_active = false;
        rec_stop_requested = false;
        show_record_idle();
    }
}

}  // namespace app::ui
