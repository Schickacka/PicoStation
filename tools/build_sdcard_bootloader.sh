#!/bin/sh
# Build PicoStation SD Card Bootloader Stage 2 + Stage 3 artifacts.
# Outputs:
#   tools/picostation-sdcard-bootloader/dist/boot2.bin            (256 B, checksummed)
#   tools/picostation-sdcard-bootloader/dist/boot3.bin            (Stage 3 raw, @0x101F0000)
#   tools/picostation-sdcard-bootloader/dist/bootloaderpicostation.uf2 (standalone bootloader UF2)
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BL="$ROOT/tools/picostation-sdcard-bootloader"
BUILD="$BL/build"
DIST="$BL/dist"
SDK="${PICO_SDK_PATH:-$ROOT/tools/pico-sdk}"

mkdir -p "$DIST"

cmake -S "$BL" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DPICO_SDK_PATH="$SDK" >/dev/null

WARN_LOG="$BUILD/bootloader_warnings.log"
: > "$WARN_LOG"
ninja -C "$BUILD" 2>&1 | tee -a "$WARN_LOG" >/dev/null
WARNS=$(grep -ic "warning:" "$WARN_LOG" || true)
echo "=== BOOTLOADER COMPILER WARNINGS COUNT ==="
echo "$WARNS"

IMG="$BUILD/src/boot3/picostation_sdcard_bootloader.bin"
STAGE2="$BUILD/src/boot2/picostation_sdcard_bootloader_stage2_padded_checksummed.S"
UF2="$BUILD/src/boot3/picostation_sdcard_bootloader.uf2"

python3 - "$IMG" "$STAGE2" "$DIST" <<'PY'
import re, struct, sys
img = open(sys.argv[1], "rb").read()
# stage2 (256 B) from checksummed asm
t = open(sys.argv[2]).read().split(".section .boot2")[1]
stage2 = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", t))[:256]
assert len(stage2) == 256
PROG_AREA_END_OFF = 2 * 1024 * 1024 - 64 * 1024
stage3 = img[PROG_AREA_END_OFF:]
# trim trailing 0xFF padding to keep artifact compact; re-pad to 256
end = len(stage3)
while end > 0 and stage3[end - 1] == 0xFF:
    end -= 1
stage3 = stage3[:end]
dist = sys.argv[3]
open(dist + "/boot2.bin", "wb").write(stage2)
open(dist + "/boot3.bin", "wb").write(stage3)
print("stage2:", len(stage2), "stage3:", len(stage3))
PY

cp "$UF2" "$DIST/bootloaderpicostation.uf2"

echo "Artifacts in $DIST"
ls -l "$DIST"

if [ "$WARNS" != "0" ]; then
    echo "ERROR: bootloader build produced $WARNS warnings" >&2
    exit 1
fi
