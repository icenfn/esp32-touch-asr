#pragma once

namespace app {
namespace board {

// Initializes AXP2101 PMU rails, PCF85063 RTC, and the vibration motor GPIO.
// Must be called before the display and audio subsystems.
void init();

int battery_percent();  // -1 when unavailable
bool charging();
bool clock_valid();
bool set_datetime(int year, int month, int day, int hour, int minute, int second);
bool shutdown_device();

// Non-blocking one-shot vibration pulse, active-high on GPIO18.
void vibrate(int ms);

}  // namespace board
}  // namespace app
