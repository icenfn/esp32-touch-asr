#include "ui_internal.hpp"

#include "asr.hpp"
#include "audio.hpp"
#include "settings.hpp"

#include <algorithm>
#include <cstdio>

namespace app::ui {
namespace {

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

void refresh_result_view(const AsrStatus &st, bool force = false);
void refresh_playback_view(const AudioStatus &s);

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

void on_play_clicked() {
    if (current_page() != Page::Result || !current_rec) return;
    const AudioStatus s = audio.status();
    if (s.state == AudioState::Playing) {
        audio.stop();
    } else if (s.state == AudioState::Recording) {
        show_toast("正在录音，暂时无法回放");
    } else if (!audio.play(current_rec, settings.s.volume)) {
        show_toast("音频任务忙，请稍后再试");
    }
    lv_timer_set_period(ui_timer, 100);
    refresh_playback_view(audio.status());
}

void on_retry_clicked() {
    if (current_page() != Page::Result || !current_rec) return;
    lv_timer_set_period(ui_timer, 100);
    asr.submit(current_rec);
    refresh_result_view(asr.status(), true);
}

void build_result_page() {
    heading("识别结果", open_record_page);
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

    res_spinner = nullptr;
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
    lv_obj_t *again = button(actions, "再次录音", 0, 44, open_record_page, kAccent, kOnAccent);
    lv_obj_set_flex_grow(again, 1);
}

void refresh_result_view(const AsrStatus &st, bool force) {
    if (current_page() != Page::Result || !res_text_label) return;
    if (!force && st.state == last_result.state && st.job_id == last_result.job_id &&
        st.segments_done == last_result.segments_done && st.segments_total == last_result.segments_total) return;
    last_result = st;
    if (st.state == AsrState::Done && !st.text.empty()) lv_obj_remove_flag(res_save, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(res_save, LV_OBJ_FLAG_HIDDEN);

    if (res_spinner && st.state != AsrState::Working) {
        lv_obj_delete(res_spinner);
        res_spinner = nullptr;
    }
    switch (st.state) {
        case AsrState::Working: {
            if (!res_spinner) {
                res_spinner = lv_spinner_create(lv_obj_get_parent(res_content));
                lv_obj_set_size(res_spinner, 24, 24);
                lv_obj_set_pos(res_spinner, 340, 9);
                lv_obj_remove_flag(res_spinner, LV_OBJ_FLAG_CLICKABLE);
                lv_spinner_set_anim_params(res_spinner, 1000, 270);
                lv_obj_set_style_arc_width(res_spinner, 3, LV_PART_MAIN);
                lv_obj_set_style_arc_color(res_spinner, lv_color_hex(kOutline), LV_PART_MAIN);
                lv_obj_set_style_arc_width(res_spinner, 3, LV_PART_INDICATOR);
                lv_obj_set_style_arc_color(res_spinner, lv_color_hex(kAccent), LV_PART_INDICATOR);
            }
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
            lv_obj_remove_flag(res_retry_btn, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(res_progress_label, "");
            lv_obj_set_style_text_color(res_text_label, lv_color_hex(kDanger), 0);
            lv_label_set_text(res_text_label, st.error.empty() ? "识别失败，请重试" : st.error.c_str());
            lv_obj_scroll_to_y(res_content, 0, LV_ANIM_OFF);
            break;
        }
        default: {
            lv_obj_remove_flag(res_retry_btn, LV_OBJ_FLAG_HIDDEN);
            lv_label_set_text(res_progress_label, "");
            lv_obj_set_style_text_color(res_text_label, lv_color_hex(kMuted), 0);
            lv_label_set_text(res_text_label, "等待识别任务");
            break;
        }
    }
}

void refresh_playback_view(const AudioStatus &s) {
    if (current_page() != Page::Result || !res_play_label) return;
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

void leave_result_page() {
    if (audio.status().state == AudioState::Playing) audio.stop();
    asr.cancel();
    current_rec.reset();
    last_result = {};
    last_play_playing = false;
    last_duration_text.clear();
    res_duration_label = res_play_label = res_progress = res_spinner = nullptr;
    res_content = res_text_label = res_progress_label = res_retry_btn = res_save = nullptr;
}
}  // namespace

void open_result_page(std::shared_ptr<Recording> rec) {
    if (!rec) return;
    start_page(Page::Result, leave_result_page);
    current_rec = std::move(rec);
    build_result_page();
    asr.submit(current_rec);
    refresh_result_view(asr.status(), true);
    refresh_playback_view(audio.status());
}

bool update_result_page(const AudioStatus &s) {
    if (last_result.state == AsrState::Working) refresh_result_view(asr.status());
    refresh_playback_view(s);
    return last_result.state == AsrState::Working;
}

}  // namespace app::ui
