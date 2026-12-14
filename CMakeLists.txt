# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
# Allow an external SDK (for example ./tools/pico-sdk) without breaking the
# normal submodule-based build.
if(NOT DEFINED PICO_SDK_PATH)
    set(PICO_SDK_PATH "${CMAKE_CURRENT_LIST_DIR}/third_party/pico-sdk/")
endif()

if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.1.1)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.1.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico2 CACHE STRING "Board type")

# Example override variant
# set(PICOSTATION_VARIANT "picostation_plus_pico2")

if(NOT DEFINED PICOSTATION_VARIANT)
    if(PICO_BOARD STREQUAL "pico2")
        set(PICOSTATION_VARIANT "picostation_pico2")
    else()
        set(PICOSTATION_VARIANT "picostation_pico1")
    endif()
    message(STATUS "NOTE: PicoStation variant not defined. Using ${PICOSTATION_VARIANT}")
endif()

include(boards/picostation_variant.cmake)

cmake_minimum_required(VERSION 3.24.1)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(pico_sdk_import.cmake)

project(${PROJECT_NAME})

pico_sdk_init()

# Use SPI Flash CLKDIV=4 (67.8 MHz @ 271.2 MHz sysclk) instead of default 2 (135.6 MHz)
# so standalone USB flashing boots reliably on all RP2040/clone flash chips (PU-18/PU-8).
if(TARGET bs2_default)
    target_compile_definitions(bs2_default PRIVATE PICO_FLASH_SPI_CLKDIV=4)
endif()

set(CMAKE_BUILD_TYPE Release)

function(addBinaryFileWithSize target name sizeName path)
    set(asmFile "${PROJECT_BINARY_DIR}/includes/${target}_${name}.s")
    cmake_path(ABSOLUTE_PATH path OUTPUT_VARIABLE fullPath)

    file(
        CONFIGURE
        OUTPUT "${asmFile}"
        CONTENT [[
            .section .rodata.${name}, "a"
            .balign 8

            .global ${name}
            .type ${name}, %object
            .size ${name}, (${name}_end - ${name})

            ${name}:
                .incbin "${fullPath}"
            ${name}_end:

            .section .rodata.${sizeName}, "a"
            .balign 4

            .global ${sizeName}
            .type ${sizeName}, %object
            .size ${sizeName}, 4

            ${sizeName}:
                .int (${name}_end - ${name})
        ]]
        ESCAPE_QUOTES
        NEWLINE_STYLE LF
    )

    target_sources(${target} PRIVATE "${asmFile}")
    set_source_files_properties(
        "${asmFile}" PROPERTIES OBJECT_DEPENDS "${fullPath}"
    )
endfunction()

add_executable(${PROJECT_NAME})

target_compile_definitions(
    ${PROJECT_NAME} PUBLIC
    PICO_DEFAULT_UART=0
    PICO_DEFAULT_UART_TX_PIN=0
    PICO_DEFAULT_UART_RX_PIN=1
    PICO_XOSC_STARTUP_DELAY_MULTIPLIER=64
    PICO_MALLOC_PANIC=0
    MAXINDEX=2
)

# The official PM release keeps the 0xbeef SubQ CRC placeholder. Enabling
# this is experimental and should only be used for hardware validation.
option(PICOSTATION_SUBQ_CRC "Enable experimental SubQ CRC-16 generation" OFF)
if(PICOSTATION_SUBQ_CRC)
    target_compile_definitions(${PROJECT_NAME} PRIVATE PICOSTATION_SUBQ_CRC=1)
endif()

# SCEX region: 0 = SCEA (NTSC-U), 1 = SCEE (PAL), 2 = SCEI (NTSC-J),
# 3 = universal (all three once, the current default).
set(PICOSTATION_SCEX_REGION 3 CACHE STRING "SCEX region: 0=SCEA, 1=SCEE, 2=SCEI, 3=universal")
target_compile_definitions(${PROJECT_NAME} PRIVATE PICOSTATION_SCEX_REGION=${PICOSTATION_SCEX_REGION})

