#include "board.hpp"

#include "bsp/esp-bsp.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <sys/time.h>

namespace app {
namespace board {

int days_in_month(int year, int month) {
    static constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 0;
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return month == 2 && leap ? 29 : days[month - 1];
}

namespace {

constexpr const char *TAG = "board";
constexpr uint8_t kPmuAddr = 0x34;
constexpr uint8_t kRtcAddr = 0x51;
constexpr gpio_num_t kVibrationGpio = GPIO_NUM_18;
constexpr gpio_num_t kBootGpio = GPIO_NUM_0;  // BOOT side button, active low
constexpr int kBootDebounceMs = 40;
constexpr int kBootLongPressMs = 500;
constexpr int kButtonPollMs = 20;
constexpr int kPwrPollMs = 120;
constexpr uint8_t kPkeyStatusReg = 0x49;
constexpr uint8_t kPkeyPress = 0x01;

i2c_master_dev_handle_t s_pmu = nullptr;
i2c_master_dev_handle_t s_rtc = nullptr;
bool s_clock_valid = false;
esp_timer_handle_t s_vib_timer = nullptr;
ButtonEvents s_btn_events{};
TaskHandle_t s_btn_task = nullptr;
std::atomic<bool> s_pwr_wake{false};

bool read_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *out, size_t n) {
    return dev && i2c_master_transmit_receive(dev, &reg, 1, out, n, 60) == ESP_OK;
}

bool write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value) {
    uint8_t data[2] = {reg, value};
    return dev && i2c_master_transmit(dev, data, sizeof(data), 60) == ESP_OK;
}

bool update_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t mask, uint8_t value) {
    uint8_t old = 0;
    if (!read_reg(dev, reg, &old, 1)) return false;
    return write_reg(dev, reg, static_cast<uint8_t>((old & ~mask) | (value & mask)));
}

void configure_pmu() {
    // Power rails used by the codec, display and microphone bias. Volatile in
    // the AXP2101, so restore them on every boot (same as factory firmware):
    // ALDO2/ALDO3/ALDO4/BLDO1 = 3300 mV -> code (3300 - 500) / 100 = 28.
    constexpr uint8_t kRegVoltage = 0x1C;
    const uint8_t voltage_regs[] = {0x93, 0x94, 0x95, 0x96};
    for (uint8_t reg : voltage_regs) {
        if (!update_reg(s_pmu, reg, 0x1F, kRegVoltage)) {
            ESP_LOGW(TAG, "PMU voltage rail 0x%02x config failed", reg);
        }
    }
    // 0x90: enable ALDO2 (bit1), ALDO3 (bit2), ALDO4 (bit3), BLDO1 (bit4).
    if (!update_reg(s_pmu, 0x90, 0x1E, 0x1E)) ESP_LOGW(TAG, "PMU rail enable failed");

    // 0x69: charging LED follows charging state (type A control).
    uint8_t led = 0;
    if (read_reg(s_pmu, 0x69, &led, 1)) {
        (void)write_reg(s_pmu, 0x69, static_cast<uint8_t>((led & 0xF9) | 0x01));
    }

    // PWR side button: PKEY positive-edge (press) event, latched in INTSTS2
    // (0x49, bit0). The PMU IRQ line is not wired to the ESP32, so the event
    // is polled over I2C. Enable the event in INTEN2 (0x41) and clear stale
    // status bits from boot.
    (void)update_reg(s_pmu, 0x41, 0x01, 0x01);
    (void)write_reg(s_pmu, 0x48, 0xFF);
    (void)write_reg(s_pmu, 0x49, 0xFF);
    (void)write_reg(s_pmu, 0x4A, 0xFF);
}

int bcd(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
uint8_t to_bcd(int v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }

void read_rtc_into_system() {
    uint8_t d[7]{};
    if (!read_reg(s_rtc, 0x04, d, sizeof(d))) {
        ESP_LOGW(TAG, "RTC read failed");
        return;
    }
    if (d[0] & 0x80) {
        ESP_LOGW(TAG, "RTC oscillator-stop flag set; clock unspecified");
        return;
    }
    const int sec = bcd(d[0] & 0x7F);
    const int min = bcd(d[1] & 0x7F);
    const int hour = bcd(d[2] & 0x3F);
    const int mday = bcd(d[3] & 0x3F);
    const int mon = bcd(d[5] & 0x1F);
    const int year = 2000 + bcd(d[6]);
    if (year < 2024 || year > 2099 || mon < 1 || mon > 12 || mday < 1 ||
        mday > days_in_month(year, mon) || hour > 23 || min > 59 || sec > 59) {
        ESP_LOGW(TAG, "RTC holds an invalid date/time");
        return;
    }
    tm t{};
    t.tm_year = year - 1900;
    t.tm_mon = mon - 1;
    t.tm_mday = mday;
    t.tm_hour = hour;
    t.tm_min = min;
    t.tm_sec = sec;
    t.tm_isdst = 0;
    timeval tv{mktime(&t), 0};
    settimeofday(&tv, nullptr);
    s_clock_valid = true;
    ESP_LOGI(TAG, "RTC time %04d-%02d-%02d %02d:%02d:%02d", year, mon, mday, hour, min, sec);
}

void vib_timeout(void *) {
    gpio_set_level(kVibrationGpio, 0);
}

}  // namespace

