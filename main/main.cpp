#include "asr.hpp"
#include "audio.hpp"
#include "board.hpp"
#include "memo.hpp"
#include "settings.hpp"
#include "ui.hpp"

#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

using namespace app;

extern "C" void app_main() {
    static const char *TAG = "app";
    settings.init();
    board::init();
    if (bsp_display_start() == nullptr) {
        ESP_LOGE(TAG, "display initialization failed");
        return;
    }
    // Audio / ASR failures must not block the UI: both modules report their
    // state through their status structures and the UI shows a notice.
    if (!audio.init(settings.s.volume)) {
        ESP_LOGE(TAG, "audio task startup failed");
    }
    if (!asr.init()) {
        ESP_LOGE(TAG, "asr task startup failed");
    }
    if (!memo::init()) ESP_LOGE(TAG, "memo storage unavailable");
    bsp_display_lock(0);
    ui_start();
    bsp_display_unlock();
    // AMOLED brightness starts at zero; wait for the first frame, then light
    // up the panel at the persisted brightness.
    vTaskDelay(pdMS_TO_TICKS(80));
    (void)bsp_display_brightness_set(settings.s.brightness);
    ESP_LOGI(TAG, "esp32-touch-asr started");
}
