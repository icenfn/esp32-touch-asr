# Waveshare ESP32-S3-Touch-AMOLED-2.06 offline voice-note firmware.
#
# components/lingasr ships a project_include.cmake defining lingasr_flash_assets();
# ESP-IDF auto-includes it after project(), so the call below registers the four
# ASR asset partitions (model / frontend / tokens / decoder) for flashing.
cmake_minimum_required(VERSION 3.16)

set(PROJECT_VER "0.3.1")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32-touch-asr VERSION 0.3.1)

lingasr_flash_assets("${CMAKE_CURRENT_LIST_DIR}/assets/asr")