void init() {
    esp_pm_config_t pm{};
    pm.max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    pm.min_freq_mhz = 80;
    pm.light_sleep_enable = false;  // keep the touch and button wake paths running
    if (esp_pm_configure(&pm) != ESP_OK) ESP_LOGW(TAG, "CPU frequency scaling unavailable");
    setenv("TZ", "CST-8", 1);
    tzset();

    // Vibration motor: active high, idle low. Configure before any UI input.
    gpio_config_t io{};
    io.pin_bit_mask = 1ULL << static_cast<int>(kVibrationGpio);
    io.mode = GPIO_MODE_OUTPUT;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&io) == ESP_OK) gpio_set_level(kVibrationGpio, 0);
    esp_timer_create_args_t vib_args{};
    vib_args.callback = vib_timeout;
    vib_args.name = "vib";
    if (esp_timer_create(&vib_args, &s_vib_timer) != ESP_OK) s_vib_timer = nullptr;

    // BOOT side button on GPIO0, active low. Keep the internal pull-up on so
    // the line stays high when the button is not pressed.
    gpio_config_t boot_io{};
    boot_io.pin_bit_mask = 1ULL << static_cast<int>(kBootGpio);
    boot_io.mode = GPIO_MODE_INPUT;
    boot_io.pull_up_en = GPIO_PULLUP_ENABLE;
    boot_io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    boot_io.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&boot_io) != ESP_OK) ESP_LOGW(TAG, "BOOT gpio config failed");

    if (bsp_i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "I2C init failed");
        return;
    }
    i2c_device_config_t cfg{};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = kPmuAddr;
    cfg.scl_speed_hz = 400000;
    if (i2c_master_bus_add_device(bsp_i2c_get_handle(), &cfg, &s_pmu) == ESP_OK) {
        configure_pmu();
    } else {
        s_pmu = nullptr;
        ESP_LOGE(TAG, "AXP2101 add device failed");
    }
    cfg.device_address = kRtcAddr;
    if (i2c_master_bus_add_device(bsp_i2c_get_handle(), &cfg, &s_rtc) == ESP_OK) {
        read_rtc_into_system();
    } else {
        s_rtc = nullptr;
        ESP_LOGE(TAG, "PCF85063 add device failed");
    }
}

int battery_percent() {
    uint8_t status = 0, value = 0;
    if (!read_reg(s_pmu, 0x00, &status, 1) || !(status & 0x08)) return -1;
    if (!read_reg(s_pmu, 0xA4, &value, 1)) return -1;
    return value > 100 ? -1 : static_cast<int>(value);
}

bool charging() {
    uint8_t status = 0;
    return read_reg(s_pmu, 0x01, &status, 1) && (status >> 5) == 0x01;
}

bool clock_valid() { return s_clock_valid; }

bool set_datetime(int year, int month, int day, int hour, int minute, int second) {
    if (year < 2024 || year > 2099 || month < 1 || month > 12 || day < 1 ||
        day > days_in_month(year, month) || hour < 0 || hour > 23 || minute < 0 ||
        minute > 59 || second < 0 || second > 59) {
        return false;
    }
    tm t{};
    t.tm_year = year - 1900;
    t.tm_mon = month - 1;
    t.tm_mday = day;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_sec = second;
    t.tm_isdst = 0;
    time_t stamp = mktime(&t);
    if (t.tm_year != year - 1900 || t.tm_mon != month - 1 || t.tm_mday != day ||
        t.tm_hour != hour || t.tm_min != minute || t.tm_sec != second) {
        return false;
    }
    if (!s_rtc) return false;

    uint8_t ctrl = 0;
    if (!read_reg(s_rtc, 0x00, &ctrl, 1)) return false;
    // PCF85063: stop the oscillator while rewriting the calendar registers.
    uint8_t stop[2] = {0x00, static_cast<uint8_t>(ctrl | 0x20)};
    uint8_t start[2] = {0x00, static_cast<uint8_t>(ctrl & ~0x20)};
    uint8_t data[8] = {0x04, to_bcd(second), to_bcd(minute), to_bcd(hour),
                       to_bcd(day), static_cast<uint8_t>(t.tm_wday), to_bcd(month),
                       to_bcd(year - 2000)};
    bool ok = i2c_master_transmit(s_rtc, stop, sizeof(stop), 60) == ESP_OK &&
              i2c_master_transmit(s_rtc, data, sizeof(data), 60) == ESP_OK;
    ok = i2c_master_transmit(s_rtc, start, sizeof(start), 60) == ESP_OK && ok;
    if (!ok) return false;
    timeval tv{stamp, 0};
    settimeofday(&tv, nullptr);
    s_clock_valid = true;
    return true;
}

