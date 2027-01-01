[Português (BR)](../README.md) · **English** · [Nederlands](../nl/README.md)

# PicoStation — Documentation

Choose a guide for your component or consult the [feature catalogue](PROJECT_FEATURES.md).

| Component | Guide contents |
|---|---|
| [**PicoStation Firmware**](PicoStation-Firmware.md) | RP2040 cores 0/1 and PIO, hardware/SD telemetry, SDIO 2.9 (`/Dumps/`), lid-driven SD swap (`Pin::DOOR` + `EXTENDED_SD_REMOUNT`), SPI/SD fixes (`CMD12` after `CMD18` errors, 24 MHz, write timeout), 4 KB Core 1 stack, >33 KB heap, RAM and Full Boot stability, 16 `.uf2` variants and compilation |
| [**PicoMenu**](PicoMenu.md) | PS1 controls, L2/R2 letter jumps, Tools (SELECT) with memory card backups, restore and delete on SD, controller diagnostics, 240p/256p video, SPU audio, CD-ROM benchmark, BIOS dump, system information, BOOTSEL updater and credits. Settings (△), seasonal effects (`snow=0\|1\|2` + `latest=2.9`), seven languages, cheats (`.cht`) and screensaver |
| [**PicoPlayer & SoundScope**](PicoPlayer.md) | Native PU-20 style 640×480i player (PlayStation/PSone), MP3/WAV in `SD:/PicoPlayer/` with `index.pp`, hardware FMV/MDEC in PiP or full screen, stable video switching, safe lid interruption and 24 BIOS-style visualisations in 320×240p/320×256p without tearing |
| [**PicoManager**](PicoManager.md) | Desktop 2.6.1 for Windows, Linux and macOS. Format SD (exFAT default or FAT32), games/covers (skips `Dumps/`), audio import and conversion (VBR V0, 320k CBR, WAV), `index.pp`, seasonal effects (`snow=0\|1\|2`) and preserving `latest=` in `config.ini` |
| [**VirtualPicoStation**](https://github.com/Schickacka/VirtualPicoStation) | Companion repository with HLE emulation of the PicoStation ODE protocol integrated into PCSX-Redux for Windows testing |

## Hardware

- [A · Architecture and revisions](hardware/DOC_A_ARQUITETURA_GERAL.md)
- [B · Components and pinouts](hardware/DOC_B_INVENTARIO_COMPONENTES.md)
- [C · Wiring and solder points](hardware/DOC_C_MAPA_ELETRICO_PONTOS_SOLDA.md)
- [D · Protocols and timing](hardware/DOC_D_PROTOCOLOS_E_TEMPORIZACAO.md)
- [E · Reverse engineering](hardware/DOC_E_PROJETOS_ENGENHARIA_REVERSA.md)
- [F · PicoStation architecture](hardware/DOC_F_ARQUITETURA_PICOSTATION.md)
- [G · Open questions and bench checks](hardware/DOC_G_LACUNAS_TECNICAS_BANCADA.md)

The original index also references five files missing from this revision. Their intended scope is listed here for reference.

| File | Subject |
|---|---|
| `PS1_NOTAS_DESENVOLVIMENTO.md` | Actual VRAM layout, GPU/DMA/MDEC/CD/polling rules, timing budgets and pre-change checklist supplementing document D |
| `RP2040-PS1-EXPANSION.md` | RP2040 capabilities, PicoStation, usability, ODE PU7..PM41(2), PU8+PU18 |
| `PU-8-SUBREVISIONS.md` | 1-658-467-11..-42, EARLY/LATE, X302, IC304, CXD8514Q/CXD8561Q, PU8, `_OC` |
| `PU-18-SUBREVISIONS.md` | 1-664-537-11..-82, differences, DRAM, IC304/701, PU-8 + PU-18, `_OC`, PicoStation |
| `MOTHERBOARDS-PU8-PU18.md` | PU8/PU18 comparison, subrevisions, pinout, FFC20 |

## Recommended microSD layout

```text
SD:/
├── config.ini              # PicoMenu appearance, language, buttons, snow and latest
├── background.raw          # Optional 320x240 8bpp wallpaper from PicoManager
├── Dumps/                  # Created by firmware 2.9, hidden from the game list
│   ├── BIOS/               # PS1 BIOS dumps (512 KB, BIOS Dumper)
│   └── MemoryCards/        # .mcr backups (back up, restore, delete)
├── PicoPlayer/             # PicoPlayer music library
│   ├── index.pp            # Optional precomputed TOC with shared covers from PicoManager
│   ├── cover.cov           # Optional folder cover (128x128, 8 bpp)
│   ├── 01. Musica.mp3      # MP3 (CBR/VBR up to 320 kbps) or WAV (16-bit, 44.1 kHz)
│   └── 01. Musica.cov      # Optional track cover (128x128, 8 bpp)
└── Jogos/
    └── Meu Jogo/
        ├── Meu Jogo.cue    # Game cue sheet
        ├── Meu Jogo.bin    # Data/audio tracks (multitrack CDDA supported)
        ├── Meu Jogo.cov    # Optional 128x128 8bpp cover, also accepted in parent folder
        ├── Meu Jogo.cht    # Optional GameShark codes
        └── Meu Jogo.sbi    # Optional PAL LibCrypt subchannel data (.sbi / .lsd)
```

[← README](../../README.en.md) · [PicoMenu loader](../../picomenu/Readme.md) · [Build tools](../../tools/README.en.md)
