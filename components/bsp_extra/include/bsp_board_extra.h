/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Trimmed for esp32-touch-asr: audio session + ES8311/ES7210 codec helpers
 * only. The upstream audio-player and file-iterator wrappers are removed.
 */

#pragma once

#include <sys/cdefs.h>
#include <stdbool.h>
#include "esp_codec_dev.h"
#include "esp_err.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "bsp/esp-bsp.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CODEC_DEFAULT_SAMPLE_RATE           (16000)
#define CODEC_VOICE_SAMPLE_RATE             (24000)
#define CODEC_DEFAULT_BIT_WIDTH             (16)
#define CODEC_DEFAULT_ADC_VOLUME            (24.0)
#define CODEC_DEFAULT_CHANNEL               (2)
#define CODEC_VOICE_INPUT_CHANNELS          (4)
#define CODEC_DEFAULT_VOLUME                (70)

/* ES7210 serializes MIC1, MIC3(reference), MIC2, MIC4 in that order. TDM slot
 * masks and physical microphone masks are deliberately separate namespaces. */
#define BSP_EXTRA_ES7210_TDM_SLOT_MIC1_MASK            (1U << 0)
#define BSP_EXTRA_ES7210_TDM_SLOT_MIC3_ECHO_MASK       (1U << 1)
#define BSP_EXTRA_ES7210_TDM_SLOT_MIC2_MASK            (1U << 2)
#define BSP_EXTRA_ES7210_TDM_SLOT_MIC4_MASK            (1U << 3)
#define BSP_EXTRA_ES7210_TDM_ALL_SLOTS_MASK            \
    (BSP_EXTRA_ES7210_TDM_SLOT_MIC1_MASK |             \
     BSP_EXTRA_ES7210_TDM_SLOT_MIC3_ECHO_MASK |        \
     BSP_EXTRA_ES7210_TDM_SLOT_MIC2_MASK |             \
     BSP_EXTRA_ES7210_TDM_SLOT_MIC4_MASK)
#define BSP_EXTRA_ES7210_PHYSICAL_MIC1_MASK            (1U << 0)
#define BSP_EXTRA_ES7210_PHYSICAL_MIC2_MASK            (1U << 1)
#define BSP_EXTRA_ES7210_PHYSICAL_MIC3_MASK            (1U << 2)
#define BSP_EXTRA_ES7210_PHYSICAL_FRONT_MIC_MASK       \
    (BSP_EXTRA_ES7210_PHYSICAL_MIC1_MASK | BSP_EXTRA_ES7210_PHYSICAL_MIC2_MASK)

/**
 * @brief Exclusive users of the board's shared ES8311/ES7210 audio bus.
 *
 * The owner token protects the complete codec session, not an individual
 * playback or capture call. Acquire is deliberately non-recursive: every
 * successful acquire must have exactly one matching release.
 */
typedef enum {
    BSP_EXTRA_AUDIO_OWNER_NONE = 0,
    BSP_EXTRA_AUDIO_OWNER_RECORDER,
    BSP_EXTRA_AUDIO_OWNER_PLAYBACK,
    BSP_EXTRA_AUDIO_OWNER_MAX,
} bsp_extra_audio_owner_t;

esp_err_t bsp_extra_audio_session_acquire(bsp_extra_audio_owner_t owner);
esp_err_t bsp_extra_audio_session_release(bsp_extra_audio_owner_t owner);
bsp_extra_audio_owner_t bsp_extra_audio_session_get_owner(void);
const char *bsp_extra_audio_owner_name(bsp_extra_audio_owner_t owner);

esp_err_t bsp_extra_codec_mute_set(bool enable);
esp_err_t bsp_extra_codec_volume_set(int volume, int *volume_set);
int bsp_extra_codec_volume_get(void);
esp_err_t bsp_extra_codec_dev_stop(void);
esp_err_t bsp_extra_codec_dev_resume(void);
esp_err_t bsp_extra_codec_set_fs(uint32_t rate, uint32_t bits_cfg, i2s_slot_mode_t ch);

/**
 * @brief Configure ES8311 STD playback and ES7210 four-slot TDM capture.
 *
 * record_channels is the physical TDM slot count. record_tdm_slot_mask selects
 * serialized slots returned by reads, while record_mic_gain_mask selects
 * physical ES7210 inputs for gain control. The two masks are not interchangeable.
 */
esp_err_t bsp_extra_codec_set_voice_fs(uint32_t rate, uint32_t bits_cfg,
                                       uint8_t record_channels,
                                       uint16_t record_tdm_slot_mask,
                                       uint16_t record_mic_gain_mask);

bool bsp_extra_codec_pa_is_enabled(void);

esp_err_t bsp_extra_i2s_read(void *audio_buffer, size_t len, size_t *bytes_read, uint32_t timeout_ms);
esp_err_t bsp_extra_i2s_write(void *audio_buffer, size_t len, size_t *bytes_written, uint32_t timeout_ms);
esp_err_t bsp_extra_codec_init(void);

#ifdef __cplusplus
}
#endif
