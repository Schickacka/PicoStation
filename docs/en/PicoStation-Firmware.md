[Português (BR)](../PicoStation-Firmware.md) · **English** · [Nederlands](../nl/PicoStation-Firmware.md)

# PicoStation — RP2040 firmware

[← Index](README.md) | [README](../../README.en.md)

**PicoStation** turns a Raspberry Pi Pico (`RP2040`) into a real-time optical drive emulator for PlayStation 1 (`PU-8` and `PU-18`). It emulates game discs (`.cue`/`.bin`) and virtual audio CDs (`.mp3`/`.wav` in **PicoPlayer**).

## Architecture (dual-core RP2040 and PIO)

The RP2040 runs at `271.2 MHz`. Its two cores divide the work as follows.

### Core 0 — real-time control and subchannel data

- Receives serial Mechacon (`HC05`) commands over PIO (`XLAT`, `CMD_CK`, `CMD_DATA`) and responds via `SENS` (`GFS`, `FOK`, `COUT`, `XBUSY`, `LMTSW`).
- Simulates the sled moving between CD zones with different angular speeds.
- Produces **SubQ** in real time (`SCOR`, `SQCK`, `SQSO`), including the lead-in TOC (priority for `A0`/`A1`/`A2` on multitrack games), MSF position and LibCrypt patches (`.sbi`).
- Monitors **Reset** (tap to reset the current game, hold for over one second to return to PicoMenu) and the lid switch (`DOOR`, for multi-disc games).

### Core 1 — SD reads, decoding and I2S streaming

- Caches 32 sectors (`CACHED_SECS = 32`) and the last track accessed. `FatFS CLMT` provides O(1) seeks on FAT32 and contiguous exFAT `NoFatChain` files.
- Allocates the `DiscImage::load()` mount context on the heap to leave room on the 4 KB (4,096-byte) stack. Opening tracks on demand lets CDDA games with dozens of tracks mount in milliseconds.
- A dedicated `PIO1` state machine injects the ModChip region signature (`SCEX`) without jitter even under SD load. DMA feeds the PS1 I2S bus in sync with `LRCK` and `BCLK`.
- PicoPlayer reuses idle cache sectors (~141 KB) as fixed scratch space to avoid heap fragmentation. It decodes MP3 (`libhelix-mp3` in SRAM) or WAV PCM in real time.
- `EXTENDED_GET_SYSINFO` supplies live firmware version, board, overclock status, SCEX region, actual RP2040 clock (MHz), RAM/flash usage, internal `ADC4` temperature (°C), card usage and filesystem (`FAT16`/`FAT32`/`exFAT`). `EXTENDED_SAVE_CFG` saves `SD:/config.ini` atomically (`config.tmp` → `f_sync` → `f_rename`).

### Lid switch, hot swap and cold start

**You can swap the microSD card while the PS1 is on.** Opening the lid (`Pin::DOOR`) triggers `EXTENDED_SD_REMOUNT`. This stops PicoPlayer audio/video, shuts down FatFS/SPI and safely unmounts the card. Wait for the on-screen notice before swapping.

Closing the lid triggers up to five `f_mount` attempts, with `sd_deinit()` and increasing delays of 50/80/100/120 ms between attempts. The RP2040 reloads the root listing before publishing `"LST1"` (`MenuDataKind::LISTING`). PicoMenu waits for that confirmation. With no card, it shows **No SD Card**, hides and disables **□ PicoPlayer** and saves to the memory card.

- **SPI initialisation.** `sd_init()` uses SPI Mode 0 (`CPOL=0`/`CPHA=0`, as in the SD standard and `boot3`). It allows 2 ms to settle after `sd_deinit()`. `CS`, `MOSI` and `MISO` have pull-ups, `SCK` a pull-down. With CS high it sends 32 clock bytes (256 cycles) before `CMD0`. Up to eight attempts keep the pins active without deinitialising, with 16 dummy bytes and 10 ms between failures. The MISO-ready wait is capped at 64 bytes to avoid hangs after insertion.
- **Retries.** `acmd41_loop()` and `cmd1_loop()` reject negative bus results. `sd_deinit()` leaves all four pins as inputs with Mode 0 pulls. `DirectoryListing::init()` and `remount()` try `f_mount(&s_fatFS, "", 1)` up to five times with the same delays, adding 0 ms on first-attempt success. Only after all attempts fail do they report `SD_MOUNT_FAIL` and leave `sd_present = false`.
- **SD/SPI reliability (2.8 and 2.9).** `sd_spi.c` runs at `24 MHz` with `MAX_RETRIES = 100000` and `GPIO_SLEW_RATE_FAST` / `12 mA` on `SCK`/`MOSI`/`CS`. It issues `CMD12` after a `CMD18` error and waits for busy to clear after STOP. Writes and `CTRL_SYNC` time out after 500 ms. `disk_read()` attempts one physical reinitialisation before returning an error. Consecutive failures are counted. A console reset remounts a missing or faulty card safely.
- **SDIO 2.9 and over 33 KB of free heap.** Transfers to `SD:/Dumps/BIOS/` and `SD:/Dumps/MemoryCards/` create directories automatically. `Dumps`, `UPDATE` and `PICOPLAYER` are hidden from the root game list. Core 1’s stack grew to 4 KB. Unneeded unwind tables left RAM. SDIO buffers share the asset cache with mutual exclusion and proper invalidation. All critical sector delivery stays in SRAM with zero flash veneers in the hot loops.
- **Real-time operation and Full Boot (2.9).** A dedicated RAM-only `TIMER_IRQ_0` alarm generates SubQ, handles the 71-minute wrap and avoids Core 0 flash access. RAM routines maintain a stable 5 µs `SCOR` pulse and fast `ModChip` and `DriveMechanics` timing. Full Boot disables and rearms IRQs with finite timeouts, resets the I2S state machine with DMA stopped and changes PWM dividers only after quiescence. Mounting a disc image closes menu files cleanly.

