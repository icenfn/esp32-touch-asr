#include "ui_internal.hpp"

#include "ime.hpp"
#include "memo.hpp"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <vector>

namespace app::ui {
namespace {

lv_obj_t *search_box = nullptr, *memo_rows = nullptr, *memo_page_label = nullptr;
std::string query;
std::vector<memo::Match> matches;
size_t memo_page = 0;
bool search_pending = false;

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
        const auto hit = matches[index];
        const auto *n = memo::get(hit.id);
        auto *card = make_card(memo_rows, kSurface, 18, kOutline);
        lv_obj_set_pos(card, 0, row * 86);
        lv_obj_set_size(card, 378, 78);
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(card, lv_color_hex(kHigh), LV_STATE_PRESSED);
        bind_event(card, LV_EVENT_CLICKED, [hit](lv_event_t *) {
            if (!search_pending) open_editor(hit.id, hit.offset);
        });
        const char *start = n->text + hit.offset;
        size_t len = strnlen(start, 96);
        while (len && (start[len] & 0xc0) == 0x80) --len;
        std::string preview = hit.offset ? "…" : "";
        preview.append(start, len);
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

void leave_memos_page() {
    search_pending = false;
    search_box = memo_rows = memo_page_label = nullptr;
    matches.clear();
}
}  // namespace

void update_memos_page() {
    if (search_pending) search_memos();
}

void open_all_memos() {
    query.clear();
    memo_page = 0;
    open_memos();
}

void open_memos() {
    if (!memo::ready()) { show_toast("备忘录存储不可用"); return; }
    start_page(Page::Memos, leave_memos_page);
    heading("备忘录", open_record_page);
    lv_obj_set_pos(button(body, "+ 新建", 92, 40, [] { open_editor(0); }, kAccent, kOnAccent), 286, 2);
    search_box = text_field(query.c_str(), true);
    ime::attach(search_box, 128);
    bind_event(search_box, LV_EVENT_VALUE_CHANGED, [](lv_event_t *) {
        search_pending = true;
        memo_page = 0;
        lv_timer_ready(ui_timer);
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
    if (memo::has_unavailable_notes()) show_toast("部分备忘录读取失败，已保留原数据");
}

}  // namespace app::ui
