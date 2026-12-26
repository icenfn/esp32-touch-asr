#include "ime.hpp"
#include "fonts.hpp"
#include "ime_dict.hpp"

#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace app::ime {
namespace {
constexpr const char *kLower[] = {
    "q","w","e","r","t","y","u","i","o","p","\n",
    "a","s","d","f","g","h","j","k","l","\n",
    "z","x","c","v","b","n","m",""};
constexpr const char *kUpper[] = {
    "Q","W","E","R","T","Y","U","I","O","P","\n",
    "A","S","D","F","G","H","J","K","L","\n",
    "Z","X","C","V","B","N","M",""};
constexpr const char *kNine[] = {
    "1 .,!", "2 abc", "3 def", "\n", "4 ghi", "5 jkl", "6 mno", "\n", "7 pqrs", "8 tuv", "9 wxyz", ""};
constexpr const char *kDigits[] = {"1","2","3","-","\n","4","5","6","+","\n","7","8","9","0",""};
constexpr const char *kSymbols[] = {
    "，","。","！","？","、","：","；","…","—","\n",
    "（","）","《","》","“","”","【","】","￥","\n",
    ",",".","!","?",":",";","@","-","/",""};
constexpr const char *kMore[] = {
    "#","$","%","&","*","+","=","_","~","\n",
    "(",")","[","]","{","}","<",">","|","\n",
    "'","\"","`","^","\\","/","@",",",".",""};
constexpr size_t kPage = 4;
struct Field {
    lv_obj_t *obj;
    size_t limit;
    int compact, height;
    Mode initial;
};
Field *target = nullptr;
lv_obj_t *panel, *hint, *choices, *toolbar, *keys, *actions;
Mode mode;
bool chinese = true, upper = false, more = false;
std::string code;
std::vector<std::string> words;
size_t first = 0;
const char *choice_map[] = {"<", " ", " ", " ", " ", ">", ""};
const char *tool_map[] = {"26键", "9键", "123", "符号", "中/英", ""};
const char *action_map[] = {"，", "空格", "换行", "退格", "完成", ""};

void set_map(lv_obj_t *matrix, const char *const *map) {
    lv_buttonmatrix_set_selected_button(matrix, LV_BUTTONMATRIX_BUTTON_NONE);
    lv_buttonmatrix_set_map(matrix, map);
    lv_buttonmatrix_set_button_ctrl_all(matrix, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
    lv_buttonmatrix_set_button_ctrl_all(matrix, LV_BUTTONMATRIX_CTRL_CLICK_TRIG);
}

void candidates(const char *message = nullptr) {
    const char *idle = mode == Mode::Digits ? "数字" : mode == Mode::Symbols ? "常用符号" :
                       chinese ? "中文拼音" : upper ? "英文大写" : "英文小写";
    lv_label_set_text(hint, message ? message : code.empty() ? idle : code.c_str());
    if (words.empty()) {
        lv_obj_add_flag(choices, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    for (size_t i = 0; i < kPage; ++i) {
        choice_map[i + 1] = first + i < words.size() ? words[first + i].c_str() : " ";
    }
    choice_map[0] = first ? "<" : " ";
    choice_map[5] = first + kPage < words.size() ? ">" : " ";
    set_map(choices, choice_map);
    for (int i = 1; i <= 4; ++i) lv_buttonmatrix_set_button_width(choices, i, 2);
    lv_obj_remove_flag(choices, LV_OBJ_FLAG_HIDDEN);
}

void reset() {
    code.clear();
    first = 0;
    // LVGL retains pointers to map strings between events.
    std::fill(choice_map + 1, choice_map + 5, " ");
    words.clear();
}

void lookup() {
    using namespace ime_dict;
    const auto *end = kEntries + kEntryCount;
    auto *it = std::lower_bound(kEntries, end, code,
        [](const Entry &entry, const std::string &s) { return s.compare(entry.key) > 0; });
    if (it != end && code == it->key) {
        std::string_view list(it->words);
        while (!list.empty()) {
            size_t n = list.find(' ');
            words.emplace_back(list.substr(0, n));
            if (n == list.npos) break;
            list.remove_prefix(n + 1);
        }
    } else {
        for (; it != end && words.size() < 16 && !std::strncmp(it->key, code.c_str(), code.size()); ++it) {
            words.emplace_back(it->words, std::strcspn(it->words, " "));
        }
    }
    candidates();
}

bool insert(const char *s) {
    if (std::strlen(lv_textarea_get_text(target->obj)) + std::strlen(s) > target->limit) {
        candidates("长度已达上限");
        return false;
    }
    lv_textarea_add_text(target->obj, s);
    return true;
}

bool choose(size_t i) {
    if (i >= words.size() || !insert(words[i].c_str())) return false;
    reset();
    candidates();
    return true;
}

void layout() {
    const bool symbols = mode == Mode::Symbols;
    const bool digits = mode == Mode::Digits;
    tool_map[4] = chinese ? "中 / 英" : "英 / 中";
    action_map[0] = symbols ? "更多" : digits ? "." : chinese ? "，" : upper ? "abc" : "ABC";
    action_map[2] = lv_textarea_get_one_line(target->obj) ? "清空" : "换行";
    set_map(toolbar, tool_map);
    lv_buttonmatrix_clear_button_ctrl_all(toolbar, LV_BUTTONMATRIX_CTRL_CHECKED);
    lv_buttonmatrix_set_button_ctrl(toolbar, static_cast<unsigned>(mode), LV_BUTTONMATRIX_CTRL_CHECKED);
    set_map(keys, symbols ? (more ? kMore : kSymbols) : digits ? kDigits :
            mode == Mode::Keypad9 ? kNine : (!chinese && upper ? kUpper : kLower));
    set_map(actions, action_map);
    lv_buttonmatrix_clear_button_ctrl(actions, 3, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
    lv_buttonmatrix_set_button_ctrl(actions, 4, LV_BUTTONMATRIX_CTRL_CHECKED);
    candidates();
}

void key_pressed(const char *text) {
    if (mode == Mode::Digits || mode == Mode::Symbols || (!chinese && mode == Mode::Letters26)) {
        insert(text);
    } else if (mode == Mode::Keypad9 && text[0] == '1') {
        if (commit()) insert(chinese ? "。" : ".");
    } else if (!chinese) {
        reset();
        code = text;
        for (const char *p = text + 2; *p; ++p) words.emplace_back(1, upper ? *p - 'a' + 'A' : *p);
        candidates();
    } else if (code.size() < 12) {
        auto next = code + text[0];
        reset();
        code.swap(next);
        lookup();
    }
}

void action(unsigned id) {
    if (id == 3) {
        if (code.empty()) {
            lv_textarea_delete_char(target->obj);
            candidates();
        } else {
            auto next = chinese ? code.substr(0, code.size() - 1) : std::string{};
            reset();
            code.swap(next);
            if (code.empty()) candidates();
            else lookup();
        }
    } else if (id == 1) {
        if (code.empty()) insert(" ");
        else commit();
    } else if (id == 2 && lv_textarea_get_one_line(target->obj)) {
        reset();
        lv_textarea_set_text(target->obj, "");
        candidates();
    } else if (id == 4) {
        if (commit()) close();
    } else if (id == 2) {
        if (commit()) insert("\n");
    } else if (mode == Mode::Symbols) {
        more = !more;
        layout();
    } else if (mode == Mode::Digits) {
        insert(".");
    } else if (!chinese) {
        upper = !upper;
        reset();
        layout();
    } else if (commit()) insert("，");
}

void pressed(lv_event_t *e) {
    auto *obj = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
    const auto id = lv_buttonmatrix_get_selected_button(obj);
    if (!target || id == LV_BUTTONMATRIX_BUTTON_NONE) return;
    if (obj == keys) key_pressed(lv_buttonmatrix_get_button_text(keys, id));
    else if (obj == actions) action(id);
    else if (obj == toolbar) {
        reset();
        more = false;
        if (id == 4) {
            chinese = !chinese;
            if (mode == Mode::Digits || mode == Mode::Symbols) mode = Mode::Letters26;
        } else mode = static_cast<Mode>(id);
        layout();
    } else if (obj == choices) {
        if (id == 0 && first) first -= kPage;
        else if (id == 5 && first + kPage < words.size()) first += kPage;
        else if (id >= 1 && id <= 4) { choose(first + id - 1); return; }
        candidates();
    }
}

lv_obj_t *matrix(int x, int y, int w, int h) {
    auto *m = lv_buttonmatrix_create(panel);
    lv_obj_remove_style_all(m);
    lv_obj_remove_flag(m, LV_OBJ_FLAG_CLICK_FOCUSABLE);
    lv_obj_set_pos(m, x, y);
    lv_obj_set_size(m, w, h);
    lv_obj_set_style_pad_row(m, 4, 0);
    lv_obj_set_style_pad_column(m, 3, 0);
    lv_obj_set_style_text_font(m, font_sc_16(), LV_PART_ITEMS);
    lv_obj_set_style_radius(m, 9, LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x292E35), LV_PART_ITEMS);
    lv_obj_set_style_text_color(m, lv_color_hex(0xF2F4F8), LV_PART_ITEMS);
    for (unsigned state : {LV_STATE_CHECKED, LV_STATE_PRESSED}) {
        lv_obj_set_style_bg_color(m, lv_color_hex(0xB7C7FF), LV_PART_ITEMS | state);
        lv_obj_set_style_text_color(m, lv_color_hex(0x1D2B4D), LV_PART_ITEMS | state);
    }
    lv_obj_add_event_cb(m, pressed, LV_EVENT_VALUE_CHANGED, nullptr);
    return m;
}

void open(Field *field) {
    if (target == field) return;
    close();
    target = field;
    mode = field->initial;
    more = false;
    if (field->compact) {
        lv_obj_update_layout(field->obj);
        field->height = lv_obj_get_height(field->obj);
        lv_obj_set_height(field->obj, field->compact);
    }
    panel = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(panel);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(panel, 410, 276);
    lv_obj_align(panel, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x191C20), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    hint = lv_label_create(panel);
    lv_obj_set_style_text_color(hint, lv_color_hex(0xB7C7FF), 0);
    lv_obj_set_style_text_font(hint, font_sc_14(), 0);
    lv_obj_set_pos(hint, 12, 12);
    lv_obj_set_width(hint, 108);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_CLIP);
    choices = matrix(122, 4, 278, 38);
    toolbar = matrix(10, 46, 390, 36);
    keys = matrix(10, 87, 390, 124);
    actions = matrix(28, 216, 354, 40);
    layout();
}
}  // namespace

void attach(lv_obj_t *field, size_t max_bytes, int compact_height, Mode initial, bool show) {
    auto *binding = new Field{field, max_bytes, compact_height, 0, initial};
    lv_obj_add_event_cb(field, [](lv_event_t *e) {
        auto *f = static_cast<Field *>(lv_event_get_user_data(e));
        if (lv_event_get_code(e) == LV_EVENT_CLICKED) open(f);
        if (lv_event_get_code(e) == LV_EVENT_DELETE) {
            if (target == f) { f->compact = 0; close(); }
            delete f;
        }
    }, LV_EVENT_ALL, binding);
    if (show) open(binding);
}

bool composing() { return !code.empty(); }

bool commit() {
    if (code.empty()) return true;
    if (!words.empty()) return choose(first);
    candidates("请检查拼音");
    return false;
}

void close() {
    if (!target) return;
    if (target->compact) lv_obj_set_height(target->obj, target->height);
    target = nullptr;
    lv_obj_delete(panel);
    panel = nullptr;
    reset();
}
}  // namespace app::ime
