[Português (BR)](../PicoPlayer.md) · **English** · [Nederlands](../nl/PicoPlayer.md)

# PicoPlayer & SoundScope — PS1 audio and FMV/MDEC video

[← Index](README.md) | [PicoMenu](PicoMenu.md) | [PicoManager →](PicoManager.md)

**PicoPlayer** runs natively within PicoStation and PicoMenu. Its `640×480i` interface takes its design from Sony’s PU-20 BIOS CD player. Choose the dark **PlayStation** theme or the fixed light **PSone** theme (PM-41). Play MP3/WAV from microSD, use SoundScope’s 24 audio-reactive, BIOS-style patterns or watch hardware-decoded FMV/MDEC video from `.cue`/`.bin` images in picture-in-picture (PiP) or full screen. PicoPlayer uses the language selected in PicoMenu.

## Playback and formats

Press **□** at the root of PicoMenu. The RP2040 reads **`SD:/PicoPlayer/`** and mounts a virtual Red Book audio CD. It decodes tracks in real time and sends 16-bit 44.1 kHz PCM over I2S directly to the PS1 SPU and DAC.

| Format | Support |
|---|---|
| MP3 (`.mp3`) | MPEG-1 Layer III stereo/mono, CBR and VBR up to 320 kbps including LAME VBR V0. Native 44.1 kHz and automatic resampling for 48/32/22.05 kHz. Optimised `libhelix-mp3` runs in RP2040 SRAM with a 16 KB alternating-sector buffer to prevent stutter. |
| WAV (`.wav`) | Uncompressed 16-bit 44.1 kHz PCM, stereo or mono, lossless CD quality. |
| Metadata | ID3v2.3/2.4 (`TIT2`, `TPE1`, `TALB`) and ID3v1. Bit rate and sample rate appear on screen. |
| Artwork (`.cov`) | 128×128, 8 bpp (16,896 B). Use one per track (`Musica.cov`) or one per folder (`cover.cov`). |

## Faster loading with `index.pp` and shared artwork

- [PicoManager](PicoManager.md) automatically builds a precomputed table of contents in `SD:/PicoPlayer/index.pp` when organising `SD:/PicoPlayer/`. At startup the firmware checks the folder hash in about 5 ms and loads all tracks, durations and ID3 tags in under 20 ms without opening each file.
- Identical SHA-256 artwork hashes share one `artGroup`. Each unique cover transfers once, so a 13-track album may need only one or two transfers instead of 13. For manually copied files the RP2040 scans the card automatically.

## Player controls (640×480i)

| Button | Action |
|---|---|
| D-pad (↑ ↓ ← →) | Move between the music list, playback controls on the left and mode buttons at the bottom |
| ✕ | Play the selected track or activate the focused button |
| START | Play/pause |
| L1 / R1 | Previous/next page in the grid, previous/next track elsewhere. In the menu, transport, keypad and visualiser, L1 first restarts the current track. Press it again within one second for the previous track. |
| L2 / R2 | Back/forward 5 s. Hold to repeat. |
| □ | Open the track number keypad |
| △ | Open the media browser |
| SELECT | Open SoundScope full screen |
| ○ or EXIT | Return to PicoMenu |

### Bottom panel

- **CONTINUE** plays tracks in order.
- **SHUFFLE** plays each track once per cycle. Skip forwards or backwards through the shuffled order.
- **PROGRAM** builds a custom queue.
- **REPEAT** cycles through off, REPEAT ONE and REPEAT ALL.
- **TIME** switches between elapsed time, TRACK LEFT and DISC LEFT.
- **EXIT** fades the label to black, unmounts the virtual audio CD and returns to PicoMenu.

## Video mode (hardware FMV/MDEC)

PicoPlayer 2.4 plays videos on the PS1 MDEC, GPU and SPU without prior conversion on a computer. Together with the SD/SPI fixes in firmware 2.8+, version 2.4 resolved a race when pausing or switching streams. It remains compatible with firmware 2.9 and PicoMenu 2.8.

### Opening videos

- In PicoMenu choose a `.cue` and **PicoPlayer Media**. The image mounts without restarting and the video list opens.
- In the player’s music view, **△** lets you browse SD for a `.cue` or unmount the current image to return to music.

### Formats, containers and audio

