[Português (BR)](../PROJECT_FEATURES.md) · **English** · [Nederlands](../nl/PROJECT_FEATURES.md)

# PicoStation — Implemented features (`PROJECT_FEATURES.md`)

> **Maintenance rule.** Consult this catalogue before proposing or implementing features to avoid duplicating or overlooking existing work. Update it after completing each feature.

- **PicoStation firmware (RP2040)** — Release 2.9
- **PicoMenu (PS1 loader)** — Release 2.8 introduced Tools 4A/4B, seasonal events, six languages and L2/R2 jumps. This branch adds Dutch as the seventh language.
- **PicoPlayer (audio + MDEC/STR)** — Release 2.4 retained 24 BIOS-style SoundScope patterns without tearing and the video switching fix. This branch adds English and Dutch controls.
- **PicoManager (desktop)** — 2.6.1 added seasonal events (`snow=0|1|2`), `latest=` preservation, `Dumps/` exclusion and Settings fixes. This branch offers PT-BR, EN and NL.

## 1. RP2040 firmware (`src/`, `include/`, `pio/`)

### Optical drive emulation and PS1 hardware

- **Core 0** controls reset, 1×/2× speed, sled/Mechacon, SOCT and SubQ. **Core 1** handles I2S DMA (`pio0`), SD reads (FatFS SPI1) and SCEX modchip (`pio1`). Native `.CUE`/multi-BIN support via `cueparser` plus `.ISO`.
- **LibCrypt.** `DiscImage::loadSbi()` in `src/disc_image.cpp` loads a Redump `.sbi` or `.lsd` beside the `.cue`, sorts it in memory and uses `O(log N)` binary search to emulate SubQ CRC failure (`CRCF=0` on CXD2510Q/CXD2545Q in `src/subq.cpp`). No destructive PPF patch is required. LibCrypt’s ceiling is 64 sectors. Of 233 local Redump SBI files, 227 discs had the maximum observed 32 sectors. None exceeded the cap. See `PS1_NOTAS` D6 and `DOC_D`§4.4 for actual SubQ CRC parameters.
- **SCEX hardware** (`pio1`, `src/modchip.cpp`) supports SCEA (`LICENSEA.DAT`), SCEE (`LICENSEE.DAT`), SCEI and Generic (both `LICENSEJ.DAT`), automatic timing scaling under `_OC` and open-drain operation.
- **Boot sector patching and EDC bypass** (`src/disc_image.cpp`, `EXTENDED_SKIP_BOOTSECTOR`, `EXTENDED_SKIP_EDC`) allow any game region on Japanese (SCEI), American or European consoles.
- **Dynamic Mechacon/RP2040 overclock** (`_OC` + `EXTENDED_OVERCLOCK`) is optional on PU-8/PU-18. CMake rejects other boards and `plus` combinations with `_OC` but no Mechacon clock pin.
- **Hard reset** (`EXTENDED_HARD_RESET`) pulses `Pin::RESET` for a clean Full Boot. Disc swapping and multi-disc games use the `Pin::DOOR` lid sensor and expansion buttons.
- **USB and SD bootloader** (`CMakeLists.txt`, `tools/picostation-sdcard-bootloader-main/bootloaderpicostation.uf2`). `PICO_FLASH_SPI_CLKDIV=4` in `bs2_default` allows reliable direct USB boot on both boards and `SD:/UPDATE/` updates via `bootloaderpicostation.uf2` (0BSD). `EXTENDED_SAVE_CFG` uses `config.tmp` → `f_sync` → `config.ini→config.bak` rotation → `f_rename` so a readable configuration survives power loss. `CACHED_SECS=32` remains unchanged. `PICO_CMD_BOOTLOADER` with argument `0xBEEF` enters BOOTSEL without opening the console.
- **Telemetry** (`EXTENDED_GET_SYSINFO`, virtual LBA 160 / sector 4810) reports firmware, board, overclock, SCEX, actual RP2040 MHz, RAM (static + heap + stack / 264 KB), flash (binary / 2048 KB), ADC4 temperature in 0.1 °C, SD filesystem (FAT16/FAT32/exFAT) and usage in percent and used/total GB (FAT32 FSInfo, exFAT Allocation Bitmap).
- **Card swaps and cold-start retries** (`EXTENDED_SD_REMOUNT`, `DirectoryListing::init`, `sd_spi.c`) unmount FatFS/SPI on lid opening (`Pin::DOOR`), remount on closing (up to five `f_mount` calls, 50/80/100/120 ms, `"LST1"` handshake) and start SPI Mode 0 with up to eight `CMD0` attempts. `sd_deinit()` keeps matching pulls.
- **Releases 2.8/2.9** send `CMD12` after `CMD18` errors. SPI runs at 24 MHz with `MAX_RETRIES = 100000` and `GPIO_SLEW_RATE_FAST`/12 mA on SCK/MOSI/CS. Writes and `CTRL_SYNC` time out after 500 ms. `disk_read()` retries physically and console reset remounts safely. Core 1 uses a 4 KB stack. Removing unwind tables leaves >33 KB heap. SDIO 2.9 serves `/Dumps/BIOS` and `/Dumps/MemoryCards` under hidden Dumps. A RAM-only `TIMER_IRQ_0` handles SubQ with stable 5 µs `SCOR`. `ModChip`/`DriveMechanics` use fast RAM timing. Full Boot and I2S restart with safe PWM order and finite timeouts. Mounting closes menu files.

