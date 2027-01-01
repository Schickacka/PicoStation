[Português (BR)](CHANGELOG.md) · **English** · [Nederlands](CHANGELOG.nl.md)

# Changelog — PicoStation

This file records significant changes to PicoStation firmware (RP2040), PicoMenu, PicoPlayer and PicoManager.

## Release 2.9 (2026-12-30)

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

## Release 2.7.1 / 2.7

- **PicoStation 2.7** strengthened cold-start mounting (up to five attempts, SPI Mode 0, up to eight `CMD0` attempts), detected lid opening (`Pin::DOOR`) and synchronised card swaps (`EXTENDED_SD_REMOUNT`).
- **PicoMenu 2.6** added the lid dialog and no-card screen, hid and blocked □ PicoPlayer and `.ini` writes without SD, added a memory card save (`BIPICO-00001`) with a coloured Raspberry icon and enabled ←/→ in Settings.
- **PicoPlayer 2.2** safely stopped audio, video and the screensaver on lid opening and showed Brazilian Portuguese instructions when no SD card was present.
- **PicoManager 2.6 / 2.5** introduced the PicoPlayer theme selector and Format SD utility (MBR + 4 MiB + exFAT / FAT32).
