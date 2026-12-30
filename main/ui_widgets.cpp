#include "ui_internal.hpp"

namespace app::ui {

void bind_event(lv_obj_t *obj, lv_event_code_t code, std::function<void(lv_event_t *)> fn) {
    using Handler = std::function<void(lv_event_t *)>;
    auto *data = new Handler(std::move(fn));
    lv_obj_add_event_cb(obj, [](lv_event_t *e) {
        // Navigation may delete the widget (and its stored callback).
        auto callback = *static_cast<Handler *>(lv_event_get_user_data(e));
        callback(e);
    }, code, data);
    lv_obj_add_event_cb(obj, [](lv_event_t *e) {
        delete static_cast<Handler *>(lv_event_get_user_data(e));
    }, LV_EVENT_DELETE, data);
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
                 std::function<void()> action, uint32_t bg, uint32_t fg) {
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

}  // namespace app::ui