### Real-time SD audio (`src/pico_audio.cpp`, `third_party/libhelix-mp3/`)

- Direct RP2040/I2S decoding of MP3 (CBR/VBR up to 320 kbps with optimised SRAM `libhelix-mp3`, bounds checks on SideInfo/CRC and defined `CLZ` behaviour) and WAV (16-bit PCM, 44.1 kHz). **FLAC and OGG Vorbis require conversion to MP3/WAV on the computer with PicoManager.**
- Shared scratch space over `pioSamples[2..31]` (`CACHED_SECS = 32`) saves RAM. The `/PicoPlayer/` catalogue (`PPA1`) reads title, artist, album, duration, bit rate, sample rate, format and 128×128 8 bpp `.cov` covers (`PP_ART`).

## 2. PicoMenu (`picomenu/src/`)

### Navigation and boot

- Sorted nested directories, smoothly scrolling long names, X of Y counter, `config.ini` and `background.raw` support. Asynchronous `.cov` covers (128×128, 8 bpp) for folders and `.cue` files. `pm_lang.c` defaults to PT-BR (`lang=8`) and supports EN, DE, ES, FR, IT and NL (`lang=11`).
- **Per-game options** (`OVERLAY_OPTIONS`) include Fast Boot (GameID `0x21` to MemCard PRO/SD2PSX and LoadExec), Full Boot (Sony BIOS hard reset), PM Cheat Engine (`.cht`, individual or batch toggles), PicoPlayer 2.4 disc video (`.cue` mount without reset), and per-session Overclock, EDC correction and Bootsector fix.
- **Shortcuts.** X/O (`openMask`) opens folders or game options. □ opens PicoPlayer 2.4 SD music, hidden and disabled without SD. SELECT opens Tools.
- **Tools** (`pm_mcman.c`, `pm_padtest.c`, `pm_sysinfo.c`)
  - Memory Card Manager supports hot-plug, relocated multiblock copies, atomic moves, □ multiselect, full block 0 formatting (Broken Sector List `16..35` and `'MC'` backup at `63`), dynamic SD Game ID selection and a permanent PicoStation Memory Card entry (`PICO-00001`).
  - Controller Diagnostics stabilises `SIO0` for Sony controllers and Bluetooth adapters, reads digital/analogue inputs (extremes and drift), switches modes and controls both motors separately. Both tools support snow and screensaver.
  - System Information shows live BIOS version/date/model/CRC32, region, NTSC 60Hz/PAL 50Hz, GPUv0/GPUv2, HC05 Mechacon date/version, RAM/VRAM and all RP2040 telemetry (board, overclock, SCEX, MHz, °C, SD usage). System Updater enters USB BOOTSEL (`RPI-RP2`). Credits lists contributors and licences. ○ returns from information and credits.
