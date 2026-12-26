/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Trimmed for esp32-touch-asr: audio session + ES8311/ES7210 codec helpers.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_codec_dev_defaults.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "freertos/FreeRTOS.h"

#include "bsp/esp-bsp.h"
#include "bsp_board_extra.h"

static const char *TAG = "bsp_extra_board";

static esp_codec_dev_handle_t play_dev_handle;
static esp_codec_dev_handle_t record_dev_handle;

static bool _is_audio_init = false;
static int _volume_intensity = CODEC_DEFAULT_VOLUME;
static portMUX_TYPE _audio_session_mux = portMUX_INITIALIZER_UNLOCKED;
static bsp_extra_audio_owner_t _audio_session_owner = BSP_EXTRA_AUDIO_OWNER_NONE;

static void update_result(esp_err_t *result, esp_err_t candidate)
{
    if (*result == ESP_OK && candidate != ESP_OK) {
        *result = candidate;
    }
}

static bool is_valid_audio_owner(bsp_extra_audio_owner_t owner)
{
    return owner > BSP_EXTRA_AUDIO_OWNER_NONE && owner < BSP_EXTRA_AUDIO_OWNER_MAX;
}

const char *bsp_extra_audio_owner_name(bsp_extra_audio_owner_t owner)
{
    switch (owner) {
    case BSP_EXTRA_AUDIO_OWNER_NONE:
        return "None";
    case BSP_EXTRA_AUDIO_OWNER_RECORDER:
        return "Recorder";
    case BSP_EXTRA_AUDIO_OWNER_PLAYBACK:
        return "Playback";
    case BSP_EXTRA_AUDIO_OWNER_MAX:
    default:
        return "Invalid";
    }
}

bsp_extra_audio_owner_t bsp_extra_audio_session_get_owner(void)
{
    bsp_extra_audio_owner_t owner;
    portENTER_CRITICAL(&_audio_session_mux);
    owner = _audio_session_owner;
    portEXIT_CRITICAL(&_audio_session_mux);
    return owner;
}

esp_err_t bsp_extra_audio_session_acquire(bsp_extra_audio_owner_t owner)
{
    if (!is_valid_audio_owner(owner)) {
        ESP_LOGE(TAG, "Invalid audio owner: %d", (int)owner);
        return ESP_ERR_INVALID_ARG;
    }

    bsp_extra_audio_owner_t current_owner;
    portENTER_CRITICAL(&_audio_session_mux);
    current_owner = _audio_session_owner;
    if (current_owner == BSP_EXTRA_AUDIO_OWNER_NONE) {
        _audio_session_owner = owner;
    }
    portEXIT_CRITICAL(&_audio_session_mux);

    if (current_owner != BSP_EXTRA_AUDIO_OWNER_NONE) {
        ESP_LOGW(TAG, "Audio session busy: requested=%s, current=%s",
                 bsp_extra_audio_owner_name(owner),
                 bsp_extra_audio_owner_name(current_owner));
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "Audio session acquired by %s", bsp_extra_audio_owner_name(owner));
    return ESP_OK;
}

esp_err_t bsp_extra_audio_session_release(bsp_extra_audio_owner_t owner)
{
    if (!is_valid_audio_owner(owner)) {
        ESP_LOGE(TAG, "Invalid audio owner: %d", (int)owner);
        return ESP_ERR_INVALID_ARG;
    }

    bsp_extra_audio_owner_t current_owner;
    portENTER_CRITICAL(&_audio_session_mux);
    current_owner = _audio_session_owner;
    if (current_owner == owner) {
        _audio_session_owner = BSP_EXTRA_AUDIO_OWNER_NONE;
    }
    portEXIT_CRITICAL(&_audio_session_mux);

    if (current_owner != owner) {
        ESP_LOGE(TAG, "Audio session release rejected: requested=%s, current=%s",
                 bsp_extra_audio_owner_name(owner),
                 bsp_extra_audio_owner_name(current_owner));
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "Audio session released by %s", bsp_extra_audio_owner_name(owner));
    return ESP_OK;
}

