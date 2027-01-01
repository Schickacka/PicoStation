[Português (BR)](../PicoMenu.md) · **English** · [Nederlands](../nl/PicoMenu.md)

# PicoMenu — Open-source PlayStation 1 menu

[← Index](README.md) | [Firmware](PicoStation-Firmware.md) | [PicoPlayer →](PicoPlayer.md)

**PicoMenu** starts as soon as you power on the console. It is embedded in PicoStation firmware and written in C/MIPS using `ps1-bare-metal` with a double-buffered `320×240p` display. Choose games, manage cheats, change per-game settings or open PicoPlayer.

**Change language** from the root with **△ → Language → English → Save**. The first row shows the language in its own spelling. In Portuguese, look for **Idioma** and **Salvar**. PicoPlayer follows this setting for English, Dutch and Brazilian Portuguese. Other menu languages keep the original Portuguese player.

## Main screen controls

| Button | Action |
|---|---|
| ↑ / ↓ | Move through the list. Hold to repeat. |
| ← / → or L1 / R1 | Previous or next page |
| L2 / R2 | Jump to the previous or next letter. A badge shows the current letter. |
| ✕ (Open) | Open a folder or the options for the selected `.cue` file |
| ○ (Back) | Return to the parent folder |
| □ | Open PicoPlayer from the root with an SD card inserted |
| △ | Open Settings from the root |
| SELECT | Open Tools from the root |

> Swap or remap Open (`actopen`) and Back (`actback`) in `config.ini` or **PicoManager**.

## Game options

Choose a `.cue` file to see these options.

1. **Fast Boot** mounts the game, reads `SYSTEM.CNF`, sends the GameID to the virtual memory card and runs the executable directly through the BIOS kernel, skipping the console restart.
2. **Full Boot** (Regular Boot) mounts the game, sends the GameID and restarts through the entire BIOS sequence, including both Sony and PlayStation logos. Use it for special protection or custom boot screens.
3. **Cheats** loads the game’s `.cht` file and displays an interactive list of GameShark codes.
4. **PicoPlayer Media** mounts the selected `.cue` image without restarting. PicoPlayer 2.4 opens in video mode to play FMV/MDEC streams from the disc.
5. **Overclock** toggles the Mechacon overclock for this boot. Known incompatible games automatically run without it.
6. **EDC correction** toggles real-time EDC/ECC regeneration.
7. **Bootsector fix** patches the licence/logo sectors (LBA `0..11`) so translated games and games from other regions can boot, including on Japanese `SCEI` BIOS systems.

## Tools (SELECT, PicoMenu 2.8)

Press **SELECT** at the root for the central Tools window.

1. **Memory Card Manager** (`pm_mcman.c` + `pm_mcbackup.c`)
   - The BIOS-style view shows slots 1 and 2, icons, titles and used/free blocks. Insertion and removal are detected automatically. Removing a card immediately clears its slot.
   - Multi-block copies find `N` free destination blocks and remap the chain as the BIOS does (`0x51`/`0x52`/`0x53` and XOR checksum), preserving existing saves.
   - Mark multiple saves with **□** for batch copies and atomic moves. Switch slots with **←/→** and scroll quickly with **L1/R1**.
   - The active slot’s actions include backing up, restoring and deleting `.mcr` files in `SD:/Dumps/MemoryCards/`. Directory integrity is checked before writing. Data is written first, then the directory.
   - Formatting rewrites all of block 0, including the `'MC'` header, free entries, Broken Sector List (frames `16..35`) and backup header (frame `63`).
   - **Mount Game (△)** browses the SD card (`[D] ..` goes up a directory, symmetric 5 px arrows). Send the Game ID of any `.cue` to OWMC, MemCard PRO or SD2PSX. The fixed first option, **PicoStation Memory Card**, restores `PICO-00001`.
   - Includes screensaver and seasonal effects, all seven menu languages and adjusted PSone theme contrast.