# Target PS1 motherboard profile (primary deployment target: PU-18, later PU-8).
set(PICOSTATION_MAINBOARD "PU18" CACHE STRING "Target PS1 motherboard: PU18 or PU8")
if(PICOSTATION_MAINBOARD STREQUAL "PU18")
    target_compile_definitions(${PROJECT_NAME} PRIVATE PICOSTATION_MAINBOARD_PU18=1)
elseif(PICOSTATION_MAINBOARD STREQUAL "PU8")
    target_compile_definitions(${PROJECT_NAME} PRIVATE PICOSTATION_MAINBOARD_PU8=1)
else()
    message(FATAL_ERROR "Unsupported PICOSTATION_MAINBOARD='${PICOSTATION_MAINBOARD}'. Expected PU18 or PU8.")
endif()

option(PICOSTATION_OVERCLOCK "Enable Mechacon overclock profile (_OC)" OFF)
if(PICOSTATION_OVERCLOCK)
    target_compile_definitions(${PROJECT_NAME} PRIVATE PICOSTATION_OVERCLOCK=1)
    # The _OC profile drives the HC05 clock on MECHACON_CLK; variants that do not
    # expose it (plus boards, GPIO=31=NOT_USED) would silently run SCEX/sled at
    # OC rates on a stock HC05 clock. Refuse that combination at configure time.
    if(DEFINED GPIO_MECHACON_CLK AND GPIO_MECHACON_CLK STREQUAL "31")
        message(FATAL_ERROR "PICOSTATION_OVERCLOCK=ON requires a variant with GPIO_MECHACON_CLK (got 31/NOT_USED for ${PICOSTATION_VARIANT}). Use picostation_pico1/pico2 or map the clock pin.")
    endif()
endif()

# PU-18 injeta o SCEX via gate logico IC706: open-drain/Hi-Z e o modo seguro
# (push-pull causava bit corrompido esporadico e travamento intermitente no
# logo da PU-18). PU-8 (op-amp IC702) segue push-pull provado em 100% dos boots.
if(PICOSTATION_MAINBOARD STREQUAL "PU18")
    set(PICOSTATION_SCEX_OPEN_DRAIN_DEFAULT ON)
else()
    set(PICOSTATION_SCEX_OPEN_DRAIN_DEFAULT OFF)
endif()
option(PICOSTATION_SCEX_OPEN_DRAIN "Use open-drain/Hi-Z for SCEX high level (safer with IC706 on PU-18)" ${PICOSTATION_SCEX_OPEN_DRAIN_DEFAULT})
if(PICOSTATION_MAINBOARD STREQUAL "PU18")
    # Cache antigo podia manter OFF silencioso: na PU-18 open-drain e obrigatorio.
    set(PICOSTATION_SCEX_OPEN_DRAIN ON CACHE BOOL "Use open-drain/Hi-Z for SCEX high level (safer with IC706 on PU-18)" FORCE)
elseif(PICOSTATION_MAINBOARD STREQUAL "PU8")
    # PU-8 provada em push-pull (100% boots): forca OFF contra cache antigo.
    set(PICOSTATION_SCEX_OPEN_DRAIN OFF CACHE BOOL "Use open-drain/Hi-Z for SCEX high level (safer with IC706 on PU-18)" FORCE)
endif()
if(PICOSTATION_SCEX_OPEN_DRAIN)
    target_compile_definitions(${PROJECT_NAME} PRIVATE PICOSTATION_SCEX_OPEN_DRAIN=1)
endif()

set(PICOSTATION_MENU_BIN "picomenu/picostation-menu.bin" CACHE STRING "Path to embedded PS1 menu image")
addBinaryFileWithSize(${PROJECT_NAME} loaderImage loaderImageSize ${PICOSTATION_MENU_BIN})