esp_err_t bsp_extra_i2s_read(void *audio_buffer, size_t len, size_t *bytes_read, uint32_t timeout_ms)
{
    (void)timeout_ms;
    if (bytes_read) {
        *bytes_read = 0;
    }
    ESP_RETURN_ON_FALSE(record_dev_handle && audio_buffer, ESP_ERR_INVALID_STATE, TAG, "Recorder is not initialized");
    esp_err_t ret = esp_codec_dev_read(record_dev_handle, audio_buffer, len);
    if (ret == ESP_OK && bytes_read) {
        *bytes_read = len;
    }
    return ret;
}

esp_err_t bsp_extra_i2s_write(void *audio_buffer, size_t len, size_t *bytes_written, uint32_t timeout_ms)
{
    (void)timeout_ms;
    if (bytes_written) {
        *bytes_written = 0;
    }
    ESP_RETURN_ON_FALSE(play_dev_handle && audio_buffer, ESP_ERR_INVALID_STATE, TAG, "Player is not initialized");
    esp_err_t ret = esp_codec_dev_write(play_dev_handle, audio_buffer, len);
    if (ret == ESP_OK && bytes_written) {
        *bytes_written = len;
    }
    return ret;
}

esp_err_t bsp_extra_codec_set_fs(uint32_t rate, uint32_t bits_cfg, i2s_slot_mode_t ch)
{
    ESP_RETURN_ON_FALSE(play_dev_handle && record_dev_handle, ESP_ERR_INVALID_STATE,
                        TAG, "Codec is not initialized");
    ESP_RETURN_ON_ERROR(bsp_extra_codec_dev_stop(), TAG, "Close codec devices failed");

    esp_codec_dev_sample_info_t output_fs = {
        .sample_rate = rate,
        .channel = ch,
        .bits_per_sample = bits_cfg,
    };

    esp_err_t ret = esp_codec_dev_open(play_dev_handle, &output_fs);
    if (ret == ESP_OK) {
        ret = esp_codec_dev_set_out_mute(play_dev_handle, false);
    }
    if (ret == ESP_OK) {
        ret = esp_codec_dev_set_out_vol(play_dev_handle, _volume_intensity);
    }
    if (ret != ESP_OK) {
        (void)bsp_extra_codec_dev_stop();
        return ret;
    }

    ESP_LOGI(TAG, "Playback ready: ES8311 %lu Hz/%lu-bit/%dch, PA GPIO%d=%d",
             (unsigned long)rate, (unsigned long)bits_cfg, (int)ch,
             (int)BSP_POWER_AMP_IO, bsp_extra_codec_pa_is_enabled());
    return ESP_OK;
}

esp_err_t bsp_extra_codec_set_voice_fs(uint32_t rate, uint32_t bits_cfg,
                                       uint8_t record_channels,
                                       uint16_t record_tdm_slot_mask,
                                       uint16_t record_mic_gain_mask)
{
    ESP_RETURN_ON_FALSE(play_dev_handle && record_dev_handle, ESP_ERR_INVALID_STATE,
                        TAG, "Codec is not initialized");
    ESP_RETURN_ON_FALSE(record_channels > 0 && record_channels <= 16 &&
                        record_tdm_slot_mask != 0 &&
                        (record_tdm_slot_mask >> record_channels) == 0 &&
                        record_mic_gain_mask != 0 &&
                        (record_mic_gain_mask >> 4) == 0,
                        ESP_ERR_INVALID_ARG, TAG, "Invalid record channel selection");
    ESP_RETURN_ON_ERROR(bsp_extra_codec_dev_stop(), TAG, "Close codec devices failed");

    esp_codec_dev_sample_info_t output_fs = {
        .sample_rate = rate,
        .channel = I2S_SLOT_MODE_STEREO,
        .bits_per_sample = bits_cfg,
    };
    esp_codec_dev_sample_info_t input_fs = {
        .sample_rate = rate,
        .channel = record_channels,
        .channel_mask = record_tdm_slot_mask,
        .bits_per_sample = bits_cfg,
    };

    esp_err_t ret = esp_codec_dev_open(play_dev_handle, &output_fs);
    if (ret == ESP_OK) {
        ret = esp_codec_dev_set_out_mute(play_dev_handle, false);
    }
    if (ret == ESP_OK) {
        ret = esp_codec_dev_set_out_vol(play_dev_handle, _volume_intensity);
    }
    if (ret != ESP_OK) {
        (void)bsp_extra_codec_dev_stop();
        return ret;
    }

    ret = esp_codec_dev_open(record_dev_handle, &input_fs);
    if (ret == ESP_OK) {
        ret = esp_codec_dev_set_in_channel_gain(
                  record_dev_handle, record_mic_gain_mask,
                  CODEC_DEFAULT_ADC_VOLUME
              );
    }
    if (ret != ESP_OK) {
        (void)bsp_extra_codec_dev_stop();
        return ret;
    }

    ESP_LOGI(TAG,
             "Voice ready: ES8311+ES7210 %lu Hz/%lu-bit, slots=0x%x, mics=0x%x, PA GPIO%d=%d",
             (unsigned long)rate, (unsigned long)bits_cfg,
             (unsigned int)record_tdm_slot_mask, (unsigned int)record_mic_gain_mask,
             (int)BSP_POWER_AMP_IO, bsp_extra_codec_pa_is_enabled());
    return ESP_OK;
}