2. **Controller Diagnostics** (`pm_padtest.c`) uses a BIOS-style layout and stable `SIO0` reads for original Sony controllers and wireless adapters (8BitDo, BlueRetro). Test the D-pad, face buttons, L1/L2/R1/R2, Start/Select, L3/R3, both sticks (X/Y, min/max, drift), Digital/Analog switching and each rumble motor separately, even in digital mode. The screensaver and seasonal effects work here too.
3. **Video Test 240p/256p** (`pm_vidtest.c`) detects NTSC/PAL and displays full-screen calibration patterns for grid/overscan, SMPTE colour bars, greyscale/PLUGE, checkerboard/sharpness and drop shadow/scrolling. A legend shows all active buttons for each pattern.
4. **SPU Audio Test** (`pm_sputest.c`) offers five independent tests for L/R balance, sine tone, frequency sweep, white noise and eight-voice ADSR. It highlights and describes the active test and mutes audio cleanly on exit.
5. **CD-ROM Benchmark** (`pm_cdbench.c`) measures sustained 1× and 2× streaming and short/long seek times. It checks integrity against reference values calibrated on real PU-8 and PU-18 boards.
6. **BIOS Dumper** (`pm_biosdump.c`) copies the entire 512 KB BIOS to `SD:/Dumps/BIOS/` and shows the version, region and CRC32. Requires firmware 2.9 or later.
7. **System Information** (`pm_sysinfo.c`) shows PS1 diagnostics (BIOS, date, model, CRC32, GPU, Mechacon, RAM/VRAM), live RP2040 telemetry (version 2.9, board, overclock, SCEX, clock in MHz, temperature in °C, SD usage) and `Menu 2.8 / Player 2.4`. Press ○ to return.
8. **System Updater (BOOTSEL)** enters USB bootloader mode (`RPI-RP2`) without opening the console.
9. **Credits** lists contributors and licences for PicoStation 2.9, PicoMenu 2.8 and PicoPlayer 2.4. Press ○ to return.

### Screensaver (DVD bounce)

After the configured idle time (60 seconds by default), the screen turns black (`RGB 0,0,0`) and a coloured PlayStation logo bounces off the edges. Any button immediately wakes the menu. Adjust the delay or disable it (`screensaver = 0`) in `config.ini` or PicoManager.

## Cheats (`.cht` / GameShark)

Put a `.cht` file beside the matching `.cue` using the same base name, e.g. `Meu Jogo.cht`. **All switches start off**, as in the emulator, so alternative blocks cannot overwrite each other every VBlank. Autostart with a saved mask restores the last selection.

- **↑/↓** selects a code. **←/→** turns that code off/on. **L2/R2** turns all codes off/on.
- **✕** starts the game with enabled codes installed in the GameShark VBlank hook. **○** closes the menu.

## Covers, wallpaper and configuration

### Game covers (`.cov`)

Indexed **128×128, 8 bpp** (512 B BGR555 palette + 16,384 B pixels = 16,896 B). Place `Meu Jogo.cov` next to the `Meu Jogo/` folder or inside it using the `.cue` base name. PicoManager converts `.png`/`.jpg`/`.webp` to `.cov` automatically.

### Wallpaper (`SD:/background.raw`)

Indexed **320×240, 8 bpp** (512 B palette + 76,800 B pixels = 77,312 B). Set `wallpaper = 1` in `SD:/config.ini` or use PicoManager’s Settings tab.

### `SD:/config.ini`

```ini
background     = 080828
frame          = 3141C5
filelist       = 222662
cursor         = 4C5EF0
text           = FFFFFF
style          = 0        ; 0 = list + cover on right | 1 = list only
wallpaper      = 0        ; 0 = theme | 1 = SD:/background.raw
actopen        = 14       ; Open button bit (14 = X, 13 = O)
actback        = 13       ; Back button bit (13 = O, 14 = X)
lang           = 8        ; 0=EN, 1=DE, 2=ES, 3=FR, 5=IT, 8=PT-BR, 11=NL
screensaver    = 60       ; seconds (0 = off)
theme          = 0        ; 0 = PlayStation | 1 = PSone | 2 = Midnight/OLED | 3 = Custom
opt_overclock  = 1        ; global overclock default (1 = ON, 0 = OFF)
opt_edc        = 1        ; global EDC correction default
opt_bootsector = 0        ; global boot sector fix (on by default for SCEI BIOS)
snow           = 2        ; 0 = off | 1 = Christmas (snow + hat) | 2 = New Year (fireworks)
latest         = 2.9      ; outside CRC32, sets default event once per update
save_target    = 0        ; 0 = SD (config.ini) | 1 = Memory Card (Slot 1)
```

## Accessory compatibility

- **OpenWirelessMC (OWMC), MemCard PRO, SD2PSX** receive the GameID (`0x81 0x21`) on ports 1 and 2 before launch to switch virtual memory card channels automatically.
- **BlueRetro and wireless controllers.** `SIO0` polling waits for GPU DMA to finish (`waitForDMADone()` + `waitForGP0Ready()`) to prevent bus noise and phantom vibration in menus.