## Choosing one of 16 firmware variants

`PicoStation_Release_2.9_Firmwares.zip` contains 16 `.uf2` files in `PU8/` and `PU18/` plus the optional SD bootloader `bootloaderpicostation.uf2` (`0BSD`).

| Parameter | Options | Selection |
|---|---|---|
| Motherboard | `PU8` / `PU18` | Match the PS1 board (PU-8 or PU-18). |
| Mechacon overclock | Standard / `_OC` | Use `_OC` **only** with the Mechacon clock modification wired to `GPIO 3`. Without that wire use the standard build. |
| Region (`SCEX`) | `SCEA`, `SCEE`, `SCEI`, `Generic` | Match the BIOS. SCEA = NTSC-U (Americas), SCEE = PAL (Europe), SCEI = NTSC-J (Japan). Generic sends all regions if you are unsure. |

> **Why 2.8?** Video playback and switching could disconnect the SD card. The fixes cover missing `CMD12` on `CMD18` errors, Core 1 stack overflow in `DiscImage::load()` and a pause race in the CD-ROM ISR. Automatic recovery and track caching also improved. The project verified these fixes on PU-8 and PU-18 consoles.
>
> **USB and licences.** Since 2.4, `boot2` uses `PICO_FLASH_SPI_CLKDIV=4` for reliable direct USB installation on both boards. Release 2.6 sets `SCEx` to open-drain on PU-18 and push-pull on PU-8 and safely aborts a reset if Core 1 is busy with FatFS during quiescence. Release 2.7 adds cold-start `f_mount` retries and lid-driven `EXTENDED_SD_REMOUNT`. SCEA and SCEE embed `LICENSEA.DAT` and `LICENSEE.DAT` respectively. SCEI and Generic use `LICENSEJ.DAT` for Japanese BIOS compatibility.

## Installing or updating firmware

### 1. USB (BOOTSEL)

1. Unplug the PS1 from the mains.
2. Hold **BOOTSEL** on the Pico while connecting USB to the computer.
3. Release the button. A removable drive named **RPI-RP2** appears.
4. Copy the chosen `.uf2` to **RPI-RP2**, or use `bootloaderpicostation.uf2` for future SD updates.
5. The Pico restarts automatically after flashing.

### 2. Enter the bootloader from PicoMenu

1. Press **SELECT** at the root of PicoMenu to open **Tools**.
2. Choose **System Updater (BOOTSEL)**. The RP2040 enters **RPI-RP2** mode. With USB accessible, you can leave the console closed and skip the physical button.

### 3. Automatic SD update (`SD:/UPDATE/`)

1. Flash `bootloaderpicostation.uf2` **once** via USB (BOOTSEL). It comes with the release and is based on `pico-sdcard-bootloader` under `0BSD`.
2. For each update, copy only the `.uf2` for your model to `SD:/UPDATE/` and turn on the console.
3. The bootloader checks the image, updates the firmware in about two seconds, deletes the `.uf2` from `UPDATE/` and restarts in PicoMenu.

## Wiring, soldering and microSD cards

- Use genuine SanDisk Ultra/Extreme, Samsung EVO/PRO or Kingston Canvas cards. **Format SD** in PicoManager 2.6.1 prepares MBR, 4 MiB alignment, exFAT (default) or FAT32, with 32 KB clusters or 64 KB from 128 GB up.
- Keep wires short, especially `BCLK`, `LRCK`, `DATA`, microSD SPI and `GPIO 3` (`MECHACON_CLK`). Use 28–30 AWG for signals, 24–26 AWG for 3.3V/GND and a solid ground near the board. Use a passive 3.3V reader without a 5V→3.3V regulator or series level shifter.
- **Critical for `_OC`.** Never connect `GPIO 3` to `IC304` pin 14 (`OSC1` on 52-pin chips) until you isolate the original clock (`IC701.68` on PU-18 or crystal `X302` on PU-8). See the [README](../../README.en.md) for the 80-pin exception.

## Building from source

### Requirements

- `cmake >= 3.24` + `ninja`
- `arm-none-eabi-gcc`
- [Raspberry Pi Pico SDK 2.1.1](https://github.com/raspberrypi/pico-sdk)

### Full matrix (16 `.uf2` files)

**Build [PicoMenu](PicoMenu.md) first** to embed the translations. Configure CMake for each combination of `PICOSTATION_MAINBOARD` (`PU8`/`PU18`), `PICOSTATION_OVERCLOCK` (`OFF`/`ON`), `PICOSTATION_SCEX_REGION` (`0`..`3`) and `PICOSTATION_MENU_BIN` (`picostation-menu-scea.bin`, `picostation-menu-scee.bin`, `picostation-menu.bin`). Alternatively run `./tools/build_release_matrix.sh Release_2.9` to generate all 16 files in `releases/Release_2.9/PU8/` and `releases/Release_2.9/PU18/`.

References absent from this revision include `docs/PU-18-SUBREVISIONS.md` (PU-18 subrevisions) and `docs/MOTHERBOARDS-PU8-PU18.md` (PU8/PU18 comparison).

[← Index](README.md) | [PicoMenu →](PicoMenu.md)
