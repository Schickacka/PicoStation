add_executable(picostation_sdcard_bootloader
    diag.c
    flash.c
    main.c
    transport.c
    vector_into_flash.S
    vector_table.c
)

target_include_directories(picostation_sdcard_bootloader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../../pico-sdcard-bootloader-main/ext/no-OS-FatFS-SD-SPI-RPi-Pico/FatFs_SPI" picostation_sdcard_bootloader_fatfs)

target_link_libraries(picostation_sdcard_bootloader
    boot_uf2_headers
    FatFs_SPI
    hardware_flash
    hardware_sync
    hardware_timer
    hardware_watchdog
    pico_stdlib
)

pico_set_binary_type(picostation_sdcard_bootloader default)
pico_set_linker_script(picostation_sdcard_bootloader ${CMAKE_CURRENT_SOURCE_DIR}/memmap.ld)

target_compile_definitions(picostation_sdcard_bootloader PUBLIC
    PICO_FLASH_SIZE_BYTES=${PICO_FLASH_SIZE_BYTES}
    PICO_XOSC_STARTUP_DELAY_MULTIPLIER=64
    NO_PICO_LED
    BOOTLOADER_SIZE=${BOOTLOADER_SIZE}
    BOOTLOADER_USE_LED=1
    BOOTLOADER_LED_PIN=25
)

target_link_options(picostation_sdcard_bootloader PRIVATE
    "-Wl,--defsym=BOOTLOADER_SIZE=${BOOTLOADER_SIZE},--defsym=PICO_FLASH_SIZE_BYTES=${PICO_FLASH_SIZE_BYTES}")

pico_add_extra_outputs(picostation_sdcard_bootloader)
