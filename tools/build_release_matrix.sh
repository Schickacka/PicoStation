#!/usr/bin/env bash
# Build the full 16-UF2 "Schickacka R1" Pico 1 (RP2040) release matrix:
#   Boards : PU18, PU8
#   Clocks : stock (OFF), OC (ON)
#   Regions: SCEA (0), SCEE (1), SCEI (2), Generic (3)
set -euo pipefail

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
RELEASE_TAG="${1:-Release_1.1}"
BUILD="$ROOT/tools/build-src"
OUT_ROOT="${2:-$ROOT/releases/$RELEASE_TAG}"
SUBQ_CRC="${3:-OFF}"
MENU_BIN_OVERRIDE="${4:-}"
WARN_LOG="$BUILD/matrix_warnings.log"

case "$OUT_ROOT" in
    *".."*) echo "Refusing unsafe OUT_ROOT with '..': $OUT_ROOT" >&2; exit 1 ;;
    "$ROOT/releases/"*) ;;
    *) echo "Refusing OUT_ROOT outside $ROOT/releases/: $OUT_ROOT" >&2; exit 1 ;;
esac

rm -rf "$OUT_ROOT"
mkdir -p "$OUT_ROOT/PU18" "$OUT_ROOT/PU8" "$BUILD"
: > "$WARN_LOG"

region_id() {
    case "$1" in
        SCEA) echo 0 ;;
        SCEE) echo 1 ;;
        SCEI) echo 2 ;;
        Generic) echo 3 ;;
        *) echo "Unknown region $1" >&2; exit 1 ;;
    esac
}

menu_bin_for_region() {
    if [ -n "$MENU_BIN_OVERRIDE" ]; then
        echo "$MENU_BIN_OVERRIDE"
        return
    fi
    case "$1" in
        SCEA)
            if [ -f "$ROOT/picomenu/build/picostation-menu-scea.bin" ]; then
                echo "picomenu/build/picostation-menu-scea.bin"
                return
            fi
            ;;
        SCEE)
            if [ -f "$ROOT/picomenu/build/picostation-menu-scee.bin" ]; then
                echo "picomenu/build/picostation-menu-scee.bin"
                return
            fi
            ;;
    esac
    if [ -f "$ROOT/picomenu/build/picostation-menu.bin" ]; then
        echo "picomenu/build/picostation-menu.bin"
    else
        echo "picomenu/picostation-menu.bin"
    fi
}

# --- App-only UF2s by default (USB BOOTSEL + SD:/UPDATE/ compatible).
# Set PICOSTATION_SD_BOOTLOADER=ON only if you explicitly want merged Stage2+Stage3 builds.
PICOSTATION_SD_BOOTLOADER="${PICOSTATION_SD_BOOTLOADER:-OFF}"
BL_DIST="$ROOT/tools/picostation-sdcard-bootloader/dist"
if [ "$PICOSTATION_SD_BOOTLOADER" = "ON" ]; then
    "$ROOT/tools/build_sdcard_bootloader.sh"
fi

for BOARD in PU18 PU8; do
    for OC in OFF ON; do
        OC_TAG=""
        [ "$OC" = "ON" ] && OC_TAG="_OC"
        for REG in SCEA SCEE SCEI Generic; do
            RID=$(region_id "$REG")
            MENU_BIN=$(menu_bin_for_region "$REG")
            OUT_NAME="picostation_${RELEASE_TAG}_${BOARD}${OC_TAG}_${REG}.uf2"
            echo "=== Building $OUT_NAME (MAINBOARD=$BOARD, OC=$OC, REGION=$RID, SUBQ_CRC=$SUBQ_CRC, MENU=$MENU_BIN) ==="
            cmake -S "$ROOT" -B "$BUILD" -G Ninja \
                -DPICO_SDK_PATH="$ROOT/tools/pico-sdk" \
                -DPICO_BOARD=pico \
                -DPICOSTATION_VARIANT=picostation_pico1 \
                -DPICOSTATION_MAINBOARD="$BOARD" \
                -DPICOSTATION_OVERCLOCK="$OC" \
                -DPICOSTATION_SCEX_REGION="$RID" \
                -DPICOSTATION_SUBQ_CRC="$SUBQ_CRC" \
                -DPICOSTATION_SCEX_OPEN_DRAIN=OFF \
                -DPICOSTATION_EXT_LEDS=OFF \
                -DPICOSTATION_MENU_BIN="$MENU_BIN" \
                -DCMAKE_BUILD_TYPE=Release >/dev/null
            ninja -C "$BUILD" 2>&1 | tee -a "$WARN_LOG"
            OUT_UF2="$OUT_ROOT/$BOARD/$OUT_NAME"
            cp "$BUILD/picostation_pico1.uf2" "$OUT_UF2"
            if [ "$PICOSTATION_SD_BOOTLOADER" = "ON" ]; then
                python3 "$ROOT/tools/uf2_merge_bootloader.py" \
                    "$OUT_UF2" "$BL_DIST/boot2.bin" "$BL_DIST/boot3.bin" "$OUT_UF2.merged.uf2" 2>&1 | tee -a "$WARN_LOG"
                mv "$OUT_UF2.merged.uf2" "$OUT_UF2"
                python3 "$ROOT/tools/uf2_validate_bootloader.py" "$OUT_UF2" 2>&1 | tee -a "$WARN_LOG"
            fi
        done
    done
done

# Restore default build-src configuration (PU18, non-OC, Generic)
DEFAULT_MENU_BIN=$(menu_bin_for_region Generic)
cmake -S "$ROOT" -B "$BUILD" -G Ninja \
    -DPICO_SDK_PATH="$ROOT/tools/pico-sdk" \
    -DPICO_BOARD=pico \
    -DPICOSTATION_VARIANT=picostation_pico1 \
    -DPICOSTATION_MAINBOARD=PU18 \
    -DPICOSTATION_OVERCLOCK=OFF \
    -DPICOSTATION_SCEX_REGION=3 \
    -DPICOSTATION_SUBQ_CRC=OFF \
    -DPICOSTATION_SCEX_OPEN_DRAIN=OFF \
    -DPICOSTATION_EXT_LEDS=OFF \
    -DPICOSTATION_MENU_BIN="$DEFAULT_MENU_BIN" \
    -DCMAKE_BUILD_TYPE=Release >/dev/null
ninja -C "$BUILD" >/dev/null
if [ "$PICOSTATION_SD_BOOTLOADER" = "ON" ]; then
    python3 "$ROOT/tools/uf2_merge_bootloader.py" \
        "$BUILD/picostation_pico1.uf2" "$BL_DIST/boot2.bin" "$BL_DIST/boot3.bin" "$BUILD/picostation_pico1.uf2.merged.uf2" >/dev/null
    mv "$BUILD/picostation_pico1.uf2.merged.uf2" "$BUILD/picostation_pico1.uf2"
fi

echo "=== COMPILER WARNINGS COUNT ==="
grep -ic "warning:" "$WARN_LOG" || true
rm -f "$WARN_LOG"

echo "=== GENERATED UF2s ==="
ls -lh "$OUT_ROOT/PU18" "$OUT_ROOT/PU8"
