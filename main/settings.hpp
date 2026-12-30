#pragma once
#include <cstdint>

namespace app {

// User-visible preferences persisted to NVS. Date/time lives in the PCF85063
// RTC instead and is therefore not part of this struct.
// How the screen is woken while it is dimmed off.
enum WakeMethod : int32_t {
    kWakeTap = 0,     // tap on the touch screen
    kWakeSwipeUp = 1, // upward swipe on the touch screen
    kWakePwr = 2,     // press the side PWR button
};

struct Settings {
    int32_t volume = 70;            // 0..100
    int32_t brightness = 70;        // 1..100
    int32_t screen_timeout_s = 15;  // 5..30
    int32_t vibration_enabled = 1;  // 0 or 1
    int32_t vibration_ms = 80;      // 10..500
    int32_t wake_method = kWakeTap; // WakeMethod 0..2
};

class SettingsStore {
public:
    bool init();
    bool changed() const;
    bool save();
    void sanitize();
    Settings s;

private:
    // An absent key is equivalent to the defaults. Keep metadata out of the blob.
    Settings saved_{};
    bool saved_valid_ = true;
};

extern SettingsStore settings;

}  // namespace app