| Layer | Support |
|---|---|
| Scanner | Iterative ISO9660 scan (full 2,340 B sector, handles Form 2 sectors and directory loops), `.HOG` and `ZMOVIE.STR` containers. Automatic raw-disc scan with progress bar if no ISO9660 index exists. |
| MDEC video | STR/MDEC BS v1–v3 with automatic 1×/2× speed detection, `+0x28` camera prefix, `SMJ\x01` (2,040 B/sector), Polyphony IKI (`0x0160 / "IS"`) with software GT-ZIP LZSS decompression, safe unaligned byte reads and exact cropping to visible height (`rawH`). |
| VLC + MDEC | CPU VLC steps overlap MDEC `DMA1` slices and GPU uploads in full screen (≤320 px at 24 bits, >320 px scaled at 16 bits) and PiP (16 bits). |
| Hardware audio | Native XA-ADPCM via CD-ROM/SPU. Stereo 44.1 kHz AKAO SPU-ADPCM uses a DMA4 ring buffer and `IRQ_SPU` (voices 22/23). Deferring `DMA3` outside `DMA1`, dedicated `DMA_DPCR` priority and draining the 64-byte SPU FIFO between L/R channels prevent clicks. |
| Display | 16-bit PiP uses 40 columns (320 KiB, automatic fallback to 20), synchronised after VBlank with even-field updates in 640×480i to prevent stripes. Tear-free full screen (320×240p 24-bit / 512×240p 16-bit) and clean SoundScope transitions. |

### Video features and controls

- The MIN:SEC timer runs at exactly 1.000× using hardware VBlank (`g_vblankCounter`). Pause and resume on the exact frame via `GETLOC_P`. Full-screen status appears for three seconds. The next video starts automatically. △ asks **UNMOUNT IMAGE?**
- Video hides the VU meter, outline and labels. The double-buffered screensaver works on music and video grids, never during playing or paused video. Mounting sends the GameID from `SYSTEM.CNF` to the memory card. Exit or unmount restores `PICO-00001`.
- Opening the lid during music, PiP, full-screen video or the screensaver stops playback, safely unmounts the image and card and returns to the PicoMenu lid warning. Swap the card with the console on, then close the lid to remount automatically.
- Without a card the browser displays **NO SD CARD. INSERT AN SD CARD AND CLOSE THE LID**. The catalogue stays empty until insertion. The internal `No SD Card` entry cannot be opened as a folder.

| Button | PiP (640×480i) | Full screen (240p/256p) |
|---|---|---|
| ↑ / ↓ | Browse videos | — |
| ✕ | Play the selected video | Play/pause |
| SELECT | Full screen | Back to PiP |
| START | Frame-accurate play/pause | Frame-accurate play/pause |
| L1 / R1 | Previous/next page | Previous/next video |
| △ | Confirm unmount to change source | — |
| ○ | Stop or return to PicoMenu | Back to PiP |

## SoundScope — 24 real-time visualisations

Press **SELECT** during playback. SoundScope reads the SPU CD-Left/CD-Right capture buffers directly, aligned to the active half with safe timeouts. It computes a 24-band spectrum at 60 FPS in 320×240p NTSC or 320×256p PAL using two non-overlapping buffers at `(0,0)` and `(320,0)`.

Version 2.4 follows PS1 GPU feedback behaviour (`GP0(02h)` FillRect, `GP0(01h)` cache flush, `GP0(E2h)`/`GP0(E6h)` reset, slicing without UV wrap). Exact trigonometric tables and waiting for a fresh VBlank edge prevent horizontal tearing even on patterns 12 and 24. SELECT restores 640×480i cleanly.

### SoundScope controls

| Button | Action |
|---|---|
| ← / → | Previous or next of 24 patterns |
| Hold △ | Hold the trails. Release to fade them out. |
| ↑ / ↓ | Shorten or lengthen the audio sampling interval (setting 0–8) |
| Hold ✕ + ↑ / ↓ | Gradually increase or decrease `scopeParamA` |
| ○ | Trigger a brief sequence of random patterns |
| Hold □ | Cycle the hue continuously |
| L1 / R1 | Previous/next track |
| L2 / R2 | Back/forward 5 s |
| START | Play/pause |
| SELECT | Return to PicoPlayer |

> The controls above follow `picoplayer.c` in this branch. The original guide also lists △ for pattern selection, a 1–8 range, five palettes on ○ (Fire/Spectrum, Ice/Cyan, Neon/Magenta, Emerald, Gold/Solar) and four trail levels on □ (off, short, medium, long). That layout differs from the current code.

[← PicoMenu](PicoMenu.md) | [Index](README.md) | [PicoManager →](PicoManager.md)
