[Português (BR)](README.md) · **English** · [Nederlands](README.nl.md)

# PicoStation

**PicoStation** is a fully open-source optical drive emulator (ODE) for **PlayStation 1 (PU-8 and PU-18)** built around a **Raspberry Pi Pico (RP2040)**. It includes the embedded **PicoMenu** with hardware diagnostics and a screensaver, **PicoPlayer** for native MP3/WAV, hardware FMV/MDEC video and SoundScope, and **PicoManager** for managing the SD card on Windows, Linux and macOS.

[**Documentation**](docs/en/README.md) · [**Firmware installation**](docs/en/PicoStation-Firmware.md) · [**Upstream downloads and release history**](https://github.com/Schickacka/PicoStation/releases)

> **Languages in this branch.** In PicoMenu press **△** at the root, choose **Idioma → English** and save. PicoPlayer follows the menu language. In PicoManager, Settings lets you choose the desktop language separately from the console language. English uses `lang=0`, Brazilian Portuguese `lang=8` and Dutch `lang=11`. **Build [PicoMenu](docs/en/PicoMenu.md) from source before building firmware** to include the new translations. Existing downloads and prebuilt menus predate this change.

## Components

### [PicoStation — RP2040 firmware](docs/en/PicoStation-Firmware.md)

Both cores and the PIO units emulate the PS1 optical bus in real time. Features include PU-8/PU-18 support, optional `_OC` overclock, SCEA/SCEE/SCEI/Generic regions, multitrack CDDA, LibCrypt, live audio decoding and hardware/SD telemetry. Automatic recovery uses `CMD12` after `CMD18` errors, 24 MHz SPI, safe write timeouts and `CTRL_SYNC`. SDIO 2.9 reads and writes `/Dumps/BIOS` and `/Dumps/MemoryCards` while hiding `Dumps/` from the game list.

Core 1 has a 4 KB stack and over 33 KB of heap remains free. A dedicated SubQ alarm in RAM (`TIMER_IRQ_0`) keeps `SCOR` pulses stable at 5 µs. I2S and Full Boot reset cleanly. The firmware closes menu files when mounting games and safely unmounts and remounts SD when you open and close the lid.

### [PicoMenu — PS1](docs/en/PicoMenu.md)

Browse microSD folders, jump by letter with **L2/R2**, view `.cov` covers, choose Fast Boot or Full Boot, configure Overclock/EDC/Bootsector, apply GameShark `.cht` cheats and send GameID to OpenWirelessMC, MemCard PRO or SD2PSX. **SELECT** opens Tools. The BIOS-style memory card manager supports hot-plug, relocated copies, SD backup/restore/delete and dynamic Game ID mounting. Other tools include controller diagnostics, automatic NTSC/PAL 240p/256p video tests, SPU audio tests, CD-ROM benchmark, BIOS dumper, system information, BOOTSEL updater and credits.

The menu has seven languages, a burn-in screensaver, a PicoPlayer shortcut and seasonal events (Off, Christmas snow, New Year fireworks, enabled once via `latest=2.9`).

### [PicoPlayer — Audio, FMV/MDEC & SoundScope](docs/en/PicoPlayer.md)

The native 640×480i player offers dark PlayStation (PU-20) and light PSone (PM-41) themes. Play `.mp3` (CBR/VBR up to 320 kbps) or `.wav` directly from `SD:/PicoPlayer/` with ID3 tags and covers. SoundScope’s 24 BIOS-style visualisations use separate buffers at 320×240p NTSC / 320×256p PAL for tear-free output.

Hardware video playback supports STR/BS v1–v3, SMJ, Polyphony IKI with GT-ZIP LZSS, `.HOG` containers, raw-disc scanning, XA-ADPCM and stereo 44.1 kHz AKAO SPU-ADPCM. Switch videos in PiP or full screen. Opening the lid stops playback safely.

### [PicoManager — Windows, Linux & macOS](docs/en/PicoManager.md)

Prepare microSD with MBR, 4 MiB alignment, exFAT (default) or FAT32, and 32/64 KB clusters. Windows supports cards over 32 GB with elevation on demand. Linux detects `exfatprogs`. Manage games, convert `.cov` covers and import `.flac`, `.wav`, `.mp3`, `.ogg`, `.m4a` and `.opus` as LAME VBR V0, 320 kbps CBR or lossless WAV. Create `index.pp` with shared covers, edit `config.ini` (theme, launch defaults and screensaver) and generate `background.raw`.

## Swapping cards with the console on

1. **Open the CD lid** in PicoMenu or PicoPlayer with the PS1 on.
2. **Wait for the lid warning.** PicoStation has then safely unmounted SD, stopped SPI and interrupted any music, video or screensaver.
3. **Remove the microSD card and insert the replacement.**
4. **Close the lid.** The new card mounts automatically. Games and settings reload immediately without a restart.

> **Never remove the card with the lid closed or while saving settings.** Closing the lid without a card displays **No SD Card**, hides □ PicoPlayer and locks saving to Memory Card (Slot 1).

## Background and origins

A Raspberry Pi Pico replaces the original CD drive, loading `.cue`/`.bin` games and audio from microSD at optical-drive speed while preserving the original console hardware’s behaviour. This open-source fork builds on the PS1 community’s work.

- [paulocode/picostation](https://github.com/paulocode/picostation) — original creator
- [megavolt85/PicoStation](https://github.com/megavolt85/PicoStation) & [megavolt85/picostation-menu](https://github.com/megavolt85/picostation-menu) — firmware and menu foundations
- `ps1-bare-metal` (spicyjpeg), `FatFS`, `cueparser`, `libhelix-mp3`
- [VirtualPicoStation](https://github.com/Schickacka/VirtualPicoStation) — ODE protocol HLE emulator integrated with PCSX-Redux for Windows testing

The aim is to keep all RP2040, MIPS menu, player and desktop source open, concentrating on real hardware stability, multitrack CDDA games, all BIOS regions (SCEA/SCEE/SCEI), modern peripherals (OpenWirelessMC, MemCard PRO, SD2PSX, BlueRetro) and PU-8/PU-18 support.

## How it works

The drive microcontroller (Mechacon / `HC05`) communicates with the CD signal processor (DSP) through serial commands, the SubQ subchannel (`SCOR`, `SQCK`, `SQSO`), mechanical sensors (`LMTSW`, sled/focus) and the I2S sector/audio bus (`DATA`, `BCLK`, `LRCK`). The RP2040 emulates this bus in real time with two cores and PIO state machines.

- **Core 0** answers Mechacon commands, simulates the sled, generates SubQ (TOC, MSF position, LibCrypt) and injects the ModChip `SCEX` region signal.
- **Core 1** reads `.bin`/`.cue` sectors or decodes MP3/WAV from microSD via SPI/FatFS, applies CD-ROM scrambling and feeds I2S by DMA.
- **PicoMenu** starts on a virtual disc presented by the RP2040. Selecting a game or opening PicoPlayer unmounts that disc and mounts the selected SD image.

## Community recommendations for stable operation

### microSD

- **Use genuine cards** such as SanDisk Ultra/Extreme, Samsung EVO/PRO or Kingston Canvas Select/Go! Unbranded or counterfeit cards can have random latency spikes causing frozen FMVs, broken audio or failure to mount multitrack games.
- **Format SD** in PicoManager 2.6.1 prepares MBR (DOS), 4 MiB alignment, exFAT by default or FAT32, with 32 KB clusters (64 KB on cards ≥128 GB).
- **Avoid fragmentation.** Copy large batches to a freshly formatted card to reduce seeks, especially CDDA games with dozens of `.bin` files.

### Soldering, wiring and electrical precautions (PU-8 and PU-18)

- **Keep wires short**, especially clock/I2S (`BCLK`, `LRCK`, `DATA`), microSD SPI and `MECHACON_CLK` (`GPIO 3`). Long wires act as antennas and can cause noise, read errors and unreliable booting.
- Use **28–30 AWG** signal wires and **24–26 AWG** for `3.3V`/`GND`. Provide good ground connections near the PS1 board and microSD module.
- Prefer a passive **direct 3.3 V** reader. A 5 V→3.3 V regulator or series level converter can drop the voltage and degrade SPI signals.
- **Mandatory bench procedure.** PU-8 standby stays at `~3.54 V` with mains connected even when switched off. **Unplug mains** before soldering, checking continuity or attaching USB to the Pico. Take ESD precautions, check the FFC orientation (blue side up on the QSB) before applying power and check continuity from pins to ground to rule out shorts.
- **Logic levels (3.3 V versus 3.5 V). The RP2040 cannot tolerate 5 V.** With the Pico off, GPIO above ~0.5 V can back-power it through ESD protection. Only use USB with the FFC connected if the QSB has protection diode `D1 / 1N5819`. With fly wires, disconnect the console completely before using USB.
- **Prevent bus contention and shorts.** On PU-8 lift `IC309` pins `44, 63, 66, 69`, remove the three rear I2S series resistors and the resistor/filter near `X101`. On PU-18 lift `IC701` pins `45, 46, 47, 56, 74, 77, 78, 80` and remove the resistor near the 67.737 MHz oscillator.
- **Unsupported boards** include PU-16 (SCPH-5903) and PU-20 onwards (bus internal to `CXD1817R`/`CXD2938Q`).
- **Critical overclock warning (`_OC`). Never connect RP2040 `GPIO 3` (`MECHACON_CLK`) to `OSC1` on `IC304` while the original clock is connected** (`IC701.68` on PU-18 or crystal `X302` on PU-8). On the 52-pin HC05 (late PU-8 and PU-18) OSC1 is **pin 14**. On the 80-pin early PU-8 (`MC68HC05L16`) it is **pin 21**.
- Clean away flux with isopropyl alcohol to avoid parasitic capacitance at DSP/Mechacon pins.

## Choosing the correct `.uf2`

Each Raspberry Pi Pico (RP2040) release provides **16 variants**.

| Parameter | Options | When to use |
|---|---|---|
| Board | `PU8` / `PU18` | Match the motherboard revision. |
| Clock | Standard / `_OC` | Use `_OC` **only** with the Mechacon clock wire on GPIO 3. |
| Region (SCEX) | SCEA (USA), SCEE (EUR), SCEI (JPN), Generic | Match the console BIOS or select Generic if unsure. |

See the [project wiki](docs/en/README.md) for installation, microSD layout and build instructions.

## Credits and licence

- **Fork and maintenance** — **Schickacka**
- **Thanks** — Gemmi, megavolt85, paulocode, Rama, Skitchin, Raijin, spicyjpeg, Danhans42, NicolasNoble, Maniac Vera and the entire PSX.dev community.
- Apache License 2.0 ([LICENSE](LICENSE))

## Release 2.9 (2026-12-30)

[CHANGELOG](CHANGELOG.en.md)

**PicoStation** 2.9 (RP2040) · **PicoMenu** 2.8 (PS1) · **PicoPlayer** 2.4 (audio, FMV/MDEC, SoundScope, unchanged) · **PicoManager** 2.6.1 (desktop)

### PS1 diagnostics, seasonal events and over 33 KB free

Stages 4A and 4B added diagnostics to PicoMenu’s **Tools** (SELECT). This release improved SD and memory card write integrity, added L2/R2 letter jumps, Christmas and New Year effects and full translations in six languages, stabilised FMV streaming and Full Boot on real consoles and updated PicoManager to 2.6.1.

### PicoStation 2.9 (RP2040)

- **SDIO 2.9** creates directories and transfers files under `/Dumps/BIOS` and `/Dumps/MemoryCards` with state validation. The root game list always hides `Dumps` alongside `UPDATE` and `PICOPLAYER`.
- **Write integrity** improved with a 500 ms timeout for writes and `CTRL_SYNC`. Mutual exclusion protects buffers shared by cores 0 and 1. Opening the lid or starting/ending SDIO invalidates the asset cache cleanly.
- **SRAM.** Core 1 now has a 4 KB stack. Unneeded unwind tables were removed from RAM. SDIO buffers safely reuse the asset cache, leaving over 33 KB of free heap on PU-8 and PU-18. Critical sector reads stay in SRAM with zero jumps to flash in time-critical loops.
- **Audio, FMV and Full Boot.** A RAM-only `TIMER_IRQ_0` alarm generates SubQ without flash calls in Core 0’s hot loops. RAM routines stabilise the 5 µs `SCOR` pulse and speed up control and sled timing. Full Boot and I2S restart with finite timeouts and safe PWM ordering after quiescence. Mounting a disc image closes menu files cleanly.

### PicoMenu 2.8

- **240p/256p video tests** include grid/overscan, SMPTE colour bars, greyscale/PLUGE, checkerboard/sharpness and drop shadow/scroll. NTSC/PAL detection is automatic and the HUD labels every active button.
- **SPU Audio Test** offers five independent tests (L/R balance, sine, sweep, white noise and eight-voice ADSR), a clear active marker, per-row descriptions and clean muting on exit.
- **CD-ROM Benchmark** measures sustained 1×/2× streaming and short/long seeks. It checks integrity and shows a reference panel calibrated on real PU-8 and PU-18 boards.
- **BIOS Dumper** copies the entire 512 KB BIOS to `SD:/Dumps/BIOS/` and shows the version, region and CRC32.
- **Memory Card Manager** can back up, restore and delete `.mcr` files in `SD:/Dumps/MemoryCards/` from the actions menu. The directory is checked before writing. Data is written first, then the directory.
- **L2/R2** jumps by letter. The letter stays visible while you hold the button. After a lid cycle, folder changes take priority over cover prefetching.
- **Full Boot** waits for CD-ROM stop confirmation (`INT3` + `INT2`) before hard reset. Soft reset fallback mutes SPU and resets timers. Overclock exceptions now use the actual game path.
- **Seasonal events** (`snow=0|1|2`) offer Off, Christmas (snow and a logo hat exclusive to that mode) and New Year (background fireworks). The first boot after upgrading enables New Year once, records `latest=2.9` outside CRC32 and respects subsequent manual choices.
- **Six languages** (PT-BR, EN, DE, ES, FR, IT) cover Settings, Memory Card Manager, Backup/Restore, 240p Video, CD-ROM Benchmark and Cheats. Controller symbols are consistent, the animated arrow appears only in actual lists and all four destructive dialogs share confirmation footers.

### PicoPlayer 2.4

Unchanged and fully compatible with PicoStation 2.9 and PicoMenu 2.8.

### PicoManager 2.6.1

- Settings adds a seasonal selector (`snow=0|1|2` for Off, Christmas with snow or New Year with fireworks) and preserves `latest=`, including `latest=2.9`, outside CRC32.
- Game and image scanners skip `Dumps/` at the SD root so BIOS dumps and `.mcr` backups stay out of the game list.
- Fixed save location mapping (`config.ini` on SD or memory card slot 1), Western/Asian button selection and synchronisation of the theme selector with `theme=` in `config.ini`.

## Release 2.8 (2026-12-24)

[CHANGELOG](CHANGELOG.en.md)

**PicoStation** 2.8 (RP2040) · **PicoMenu** 2.7 (PS1) · **PicoPlayer** 2.4 (audio, FMV/MDEC, SoundScope) · **PicoManager** 2.6 (desktop, unchanged)

### Why the firmware moved to 2.8

Intensive PU-8 and PU-18 tests exposed critical faults during video playback, stream changes and specific load sequences. The project fixed and verified all four items on real consoles before freezing the release.

1. Multi-block `CMD18` errors skipped `CMD12`, leaving the SD card stuck in read mode after a transient SPI Mode 0 failure.
2. Opening an image put the entire mount context on Core 1’s 2,048-byte stack, causing overflow.
3. Pausing or switching video could send a pause command from the CD-ROM read ISR while the stream was shutting down.
4. Comparison with the decompiled PS1 BIOS exposed differences in Fast Boot cleanup, SPU control, multi-sector ISO9660 reads, memory card block 0 formatting and PS1 stack safety margins.

### PicoStation 2.8 (RP2040)

- **SD/SPI** now sends `CMD12` after `CMD18` errors and waits for busy to clear after STOP. SPI runs at 24 MHz with increased `MAX_RETRIES` and `GPIO_SLEW_RATE_FAST` / 12 mA on `SCK`, `MOSI` and `CS`. Read failures trigger a physical reinitialisation attempt. Consecutive errors are counted and console reset safely remounts SD.
- **Core 1 stack.** Moving the mount context to the heap cut `DiscImage::load()` from 3,088 to 64 B and `fileopen()` from 568 to 64 B.
- **Performance.** SD sector reads cache the last track accessed. Loading or unmounting an image resets this cache.

### PicoMenu 2.7

- **Tools (SELECT)** brings together Memory Card Manager, Controller Diagnostics, System Information, System Updater (BOOTSEL) and Credits. ○ goes back on every screen. Settings no longer duplicates the shortcut.
- **BIOS-style Memory Card Manager** detects insertion and removal and clears the slot immediately. Multiblock copies relocate to free blocks without overwriting saves. It supports atomic moves between slots, multiple selection with □, the screensaver and snow mode. Full block 0 formatting writes the Broken Sector List (frames `16..35`) and backup `'MC'` header (frame `63`).
- **Dynamic Game ID** mounts any SD `.cue` for OpenWirelessMC, MemCard PRO, SD2PSX and compatible devices. PicoStation Memory Card (`PICO-00001`) stays first. `[D] ..` goes up a directory. Scroll arrows are symmetric (5 px) and PSone contrast improved.
- **Controller Diagnostics.** `SIO0` timing and state fixes stabilised original Sony controllers, 8BitDo and BlueRetro. The BIOS-style layout shows digital buttons and analogue X/Y position, extremes and drift. Switch digital/analogue modes and run either vibration motor independently, even in digital mode. Includes screensaver and snow support.
- **BIOS audit.** Fast Boot waits for drive stop, clears CD-ROM IRQs, mutes SPU channels and volume and resets timers before launching. ISO9660 root reads span up to 16 sectors. Both root and `SYSTEM.CNF` reads ignore case, spaces and `;1`. Setting `_heapLimit = 0x801F4000` reserves 48 KB up to `$sp` for music → covers → video transitions.

### PicoPlayer 2.4

- **SoundScope** uses separate buffers in 320×240p NTSC / 320×256p PAL while preserving the 640×480i interface. Framebuffer clear (`GP0(02h)`), texture cache flush (`GP0(01h)`), texture window/mask reset (`GP0(E2h)`/`GP0(E6h)`) and sliced feedback without UV wrap eliminate accumulated blur, saturation and black stripes on real hardware.
- Waiting for a fresh VBlank edge keeps fast patterns at 60 fps without horizontal tearing, including patterns 12 and 24. SPU capture follows the active buffer half with safe timeouts. Includes exact trigonometric tables and protection for **× + ↑/↓**.
- **FMV/MDEC.** Fixing the pause/switch race prevents freezes and SD disconnects across disc images.

### PicoManager 2.6

Unchanged and compatible with PicoStation 2.8, PicoMenu 2.7 and PicoPlayer 2.4.

### Plans at the time of release (stage 4A)

The next cycle targeted L2/R2 alphabetic jumps in the main game list and new Tools utilities for 240p video calibration, SPU tests (L/R, tones, sweep) and CD-ROM ↔ PicoStation read benchmarks and diagnostics.

## Release 2.6 — PicoStation 2.6 / PicoMenu 2.5.1 / PicoPlayer 2.2 / PicoManager 2.5

- **Christmas snow.** Two soft layers behind dialogs on every theme and over wallpaper, with a Santa hat on the PicoStation logo at startup, in the main menu, during autostart and in System Information. Enabled by default. Change it in **△ → Settings → Make it snow → Yes/No**. Saved to `SD:/config.ini` with full PicoManager 2.5 compatibility.
- **PicoPlayer 2.2** overlaps software VLC bitstream decoding with MDEC DMA1 slices and GPU uploads in PiP and full screen (≤320 px at 24 bits, >320 px scaled at 16 bits), preventing frame drops in demanding FMVs.
- **High-resolution PiP** buffers 40 columns (320 KiB, fallback to 20) to preserve proportions and sharpness at 512/640 px. Deferring DMA3 (CD-ROM) outside DMA1 (MDEC-out), dedicated `DMA_DPCR` priority and draining the 64-byte SPU FIFO between L/R uploads remove clicks in AKAO SPU-ADPCM.
- **640×480i** syncs on even fields to remove black horizontal stripes on the cursor and scrolling lists. Audio and video grids have a double-buffered screensaver with correct wake latch, clean music ↔ SoundScope transitions and safe unaligned byte reads in IKI.
- **PicoMenu 2.5.1 and firmware 2.6** return cleanly from PicoPlayer without duplicate pages or false empty folders for multitrack titles. RP2040 reset aborts safely on quiesce timeout. Covers, cheats, BG and cfg use ping-pong prefetch. `PicoAudio` drains on teardown by callback. `SCEx` is open-drain on PU-18 and push-pull on PU-8. Cheats start off with truncated pair/slide protection and ←/→ plus L2/R2 shortcuts.

## Release 2.5 — PicoStation 2.5 / PicoMenu 2.5 / PicoPlayer 2.1 / PicoManager 2.5

- **31.7 KB extra SRAM/heap.** Moving infrequent startup, mount and listing code to flash XIP kept real-time Mechacon, `SubQ`, I2S, sector/SD reads, `readLastGame()` and `libhelix-mp3` entirely in SRAM. Multitrack CDDA gained headroom without reducing `CACHED_SECS=32`.
- **Autostart** stores and restores Fast Boot, Regular Boot or Cheats and the cheat mask (`PICO_EXT_SET_LASTCHEATS`) in `lastgame.txt`. Preloading happens safely outside the I2S loop.
- **PicoPlayer 2.1** introduced the fixed light PSone grid based on PM-41, a horizontal L/R meter hidden during video, an integrated scan dialog, progress bar and flicker-free partial redraws at 640×480i.
- **SoundScope** has 24 patterns. SELECT picks a random first pattern and returns cleanly to 640×480i. In this release △ froze trails, ○ shuffled and □ changed palettes.
- **Two-stage PiP** decodes into a buffer, then uploads and draws a single quad at VBlank to avoid tearing. Mounted images send their GameID to the virtual memory card. During music, including SoundScope, L1 restarts the current track before going back.
- **PicoManager 2.5** selects PlayStation/PSone player themes and synchronises `config.ini`. Menu theme names became PlayStation, PSone, Midnight, OLED and Custom.

## Release 2.4 — PicoStation 2.4 / PicoMenu 2.5 / PicoManager 2.4

- **Direct USB boot and regional licences.** `boot2` uses `PICO_FLASH_SPI_CLKDIV=4` for reliable direct USB startup on PU-8 and PU-18 without an external bootloader. Updates via `SD:/UPDATE/` remain compatible with the included `bootloaderpicostation.uf2`. SCEA and SCEE show authentic regional screens. SCEI and Generic use the universal Japanese licence.
- **PicoMenu 2.5 Settings (△ at root)** aligns options and values in two columns. Themes include PS1 Fat, PSone Slim (3D grid and contrasting cursor pulse), Midnight/OLED and Custom. Options include list style, conditional wallpaper, screensaver, X/O swap and global Overclock/EDC/Bootsector defaults separate from per-boot changes. Save atomically to `SD:/config.ini` (`EXTENDED_SAVE_CFG`) or memory card slot 1 (`BIPICO-00001`), the automatic fallback without SD.
- **PicoManager 2.4 Format SD** adds a shield button for removable disks only. It requests privileges on demand via Windows UAC (exFAT and FAT32 >32 GB), Linux `pkexec` with an `exfatprogs` check or macOS `diskutil`. Layout is MBR + 4 MiB + exFAT (default) or FAT32 with 32/64 KB clusters.
