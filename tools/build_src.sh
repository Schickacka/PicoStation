#!/usr/bin/env bash
# Build the source tree for Pico 1 (RP2040) using the local tools/ checkout.
# Defaults to PICOSTATION_MAINBOARD=PU18 (primary deployment target); override
# via environment (e.g. PICOSTATION_MAINBOARD=PU8 ./tools/build_src.sh) or pass
# extra CMake -D arguments on the command line.
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD="$ROOT/tools/build-src"
MAINBOARD="${PICOSTATION_MAINBOARD:-PU18}"

if [ -f "$BUILD/CMakeCache.txt" ]; then
    CACHED_HOME=$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' "$BUILD/CMakeCache.txt")
    if [ "$CACHED_HOME" != "$ROOT" ]; then
        rm -rf "$BUILD/CMakeCache.txt" "$BUILD/CMakeFiles"
    fi
fi

cmake -S "$ROOT" -B "$BUILD" -G Ninja \
    -DPICO_SDK_PATH="$ROOT/tools/pico-sdk" \
    -DPICO_BOARD=pico \
    -DPICOSTATION_VARIANT=picostation_pico1 \
    -DPICOSTATION_MAINBOARD="$MAINBOARD" \
    -DCMAKE_BUILD_TYPE=Release \
    "$@"

ninja -C "$BUILD"

APP_UF2="$BUILD/picostation_pico1.uf2"

# --- PicoStation SD Card Bootloader merge (disabled by default: app-only UF2s work
# directly via USB BOOTSEL and via SD:/UPDATE/ on standalone bootloaderpicostation.uf2).
# Enable with PICOSTATION_SD_BOOTLOADER=ON if a merged image is explicitly needed.
if [ "${PICOSTATION_SD_BOOTLOADER:-OFF}" = "ON" ]; then
    "$ROOT/tools/build_sdcard_bootloader.sh"
    BL_DIST="$ROOT/tools/picostation-sdcard-bootloader/dist"
    python3 "$ROOT/tools/uf2_merge_bootloader.py" \
        "$APP_UF2" "$BL_DIST/boot2.bin" "$BL_DIST/boot3.bin" "$APP_UF2.merged.uf2"
    mv "$APP_UF2.merged.uf2" "$APP_UF2"
    python3 "$ROOT/tools/uf2_validate_bootloader.py" "$APP_UF2"
fi

printf '\nUF2 (%s): %s\n' "$MAINBOARD" "$APP_UF2"
