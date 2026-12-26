# Third-party software

This firmware consists of two parts: the original application (`main/`, `components/bsp_extra/`, `components/lingasr/`, `assets/asr/` licenses, and the project tooling) and the vendored board support package (`components/waveshare__esp32_s3_touch_amoled_2_06/`) plus the LingASR Preview SDK component.

## Vendored board support package

`components/waveshare__esp32_s3_touch_amoled_2_06/`:

- Source: https://github.com/waveshareteam/Waveshare-ESP32-components.git
- Upstream commit: `9daffb7168b3c093a330da700988a22092294eef`
- License: Apache-2.0 (file-level `LICENSE` retained in the directory).
- Authors include Waveshare and Espressif Systems; consult file-level notices.
- The application uses the BSP display / I2C / touch entry points and the
  retained trimmed `components/bsp_extra/` audio-session helpers; it does not
  call the upstream MP3 player or SD-audio wrapper directly.

## Trimmed `components/bsp_extra/`

Only the audio session and ES8311/ES7210 codec helpers were kept from the
upstream board audio components; the `audio_player` and `file_iterator`
wrappers were removed. Same Apache-2.0 upstream, notices retained in the
directory.

## Component Manager / build dependencies

Downloaded **in GitHub Actions**, not copied into this repository:

- LVGL 9.5.0: MIT; its bundled CJK font data and display port carry their
  upstream font/port notices. See [`THIRD_PARTY_FONTS.md`](THIRD_PARTY_FONTS.md).
- `espressif/esp_codec_dev ~1.5` (transitive of the BSP and trimmed
  `bsp_extra/`): see its component license.
- `espressif/esp_lvgl_port`, ESP-IDF drivers, LCD / touch drivers: consult
  each component's manifest/license.
- `espressif/esp_audio_codec` / codec samples are not used; the application
  codecs directly through the trimmed `bsp_extra/` helpers and
  `esp_codec_dev`.
- ESP-IDF v5.5.6: Apache-2.0 and bundled third-party licenses.

## LingASR Preview SDK (`components/lingasr/` + `assets/asr/`)

- Component: `components/lingasr/` (public headers and build integration are
  MIT; the precompiled `liblingasr.a` and the SDK headers' component integration
  are MIT; the ASR engine itself is not).
- Deployed resources: `assets/asr/model.bin`, `frontend.bin`, `tokens.bin`,
  `decoder.bin` — these are the **LingASR Preview core resources**.
- Core resources are governed by the
  [LingASR Preview License 1.0](assets/asr/LICENSE.md), with its full text
  retained in `assets/asr/LICENSE.md` and `components/lingasr/licenses/`.
  The license allows free personal, educational, and internal-company
  non-commercial use; commercial deployment requires written authorization, and
  redistribution of the core resources requires the full license, version
  number, third-party notice and the statement that the core resources are not
  open source and are not sold.
- The core resources include ESP-NN and ESP-DSP by Espressif Systems
  (Apache-2.0) and WebRTC VAD with its signal-processing dependencies
  (see `components/lingasr/licenses/`).
- Chinese decoder dictionary data (word frequency / segmentation / pronunciation,
  derived from jieba and pypinyin) is MIT; original notice retained in
  `assets/asr/NOTICE` and
  `assets/asr/licenses/chinese-dictionary-MIT.txt`.
- The factory image includes a ZIP of license texts and notices in the
  `notices` partition. The workflow artifact also contains the ZIP and checksums.

## Input method

`main/ime_dict.cpp` uses pypinyin 0.55.0 pronunciation data (MIT, copyright
2016 mozillazg and 闲耘). See `assets/asr/licenses/chinese-dictionary-MIT.txt`.
Regenerate with `python3 tools/gen_ime_dict.py` after installing that version.

## Bundled UI font

See [`THIRD_PARTY_FONTS.md`](THIRD_PARTY_FONTS.md) and
`licenses/NotoSansCJKsc-OFL.txt`.

## References, not integrated dependencies

LingASR: https://github.com/LingCoreX-AI/LingASR . The SDK, its component and
the deployed ASR resources are included and governed by the texts above.
If replacing the SDK later, obtain it from its versioned GitHub Releases and
review its license/API/IDF compatibility before integration.

The original application files (`main/`, `tools/` and the workflow)
are MIT licensed. Dependency licenses are not replaced by the application
license.
