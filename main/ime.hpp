#pragma once

#include "lvgl.h"
#include <cstddef>

namespace app::ime {
enum class Mode { Letters26, Keypad9, Digits, Symbols };

// Bind once to any LVGL textarea. Touch opens the shared panel; deleting the
// field detaches it. Listen for LV_EVENT_VALUE_CHANGED on the field as usual.
void attach(lv_obj_t *field, size_t max_bytes, int compact_height = 0,
            Mode initial = Mode::Letters26, bool show = false);
bool commit();  // false if the current input cannot be committed
bool composing();
void close();   // discard pending composition; already entered text stays
}  // namespace app::ime