namespace {

void dispatch(void (*callback)()) {
    if (!callback) return;
    bsp_display_lock(0);
    callback();
    bsp_display_unlock();
}

void IRAM_ATTR boot_edge(void *task) {
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(static_cast<TaskHandle_t>(task), &woken);
    portYIELD_FROM_ISR(woken);
}

bool install_boot_interrupt() {
    // The display/touch driver may already have installed the shared service.
    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return false;
    return gpio_set_intr_type(kBootGpio, GPIO_INTR_ANYEDGE) == ESP_OK &&
           gpio_isr_handler_add(kBootGpio, boot_edge, xTaskGetCurrentTaskHandle()) == ESP_OK;
}

void poll_pwr_button() {
    uint8_t status = 0;
    if (read_reg(s_pmu, kPkeyStatusReg, &status, 1) && (status & kPkeyPress)) {
        (void)write_reg(s_pmu, kPkeyStatusReg, kPkeyPress);
        dispatch(s_btn_events.on_pwr_press);
    }
}

void button_task(void *) {
    const bool boot_irq = install_boot_interrupt();
    if (!boot_irq) ESP_LOGW(TAG, "BOOT interrupt unavailable, using polling");

    bool raw_pressed = false;
    bool boot_pressed = false;
    bool boot_long_fired = false;
    int64_t raw_since = 0;
    int64_t pressed_at = 0;
    int64_t next_pwr_poll = 0;

    while (true) {
        // Interrupts and display lock contention make iteration counts unreliable.
        const int64_t now = esp_timer_get_time() / 1000;
        const bool raw = gpio_get_level(kBootGpio) == 0;
        if (raw != raw_pressed) {
            raw_pressed = raw;
            raw_since = now;
        }
        if (raw_pressed != boot_pressed && now - raw_since >= kBootDebounceMs) {
            boot_pressed = raw_pressed;
            if (boot_pressed) {
                boot_long_fired = false;
                pressed_at = raw_since;
                dispatch(s_btn_events.on_boot_press);
            } else {
                dispatch(s_btn_events.on_boot_release);
            }
        }
        if (boot_pressed && raw_pressed && !boot_long_fired && now - pressed_at >= kBootLongPressMs) {
            boot_long_fired = true;
            dispatch(s_btn_events.on_boot_long_press);
        }

        // Idle BOOT waits for an edge. PKEY is latched and has no wired IRQ.
        TickType_t wait = portMAX_DELAY;
        if (s_pwr_wake.load()) {
            if (now >= next_pwr_poll) {
                next_pwr_poll = now + kPwrPollMs;
                poll_pwr_button();
            }
            wait = pdMS_TO_TICKS(next_pwr_poll - now);
        }
        if (!boot_irq || raw_pressed || boot_pressed) {
            wait = std::min<TickType_t>(wait, pdMS_TO_TICKS(kButtonPollMs));
        }
        ulTaskNotifyTake(pdTRUE, wait);
    }
}

}  // namespace

void set_button_events(const ButtonEvents &events) {
    s_btn_events = events;
    if (!s_btn_task) {
        // Runs after the display has started, so bsp_display_lock() is valid
        // by the time the task acquires it.
        if (xTaskCreate(button_task, "board_buttons", 4096, nullptr, 3, &s_btn_task) != pdPASS) {
            s_btn_task = nullptr;
            ESP_LOGE(TAG, "button task startup failed");
        }
    }
}

void set_pwr_wake(bool enabled) {
    if (!s_btn_task || !s_pmu || enabled == s_pwr_wake.load()) return;
    // Discard presses latched while the screen was on or using touch wake.
    if (enabled && !write_reg(s_pmu, kPkeyStatusReg, kPkeyPress)) {
        ESP_LOGW(TAG, "PKEY status clear failed");
    }
    s_pwr_wake.store(enabled);
    xTaskNotifyGive(s_btn_task);
}

void vibrate(int ms) {
    if (!s_vib_timer || ms <= 0) return;
    if (ms > 1000) ms = 1000;
    (void)esp_timer_stop(s_vib_timer);
    gpio_set_level(kVibrationGpio, 1);
    if (esp_timer_start_once(s_vib_timer, static_cast<uint64_t>(ms) * 1000) != ESP_OK) {
        gpio_set_level(kVibrationGpio, 0);
    }
}

}  // namespace board
}  // namespace app
