#include "ui_internal.hpp"

#include "board.hpp"
#include "ime.hpp"
#include "memo.hpp"

#include <algorithm>
#include <cstring>
#include <ctime>

namespace app::ui {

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

namespace {
void confirm(const char *prompt, const char *ok, std::function<void()> action) {
    auto *panel = dialog(330, 150);
    lv_obj_align(make_label(panel, prompt, kWhite, font_sc_20()), LV_ALIGN_TOP_MID, 0, 26);
    lv_obj_set_pos(button(panel, "取消", 136, 44, close_modal, kHigh), 20, 82);
    lv_obj_set_pos(button(panel, ok, 136, 44, [action = std::move(action)] {
        close_modal();
        action();
    }, kHigh, kDanger), 172, 82);
}
}  // namespace

void open_editor(int id, size_t offset) {
    start_page(Page::Editor);
    auto *note = memo::get(id);
    const char *initial = note ? note->text : "";
    auto *field = text_field(initial, false);
    if (note) {
        const auto pos = std::count_if(initial, initial + offset, [](char c) { return (c & 0xc0) != 0x80; });
        lv_textarea_set_cursor_pos(field, pos);
    }
    heading(note ? "备忘录" : "新建", [field, initial] {
        if (ime::composing() || std::strcmp(lv_textarea_get_text(field), initial))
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
        open_all_memos();
        show_toast("已保存");
    }, kAccent, kOnAccent), 294, 2);
    ime::attach(field, memo::kMaxBytes, 116, ime::Mode::Letters26, !note);
}

}  // namespace app::ui
