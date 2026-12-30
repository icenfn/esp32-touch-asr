idf_component_register(
    SRCS
        "main.cpp"
        "ui.cpp"
        "ui_widgets.cpp"
        "ui_record.cpp"
        "ui_result.cpp"
        "ui_settings.cpp"
        "ui_memos.cpp"
        "ui_editor.cpp"
        "audio.cpp"
        "asr.cpp"
        "board.cpp"
        "settings.cpp"
        "memo.cpp"
        "ime.cpp"
        "ime_dict.cpp"
        "fonts/font_sc_14.c"
        "fonts/font_sc_16.c"
        "fonts/font_sc_20.c"
        "fonts/font_sc_24.c"
    INCLUDE_DIRS "."
    REQUIRES
        nvs_flash
        esp_pm
        esp_timer
        esp_driver_gpio
        esp_driver_i2c
        bsp_extra
        waveshare__esp32_s3_touch_amoled_2_06
    PRIV_REQUIRES
        lingasr
)

target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)