## Building PicoMenu

Use `mipsel-none-elf-gcc`, `cmake`, `ninja` and `mkpsxiso`. Activate a Python environment with the dependencies in `ps1-bare-metal/tools/requirements.txt`. The last command replaces the local prebuilt menu. Alternatively, point `PICOSTATION_MENU_BIN` at the desired regional build, e.g. `picomenu/build/picostation-menu-scee.bin`.

```sh
cd picomenu
cmake -B build -G Ninja
cmake --build build
cp build/picostation-menu.bin ./picostation-menu.bin
```

## Settings (△) and memory card saves (PicoMenu 2.8)

**Hot swap.** Open the lid (`Pin::DOOR`) with the console on. Wait for the message confirming safe unmount before swapping the microSD. Closing the lid retries the mount with increasing delays. PicoMenu waits for the new `"LST1"` listing. Without a card it shows **No SD Card**, hides and disables □ PicoPlayer, updates telemetry and disables wallpaper until the card returns. The player browser prompts you to insert a card and close the lid.

Press **△** at the root. The two columns show the setting and value. **←/→** changes the value. Theme-coloured arrows indicate available directions and disappear for a single option. A prompt protects unsaved changes. The screensaver also works over this window.

- **Theme** — PlayStation (blue PU-20 rings), PSone (fixed PM-41 grey, square grid and high-contrast cursor), Midnight/OLED or Custom. **PicoPlayer Theme** — PlayStation or PSone.
- **Seasonal events** — Off (`snow=0`), Christmas (`snow=1`, two layers of snow behind dialogs and a Santa hat on the PicoStation logo) or New Year (`snow=2`, fireworks behind the menu). The first boot after updating to 2.9 enables New Year once and saves `latest=2.9` outside CRC32. Later manual choices persist.
- **List Style** — List + Cover or List Only. **Wallpaper** appears only if `SD:/background.raw` exists.
- **Screensaver** — Off (0), 30, 60, 120 or 300 s. **Autostart** — Disabled, 3, 5 or 10 s. Restores Fast Boot, Full Boot or Cheats from the last session.
- **Confirm/Back** — Western (X/O) or Eastern (O/X). **Launch defaults** — Overclock (hidden on stock builds without `_OC`), EDC correction and Bootsector fix. Per-game overrides apply to one boot only.
- **Save Location** — SD (config.ini, default, instant boot) or Memory Card (Slot 1). Without SD only slot 1 is selectable, with no arrows. The menu rejects `.ini` writes without reporting false success and reports a missing memory card.

### Storage and startup details

- **Leaving PicoPlayer.** `PP_EXIT` clears the sector cache. The directory loader checks `"LST1"` pages for duplicates, preventing repeated pages and false empty-folder messages before multitrack games mount.
- **Virtual card `PICO-00001` and physical save `BIPICO-00001`.** Startup sends `sendGameID("PICO-00001")` in under 2 ms, letting PSXMemCard, SD2PSX, MemCard PRO and OWMC mount in the background. SD saves skip card reads at boot. Slot 1 or startup without SD loads and saves a valid one-block PS1 save (8 KB, `PicoStation Config`) with a 16×16 colour Raspberry icon, full title `Configurações do PicoStation` and CRC32 verification.
- **Atomic writes to `SD:/config.ini`.** `EXTENDED_SAVE_CFG` has Core 1 write `config.tmp`, call `f_sync()`, verify and rename it atomically to `config.ini`. `rev`, `crc32`, `snow` and `latest` match PicoManager 2.6.1.
- **Fast Boot and Full Boot (2.7/2.8).** Fast Boot waits for drive stop confirmation, clears CD-ROM IRQs, mutes SPU and resets timers before starting the game. In 2.8 Full Boot waits with a safe timeout for `INT3` + `INT2` from `CDROM_CMD_STOP` before `PICO_EXT_HARD_RESET`. Soft reset fallback mutes SPU and resets timers. The overclock exception list checks the actual game path.
- **ISO9660 and memory.** Root directory reads cover up to 16 sectors and tolerate case differences, spaces and `;1`, as does `SYSTEM.CNF` handling. `_heapLimit` is `0x801F4000`, leaving 48 KB of stack protection up to `$sp`.
- **Display fixes.** Opaque wallpaper rendering flushes the right texture strip. Snow leaves no trails or build-up. The System Information title is white and legible in the PSone theme.

[← Firmware](PicoStation-Firmware.md) | [Index](README.md) | [PicoPlayer & SoundScope →](PicoPlayer.md)
