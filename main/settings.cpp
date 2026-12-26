#include "settings.hpp"

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include <algorithm>
#include <cstring>

namespace app {
namespace {
constexpr const char *TAG = "settings";
constexpr const char *NS = "appcfg";
constexpr const char *KEY = "cfg";
}  // namespace

SettingsStore settings;

void SettingsStore::sanitize() {
    s.volume = std::clamp<int32_t>(s.volume, 0, 100);
    s.brightness = std::clamp<int32_t>(s.brightness, 1, 100);
    s.screen_timeout_s = std::clamp<int32_t>(s.screen_timeout_s, 5, 30);
    s.vibration_enabled = s.vibration_enabled ? 1 : 0;
    s.vibration_ms = std::clamp<int32_t>(s.vibration_ms, 10, 500);
    s.wake_method = std::clamp<int32_t>(s.wake_method, kWakeTap, kWakePwr);
}

bool SettingsStore::init() {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS partition needs erase: %s", esp_err_to_name(err));
        (void)nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init: %s", esp_err_to_name(err));
        return false;
    }

    nvs_handle_t h = 0;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return false;  // namespace does not exist yet: defaults are fine
    }
    // `loaded` is value-initialized with the struct defaults, so blobs written
    // by older firmware (shorter than the current struct) keep defaults for
    // the fields appended since then.
    Settings loaded{};
    size_t size = sizeof(loaded);
    bool ok = false;
    if (nvs_get_blob(h, KEY, &loaded, &size) == ESP_OK && size >= sizeof(int32_t) &&
        size <= sizeof(loaded)) {
        s = loaded;
        sanitize();
        ok = true;
    }
    nvs_close(h);
    return ok;
}

bool SettingsStore::save() {
    sanitize();
    nvs_handle_t h = 0;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed");
        return false;
    }
    esp_err_t err = nvs_set_blob(h, KEY, &s, sizeof(s));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) ESP_LOGE(TAG, "save failed: %s", esp_err_to_name(err));
    return err == ESP_OK;
}

}  // namespace app
