cmake_minimum_required(VERSION 3.12)

# PicoStation SD Card Bootloader (RP2040, Pico 1)
set(PICO_BOARD pico)
set(PICO_FLASH_SIZE_BYTES 2097152)

# Reserve last 64 KB for stage 3 bootloader.
math(EXPR BOOTLOADER_SIZE "64 * 1024" OUTPUT_FORMAT HEXADECIMAL)

# Must include pico_sdk_import before project()
include("${PICO_SDK_PATH}/external/pico_sdk_import.cmake")
if (PICO_SDK_VERSION_STRING VERSION_LESS "2.0.0")
    message(FATAL_ERROR "Raspberry Pi Pico SDK 2.0.0+ required")
endif()

project("picostation_sdcard_bootloader" C CXX ASM)

add_subdirectory(src)