- **BIOS audit (2.7/2.8).** Fast Boot and Full Boot wait for `CDROM_CMD_STOP` (`INT3` + `INT2` before `PICO_EXT_HARD_RESET`), clear CD-ROM IRQs, mute SPU and zero timers including on soft reset fallback. Overclock exclusions use actual game paths. ISO9660 root reads cover up to 16 sectors and ignore case like `SYSTEM.CNF`. `_heapLimit = 0x801F4000` protects 48 KB of stack.
- **Settings** (`pm_settings.c`, △, `OVERLAY_SETTINGS`) uses aligned option/value columns, ←/→ and theme-coloured arrows. Choose language, theme (PlayStation, PSone with fixed grey grid and contrasting cursor pulse, Midnight/OLED, Custom), player theme (PlayStation/PSone), seasonal events (Off/Christmas/New Year, `snow=0|1|2`, once via `latest=2.9`), list style 0/1, wallpaper if `SD:/background.raw` exists, screensaver 0/30/60/120/300, autostart 0/3/5/10 and confirm/back X/O or O/X. Defaults include `opt_overclock` (hidden without `_OC`), `opt_edc` and `opt_bootsector`. Save to SD (config.ini, fast boot default) or slot 1 (automatic without SD).
- **Live SD swap** (`main.c`, `pm_settings.c`). Open the lid to change cards with power on. Closing remounts SD. The dialog waits for firmware `"LST1"`, retries `EXTENDED_SD_REMOUNT` halfway through 2500 ms and aborts safely on INT5 or timeout. Without SD, No SD Card appears, □ PicoPlayer is hidden and blocked, `.ini` writes fail explicitly and saving locks to slot 1. Remounting synchronises telemetry and wallpaper.
- **Slot 1** (`pm_memcard.c`) stores an 8 KB PS1 `SC` block, colour 16×16 Raspberry icon, title `Configurações do PicoStation` and serial/Game ID `BIPICO-00001`. Compatible with PSXMemCard/SD2PSX/MemCard PRO/OWMC. Cold-start retry without SD. `EXTENDED_SAVE_CFG` writes `config.ini` atomically.
- **Display.** White System Information title on PSone, opaque wallpaper, right texture strip flush and trail-free snow. After inactivity (`screensaver=60` seconds by default in `config.ini` or PicoManager, 0 disables it), the official PlayStation logo in its original colours bounces DVD-style at random angles on black (`RGB 0,0,0`). Any button wakes the menu instantly.

## 3. PicoPlayer 2.4 (`picomenu/src/picoplayer/`)

### Music and SoundScope

- **PlayStation/PSone** at 640×480i shows numbered tracks (coloured dots per slot, > for playback), grid, cover, green progress bar, horizontal L/R VU hidden during video, repeat (off/one/all), shuffle, program and playback controls.
- **SoundScope** reproduces 24 BIOS patterns in 320×240p NTSC / 320×256p PAL with separate buffers `(0,0)` and `(320,0)`, `GP0(02h)` FillRect, `GP0(01h)` cache flush, `GP0(E2h)`/`GP0(E6h)` reset, sliced feedback without UV wrap and fresh VBlank edges (60 fps without tearing on 12 and 24). Aligned SPU capture uses safe timeouts, exact `sin`/`cos` lookup tables and a clean return to 640×480i.
- **Source browser (△)** opens SD `.cue` video. Without SD the empty catalogue says “NO SD CARD. INSERT AN SD CARD AND CLOSE THE LID” and never offers `No SD Card` as a folder. Opening the lid during music, video (PiP/full screen) or screensaver stops playback, safely unmounts the image and card and returns to PicoMenu’s lid dialog.