bool bsp_extra_codec_pa_is_enabled(void)
{
    /* audio_codec_gpio configures the PA pin as output-only. Enable the input
     * buffer so gpio_get_level() reads the physical pad while keeping output. */
    esp_err_t ret = gpio_input_enable(BSP_POWER_AMP_IO);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Enable PA GPIO input sensing failed: %s", esp_err_to_name(ret));
        return false;
    }
    return gpio_get_level(BSP_POWER_AMP_IO) != 0;
}

esp_err_t bsp_extra_codec_volume_set(int volume, int *volume_set)
{
    ESP_RETURN_ON_FALSE(play_dev_handle, ESP_ERR_INVALID_STATE, TAG, "Player is not initialized");
    ESP_RETURN_ON_ERROR(esp_codec_dev_set_out_vol(play_dev_handle, volume), TAG, "Set Codec volume failed");
    _volume_intensity = volume;

    if (volume_set) {
        *volume_set = volume;
    }

    ESP_LOGI(TAG, "Setting volume: %d", volume);
    return ESP_OK;
}

int bsp_extra_codec_volume_get(void)
{
    return _volume_intensity;
}

esp_err_t bsp_extra_codec_mute_set(bool enable)
{
    ESP_RETURN_ON_FALSE(play_dev_handle, ESP_ERR_INVALID_STATE, TAG, "Player is not initialized");
    return esp_codec_dev_set_out_mute(play_dev_handle, enable);
}

esp_err_t bsp_extra_codec_dev_stop(void)
{
    esp_err_t ret = ESP_OK;

    /* Close capture before playback. Both codec devices share one duplex I2S
     * data interface; this ordering avoids leaving TX pending behind RX. */
    if (record_dev_handle) {
        update_result(&ret, esp_codec_dev_close(record_dev_handle));
    }
    if (play_dev_handle) {
        update_result(&ret, esp_codec_dev_close(play_dev_handle));
    }

    if (play_dev_handle) {
        ESP_LOGI(TAG, "Audio stopped: PA GPIO%d=%d", (int)BSP_POWER_AMP_IO,
                 bsp_extra_codec_pa_is_enabled());
    }
    return ret;
}

esp_err_t bsp_extra_codec_dev_resume(void)
{
    return bsp_extra_codec_set_fs(CODEC_DEFAULT_SAMPLE_RATE, CODEC_DEFAULT_BIT_WIDTH, CODEC_DEFAULT_CHANNEL);
}

esp_err_t bsp_extra_codec_init(void)
{
    if (_is_audio_init) {
        return ESP_OK;
    }

    esp_err_t ret = bsp_audio_init_voice_24k();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Initialize mixed STD/TDM audio bus failed: %s", esp_err_to_name(ret));
        return ret;
    }

    play_dev_handle = bsp_audio_codec_speaker_init();
    if (!play_dev_handle) {
        ret = ESP_FAIL;
        goto cleanup;
    }

    record_dev_handle = bsp_audio_codec_microphone_init();
    if (!record_dev_handle) {
        ret = ESP_FAIL;
        goto cleanup;
    }

    ret = bsp_extra_codec_set_fs(
        CODEC_DEFAULT_SAMPLE_RATE,
        CODEC_DEFAULT_BIT_WIDTH,
        CODEC_DEFAULT_CHANNEL
    );
    if (ret != ESP_OK) {
        goto cleanup;
    }

    _is_audio_init = true;
    return ESP_OK;

cleanup:
    (void)bsp_audio_deinit();
    play_dev_handle = NULL;
    record_dev_handle = NULL;
    return ret;
}