target_sources(
    ${PROJECT_NAME} PRIVATE
    src/cmd.cpp
    src/disc_image.cpp
    src/drive_mechanics.cpp
    src/edc.c
    src/i2s.cpp
    src/main.cpp
    src/modchip.cpp
    src/pico_audio.cpp
    src/picostation.cpp
    src/subq.cpp
    src/pm_cfg_crc.c
    src/directory_listing.cpp
    src/status_led.cpp
    src/si5351.c
    third_party/cueparser/cueparser.c
    third_party/cueparser/fileabstract.c
    third_party/cueparser/scheduler.c
    third_party/posix_file.c
    third_party/libhelix-mp3/bitstream.c
    third_party/libhelix-mp3/buffers.c
    third_party/libhelix-mp3/dct32.c
    third_party/libhelix-mp3/dequant.c
    third_party/libhelix-mp3/dqchan.c
    third_party/libhelix-mp3/huffman.c
    third_party/libhelix-mp3/hufftabs.c
    third_party/libhelix-mp3/imdct.c
    third_party/libhelix-mp3/mp3dec.c
    third_party/libhelix-mp3/mp3tabs.c
    third_party/libhelix-mp3/polyphase.c
    third_party/libhelix-mp3/scalfact.c
    third_party/libhelix-mp3/stproc.c
    third_party/libhelix-mp3/subband.c
    third_party/libhelix-mp3/trigtabs.c
)

# Optimize libhelix-mp3 for real-time 320 kbps CBR / VBR V0 decoding on RP2040.
# Compile imdct.c at -O2 (instead of -O3) so it fits compactly in zero-wait-state
# RP2040 SRAM without bloating to 16 KB and thrashing the XIP flash cache!
set_source_files_properties(
    third_party/libhelix-mp3/bitstream.c
    third_party/libhelix-mp3/dct32.c
    third_party/libhelix-mp3/dequant.c
    third_party/libhelix-mp3/dqchan.c
    third_party/libhelix-mp3/huffman.c
    third_party/libhelix-mp3/mp3dec.c
    third_party/libhelix-mp3/polyphase.c
    third_party/libhelix-mp3/scalfact.c
    third_party/libhelix-mp3/stproc.c
    third_party/libhelix-mp3/subband.c
    PROPERTIES COMPILE_OPTIONS "-O3"
)
set_source_files_properties(
    third_party/libhelix-mp3/imdct.c
    PROPERTIES COMPILE_OPTIONS "-O2"
)

target_include_directories(
    ${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/include
    ${CMAKE_CURRENT_LIST_DIR}/third_party
)

add_subdirectory(third_party/SD-fatfs build)

# Prefer the git submodule, but allow a local ./tools checkout for development
# environments where the submodule was not initialized.
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/third_party/RP2040_Pseudo_Atomic/CMakeLists.txt")
    add_subdirectory(third_party/RP2040_Pseudo_Atomic)
elseif(EXISTS "${CMAKE_CURRENT_LIST_DIR}/tools/RP2040_Pseudo_Atomic/CMakeLists.txt")
    add_subdirectory(tools/RP2040_Pseudo_Atomic)
else()
    message(FATAL_ERROR "RP2040_Pseudo_Atomic not found (third_party or tools)")
endif()

pico_enable_stdio_usb(${PROJECT_NAME} 0)
pico_enable_stdio_uart(${PROJECT_NAME} 0)

pico_generate_pio_header(${PROJECT_NAME} ${CMAKE_CURRENT_LIST_DIR}/pio/main.pio)

target_link_libraries(
    ${PROJECT_NAME} PRIVATE
    hardware_adc
    hardware_dma
    hardware_pio
    hardware_pwm
    hardware_vreg
    hardware_i2c
    SD-fatfs
    pico_bootrom
    pico_multicore
    pico_stdlib
)

target_include_directories(SD-fatfs BEFORE INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/source
)

pico_add_extra_outputs(${PROJECT_NAME})