### Game video

- **Scanner** (`pp_iso_scan.c`) uses iterative ISO9660 BFS, cycle detection (`s_visitedDirs`), full 2340-byte sector reads safe on Form 2 and LBA deduplication. Handles `.STR`, `.FMV`, `.MOV`, `.BS`, `.IKI`, `.MDEC`, `+0x28` camera headers, Polyphony IKI `0x0160/"IS"` with LZSS, Eidetic `.HOG` and Konami `ZMOVIE.STR`. Raw scans use prime step 2557 and a progress bar for discs without ISO indexes, including `0x8001`/`0x8101`, `SMJ\x01` and `STREAM.DAT`. Duration estimate format is `| HH:MM:SS | EXT |`.
- **Hardware MDEC** (`pp_mdec.c`) handles BS v1/v2/v3, `+0x28` prefix, Square `SMJ\x01` (2040 B/sector) and Polyphony IKI with GT-ZIP LZSS (individual `qscale` and 10-bit DC per 8×8 block, heights not divisible by 16 such as 640×216 → 640×224). Software VLC/RLE feeds hardware IDCT and YUV→RGB via MDEC DMA0/DMA1 without undefined behaviour. Automatic 1×/2× selection handles 1× briefings and 30 fps clips.
  - XA-ADPCM uses CD-ROM/SPU hardware. Square AKAO stereo 44.1 kHz SPU-ADPCM uses a DMA4 ring buffer and `IRQ_SPU` on voices 22/23 (`SMN\x01`/`SMR\x01`). Pause and Stop mute immediately.
  - Hardware VBlank (`g_vblankCounter`) provides exact 1.000× timing, `GETLOC_P` frame-accurate pause/resume.
  - 16-bit PiP at `(111, 161, 238×126)` in 640×480i uses post-VBlank presentation to prevent list flicker and vertical tearing.
  - Full screen uses 24-bit True Color 320×240p/256p or HDMI-safe 512×240p 16-bit for `w > 320`. GPU scaling 640→512 avoids horizontal cropping at 640×192, 640×216 and 640×224 while respecting `rawH`. Vertical double buffering on fresh VBlank edges prevents tearing and leaves VRAM `x >= 640` intact.
  - Top-left 24-bit OSD stays hidden on entering full screen during playback. Switching or resuming shows `▶ NAME.EXT` for 3 s. Pausing shows `|| PAUSED NAME.EXT` in gold. EOF advances or returns to PicoPlayer after the last video. △ shows a gold-bordered **UNMOUNT IMAGE?** dialog with the `.cue` name.

## 4. PicoManager (`picomanager/`)

- Cross-platform Python application for `.cue`/`.bin` games, Game ID extraction, `.cov` cover downloads and conversion, `.cht` cheats, `config.ini`, wallpapers and the `/PicoPlayer/` audio catalogue.
- **2.6.1 (release 2.9)** adds seasonal controls (`snow=0|1|2`), keeps `latest=` outside CRC32, skips `Dumps/` in game/image scans and fixes save destination, Western/Asian layout and theme synchronisation. **Format SD** (`sd_format.py`) requests elevation on demand and uses MBR + 4 MiB + exFAT (default) or FAT32, 32/64 KB.

## 5. Bench utilities (4A and 4B, PicoMenu 2.8 / FW 2.9)

- L2/R2 letter jumps with a smooth letter indicator in the main game list.
- Tools includes automatic NTSC/PAL 240p/256p calibration with full HUD, five independent SPU tests and a CD-ROM ↔ PicoStation benchmark calibrated on real hardware.
- BIOS Dumper (512 KB → `SD:/Dumps/BIOS/`) and memory card backup/restore/delete (`.mcr` ↔ `SD:/Dumps/MemoryCards/`).
