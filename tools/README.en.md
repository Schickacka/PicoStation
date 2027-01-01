[Português (BR)](README.md) · **English** · [Nederlands](README.nl.md)

# Development tools

This directory holds local tools only. You can still build the firmware normally with the submodules in `third_party/`.

## Contents

- `pico-sdk/` — local Pico SDK 2.1.1 copy used by the build script if `PICO_SDK_PATH` is unset.
- `RP2040_Pseudo_Atomic/` — fallback for atomic operations when the `third_party/` submodule is uninitialised.
- `venv/` — Python environment with `py7zr` for extracting official releases. **Do not move it between computers** because paths are absolute. Building and flashing UF2 files do not require it.
- `uf2_extract.py` — converts UF2 to a flat flash image for analysis.
- `uf2_patch.py` — patches individual bytes in the UF2 payload.
- `build_src.sh` — builds the Pico 1 (RP2040) source with local tools.

## Build from source

```sh
tools/build_src.sh
```

Output is `tools/build-src/picostation_pico1.uf2`. CMakeLists accepts an external `PICO_SDK_PATH` and uses `tools/RP2040_Pseudo_Atomic` when the submodule is absent. Standard submodule builds still work.

## Extract and patch UF2 files

```sh
python3 tools/uf2_extract.py firmware.uf2 -o firmware.bin
python3 tools/uf2_patch.py firmware.uf2 firmware_patched.uf2 0x4D6=10 0x34572=00bf
```

`uf2_patch.py` leaves the input file intact.

## Moving to another computer

The `build-src*` directories contain absolute paths. Remove them and rerun `tools/build_src.sh`. If you need `venv`, recreate it locally.

```sh
rm -rf tools/venv
python3 -m venv tools/venv
tools/venv/bin/pip install py7zr
```

Existing UF2 files and patches need no local build. Verify them with `sha256sum -c releases/SHA256SUMS`.
