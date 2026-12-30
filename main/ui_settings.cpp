#include "ui_internal.hpp"

#include "board.hpp"
#include "settings.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace app::ui {
namespace {

// Settings page widgets.
lv_obj_t *settings_date_label = nullptr;
lv_obj_t *settings_time_label = nullptr;

constexpr uint32_t kSaveDelayMs = 600;
uint32_t last_change = 0;
bool save_pending = false;

void update_setting(int32_t &field, int32_t value) {
    if (field == value && save_pending) return;  // don't postpone a pending save
    field = value;
    save_pending = settings.changed();  // reverting a batch cancels it
    last_change = lv_tick_get();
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

void add_slider_row(lv_obj_t *card, const char *name, int min, int max, int32_t &value,
                    const char *unit, void (*on_release)(int) = nullptr,
                    void (*preview)(int) = nullptr) {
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

    // A previous batch can be due mid-drag. Keep previews out of its snapshot.
    bind_event(s, LV_EVENT_VALUE_CHANGED, [s, value_label, fmt, preview](lv_event_t *) {
        const int v = lv_slider_get_value(s);
        lv_label_set_text(value_label, fmt(v).c_str());
        if (preview) preview(v);
    });
    bind_event(s, LV_EVENT_RELEASED, [s, &value, on_release](lv_event_t *) {
        update_setting(value, lv_slider_get_value(s));
        if (on_release) on_release(value);
    });
}

}  // namespace

bool flush_settings(bool force) {
    if (!save_pending || (!force && lv_tick_elaps(last_change) < kSaveDelayMs)) return true;
    save_pending = false;  // retry failures on the next edit, never on every tick
    if (settings.save()) return true;
    show_toast("保存失败，请检查 NVS 存储");
    lv_display_trigger_activity(nullptr);
    return false;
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
        if (std::strcmp(lv_label_get_text(settings_date_label), date)) {
            lv_obj_set_style_text_color(settings_date_label, lv_color_hex(kWhite), 0);
            lv_label_set_text(settings_date_label, date);
        }
        if (std::strcmp(lv_label_get_text(settings_time_label), clock)) lv_label_set_text(settings_time_label, clock);
    } else if (!*lv_label_get_text(settings_date_label)) {
        lv_obj_set_style_text_color(settings_date_label, lv_color_hex(kDanger), 0);
        lv_label_set_text(settings_date_label, "日期与时间未设置");
        lv_label_set_text(settings_time_label, "点击右侧按钮进行调整");
    }
}

namespace {
void open_datetime_modal() {
    if (current_page() != Page::Settings || modal_open()) return;

    int year = 2026, month = 1, day = 1, hour = 12, minute = 0;
    if (board::clock_valid()) {
        const time_t now = time(nullptr);
        tm t{};
        localtime_r(&now, &t);
        year = std::clamp(t.tm_year + 1900, 2024, 2099);
        month = std::clamp(t.tm_mon + 1, 1, 12);
        day = std::clamp(t.tm_mday, 1, board::days_in_month(year, month));
        hour = std::clamp(t.tm_hour, 0, 23);
        minute = std::clamp(t.tm_min, 0, 59);
    }

    auto *panel = dialog(374, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(panel, 16, 0);
    lv_obj_set_style_pad_row(panel, 12, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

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

    auto numbered = [](int first, int last) {
        std::string s;
        char b[12];
        for (int i = first; i <= last; ++i) {
            if (i > first) s += '\n';
            std::snprintf(b, sizeof(b), "%02d", i);
            s += b;
        }
        return s;
    };

    lv_obj_t *r_year = nullptr, *r_month = nullptr, *r_day = nullptr;
    lv_obj_t *r_hour = nullptr, *r_minute = nullptr;
    make_roller(r_year, 76, numbered(2024, 2099), year - 2024, "年");
    make_roller(r_month, 54, numbered(1, 12), month - 1, "月");
    make_roller(r_day, 54, numbered(1, 31), day - 1, "日");
    make_roller(r_hour, 54, numbered(0, 23), hour, "时");
    make_roller(r_minute, 54, numbered(0, 59), minute, "分");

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
        d = std::min(d, board::days_in_month(y, mo));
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
    lv_obj_align(auto_save, LV_ALIGN_TOP_RIGHT, 0, 12);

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
    add_slider_row(av_card, "音量", 0, 100, settings.s.volume, "%");
    add_slider_row(av_card, "亮度", 1, 100, settings.s.brightness, "%", apply_brightness, apply_brightness);
    add_slider_row(av_card, "息屏超时", 5, 30, settings.s.screen_timeout_s, " 秒",
                   [](int) { lv_display_trigger_activity(nullptr); });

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
    lv_obj_set_style_bg_color(sw, lv_color_hex(kAccent), LV_PART_INDICATOR | static_cast<unsigned>(LV_STATE_CHECKED));
    lv_obj_set_style_bg_color(sw, lv_color_hex(kWhite), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_border_width(sw, 0, LV_PART_INDICATOR);
    bind_event(sw, LV_EVENT_VALUE_CHANGED, [sw](lv_event_t *) {
        const bool enabled = lv_obj_has_state(sw, LV_STATE_CHECKED);
        update_setting(settings.s.vibration_enabled, enabled ? 1 : 0);
        if (enabled) board::vibrate(settings.s.vibration_ms);
    });
    add_slider_row(vib_card, "振动时长", 10, 500, settings.s.vibration_ms, " ms",
                   [](int v) { if (settings.s.vibration_enabled) board::vibrate(v); });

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
        for (int idx = 0; idx < 3; ++idx) {
            auto *child = lv_obj_get_child(wm_row, idx);
            const bool selected = idx == cur;
            lv_obj_set_style_bg_color(child, lv_color_hex(selected ? kAccent : kHigh), 0);
            lv_obj_set_style_bg_opa(child, LV_OPA_COVER, 0);
            lv_obj_set_style_border_color(
                child, lv_color_hex(selected ? kAccent : kOutline), 0);
            lv_obj_set_style_text_color(lv_obj_get_child(child, 0), lv_color_hex(selected ? kOnAccent : kWhite), 0);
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
            update_setting(settings.s.wake_method, i);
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

}  // namespace

void open_settings_page() {
    start_page(Page::Settings, [] {
        flush_settings(true);
        settings_date_label = settings_time_label = nullptr;
    });
    build_settings_page();
    refresh_settings_clock();
}

}  // namespace app::ui
