# Bundled UI font

The firmware embeds generated LVGL C subsets of **Noto Sans SC** (Simplified
Chinese) at 14 px, 16 px, 20 px and 24 px. Each subset contains the Latin range,
the punctuation and symbol set used by the UI, and the GB2312 characters needed
by the Chinese strings in `main/`; glyphs outside a subset fall back to
Montserrat for the LVGL private-use symbol (`LV_SYMBOL_*`) icons.

- Typeface: **Noto Sans SC** (Simplified Chinese), from the Noto CJK project,
  published by Adobe and Google under the SIL Open Font License 1.1.
- Reproducible source: `googlefonts/noto-cjk` (and the Google Fonts release);
  the local conversion input is the Noto Sans SC TTF, SHA-256
  `a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da`.
- Conversion: `lv_font_conv` LVGL format, 4 bpp, with the GB2312 level-1 /
  level-2 characters, UI punctuation and the UI symbol subsets, plus Montserrat
  fallback descriptors for `LV_SYMBOL_*`.
- Generated files: `main/fonts/font_sc_14.c`, `main/fonts/font_sc_16.c`,
  `main/fonts/font_sc_20.c`, `main/fonts/font_sc_24.c` (constants
  `app_font_sc_14` … `app_font_sc_24`).
- License: SIL Open Font License 1.1. The complete license is in
  `licenses/NotoSansCJKsc-OFL.txt`. The font is **not** relicensed under the
  application's MIT license.
