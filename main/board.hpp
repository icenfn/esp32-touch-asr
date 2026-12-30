#pragma once

namespace app {
namespace board {

// Physical side buttons reported by the board button task. All callbacks are
// invoked from that task with the LVGL display lock held.
struct ButtonEvents {
    void (*on_boot_press)() = nullptr;       // BOOT (GPIO0) debounced press
    void (*on_boot_long_press)() = nullptr;  // BOOT still held after ~500 ms
    void (*on_boot_release)() = nullptr;     // BOOT released
    void (*on_pwr_press)() = nullptr;        // PWR button (AXP2101 PKEY) pressed
};

// Initializes AXP2101 PMU rails, PCF85063 RTC, and the vibration motor GPIO.
// Must be called before the display and audio subsystems.
void init();

// Starts the side-button task once the display/LVGL lock is ready.
// Calling again only replaces the callback set.
void set_button_events(const ButtonEvents &events);

// Arm PKEY polling only while the screen is off and PWR wake is selected.
// Called under the display lock. BOOT remains independent of this setting.
void set_pwr_wake(bool enabled);

int battery_percent();  // -1 when unavailable
bool charging();
bool clock_valid();
int days_in_month(int year, int month);
bool set_datetime(int year, int month, int day, int hour, int minute, int second);

// Non-blocking one-shot vibration pulse, active-high on GPIO18.
void vibrate(int ms);

}  // namespace board
}  // namespace app
