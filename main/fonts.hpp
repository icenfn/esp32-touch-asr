#pragma once

#include "lvgl.h"

// Noto Sans SC subsets generated with lv_font_conv (4 bpp, compressed,
// LVGL binary format). Each generated font contains the Latin range plus the
// CJK glyphs it needs; glyphs outside a subset fall back to Montserrat for
// LVGL's private-use icon symbols (LV_SYMBOL_*).
extern "C" {
extern const lv_font_t app_font_sc_14;
extern const lv_font_t app_font_sc_16;
extern const lv_font_t app_font_sc_20;
extern const lv_font_t app_font_sc_24;
}

namespace app {

inline lv_font_t *font_sc_14() {
    static lv_font_t f = [] {
        lv_font_t copy = app_font_sc_14;
        copy.fallback = &lv_font_montserrat_14;
        return copy;
    }();
    return &f;
}

inline lv_font_t *font_sc_16() {
    static lv_font_t f = [] {
        lv_font_t copy = app_font_sc_16;
        copy.fallback = &lv_font_montserrat_16;
        return copy;
    }();
    return &f;
}

inline lv_font_t *font_sc_20() {
    static lv_font_t f = [] {
        lv_font_t copy = app_font_sc_20;
        copy.fallback = &lv_font_montserrat_20;
        return copy;
    }();
    return &f;
}

inline lv_font_t *font_sc_24() {
    static lv_font_t f = [] {
        lv_font_t copy = app_font_sc_24;
        copy.fallback = &lv_font_montserrat_24;
        return copy;
    }();
    return &f;
}

}  // namespace app
