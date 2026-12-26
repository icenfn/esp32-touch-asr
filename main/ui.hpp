#pragma once

namespace app {

// Builds the LVGL screen. Must be called with the display lock held after
// audio.init() and asr.init().
void ui_start();

}  // namespace app
