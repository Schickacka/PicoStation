[Português (BR)](../PicoManager.md) · **English** · [Nederlands](../nl/PicoManager.md)

# PicoManager — SD card manager for desktop computers

[← Index](README.md) | [PicoPlayer](PicoPlayer.md) | [README](../../README.en.md)

**PicoManager** is an open-source application for Windows, Linux and macOS (Apple Silicon). Prepare and organise a microSD card for **PicoStation**, **PicoMenu** and **PicoPlayer** without manually converting files or editing binary formats.

## Download and requirements

Choose the package for your system under [Releases](https://github.com/Schickacka/PicoStation/releases). These are upstream builds. Run this branch from source for the new translations.

| System | Package | Instructions |
|---|---|---|
| Windows (64-bit) | `PicoManager-Windows-x64.zip` | Extract the zip and run `PicoManager.exe`. The portable `--onedir` build avoids self-extraction into `%TEMP%` to reduce false positives in Windows Defender. |
| Linux (x86_64) | `PicoManager` | Make it executable and run `chmod +x PicoManager && ./PicoManager`. |
| macOS (Apple Silicon) | `PicoManager-macOS-arm64` | Run `chmod +x PicoManager-macOS-arm64` and start it in Terminal. If Gatekeeper warns you, check System Settings → Privacy & Security. |

> **Audio conversion requires [FFmpeg](https://ffmpeg.org/download.html).** Put `ffmpeg` and `ffprobe` (or the official package’s `bin/` directory) in `PicoManager/ffmpeg/` beside the executable. Alternatively, install them on your system `PATH`. At startup, a warning gives the official link and exact directory if FFmpeg is missing. Games, `.cov` covers, `config.ini`, wallpaper and `index.pp` still work.
>
> Linux — `sudo apt install ffmpeg` · macOS — `brew install ffmpeg` · Windows — `winget install Gyan.FFmpeg`

## Tabs and tools

### 1. Covers

- Lists games and folders automatically on the selected card, skipping `UPDATE`, `PicoPlayer` and `Dumps`. Each game shows its cover (`.cov`) and cheat file (`.cht`) status.
- Choose a `.png`, `.jpg`, `.jpeg`, `.webp` or `.bmp` image. High-quality quantisation converts it to the exact PS1 format, indexed `128×128` at 8 bpp with a BGR555 palette (16,896 bytes).

### 2. PicoPlayer (audio)

Manage `SD:/PicoPlayer/` with track titles, artists, albums, formats, bit rates and `.cov` artwork. Import `.flac`, `.wav`, `.mp3`, `.ogg`, `.m4a`, `.aac`, `.opus` or `.wma` files and choose a profile.

- **VBR V0** (~245 kbps, `LAME -V 0 -q 0`, recommended) gives near-CD quality in compact files suited to PicoStation’s SRAM decoder.
- **320 kbps CBR** (`LAME -b 320 -q 0`) uses the highest constant MP3 bit rate.
- **16-bit WAV, 44.1 kHz** stores lossless PCM in Red Book audio CD format.

44.1 kHz input passes through the sample-rate stage bit for bit. For 48/96 kHz input, SoXR uses `precision=28` and triangular dither (`triangular_hp`). Embedded covers (ID3 `APIC` or FLAC Picture) and external artwork become 128×128 8 bpp `.cov` files automatically.

**Build/Update TOC (index.pp)** rebuilds `SD:/PicoPlayer/index.pp` in under a second. It stores a folder hash, exact durations (Xing/Info/VBRI) and ID3 metadata. SHA-256 deduplication stores identical covers once so albums open faster on the PS1.

### 3. Settings and wallpaper

- **PicoManager Language** changes the desktop interface for this session. **PicoMenu Language** sets the console language for PicoMenu and PicoPlayer. Choose English (`lang=0`), Brazilian Portuguese (`lang=8`) or Dutch (`lang=11`) and save `config.ini` to the card. PicoMenu also supports German, Spanish, French and Italian.
- Edit the PicoMenu colours (`background`, `frame`, `filelist`, `cursor`, `text`). The keys `theme`, `opt_overclock`, `opt_edc`, `opt_bootsector`, `save_target`, `rev` and `crc32` stay bit-for-bit compatible with PicoMenu 2.8 and older configurations.
- Version 2.6.1 adds seasonal events (`snow=0|1|2` for Off, Christmas or New Year), keeps `latest=` (e.g. `latest=2.9`) outside the canonical CRC32 body, skips `/Dumps/` in game and image scans, and fixes the save location, Western/Asian layout and theme selector synchronisation.
- Select list style 0 with covers or 1 for full width, set the `screensaver` delay and remap Open/Back. Convert an image to `SD:/background.raw` (320×240, 8 bpp, 77,312 bytes) and enable `wallpaper = 1` in one click.

### 4. Format SD

The shield button in the top bar lists removable SD/USB devices only. Internal and system disks are excluded. **Formatting erases all data.** Administrator rights are requested when you confirm. The recommended layout uses MBR (DOS), 4 MiB alignment (sector `8192`) and exFAT by default or FAT32 LBA. Clusters are 32 KB, or 64 KB for cards of 128 GB or larger. Windows supports FAT32 above 32 GB here. Linux checks for `exfatprogs` when you choose exFAT.

## Run from Python source

```sh
cd picomanager
python3 -m venv .venv
source .venv/bin/activate   # Windows: .venv\Scripts\activate
pip install -r requirements.txt
python app.py
```

[← PicoPlayer & SoundScope](PicoPlayer.md) | [Index](README.md) | [README](../../README.en.md)
