[Português (BR)](../PicoManager.md) · [English](../en/PicoManager.md) · **Nederlands**

# PicoManager — SD-kaarten beheren op de computer

[← Index](README.md) | [PicoPlayer](PicoPlayer.md) | [README](../../README.nl.md)

Met **PicoManager** maak je een microSD-kaart klaar voor **PicoStation**, **PicoMenu** en **PicoPlayer**. Het opensourceprogramma voor Windows, Linux en macOS (Apple Silicon) neemt het converteren en bewerken van binaire bestanden uit handen.

## Download en vereisten

Kies bij [Releases](https://github.com/Schickacka/PicoStation/releases) het pakket voor jouw systeem. Dit zijn versies van upstream. Start voor de nieuwe vertalingen de broncode van deze branch.

| Systeem | Pakket | Instructies |
|---|---|---|
| Windows (64-bits) | `PicoManager-Windows-x64.zip` | Pak het zipbestand uit en start `PicoManager.exe`. De draagbare `--onedir`-versie pakt zichzelf niet uit in `%TEMP%`. Dit beperkt valse meldingen van Windows Defender. |
| Linux (x86_64) | `PicoManager` | Maak het bestand uitvoerbaar en start het met `chmod +x PicoManager && ./PicoManager`. |
| macOS (Apple Silicon) | `PicoManager-macOS-arm64` | Voer `chmod +x PicoManager-macOS-arm64` uit en start het programma in Terminal. Controleer bij een Gatekeeper-melding Systeeminstellingen → Privacy en beveiliging. |

> **Voor audioconversie heb je [FFmpeg](https://ffmpeg.org/download.html) nodig.** Zet `ffmpeg` en `ffprobe` (of de map `bin/` uit het officiële pakket) in `PicoManager/ffmpeg/` naast het programma. Je kunt ze ook via het `PATH` van je systeem beschikbaar maken. Als FFmpeg ontbreekt, toont PicoManager bij het opstarten de officiële link en de exacte map. Spellen, `.cov`-hoezen, `config.ini`, achtergronden en `index.pp` blijven werken.
>
> Linux — `sudo apt install ffmpeg` · macOS — `brew install ffmpeg` · Windows — `winget install Gyan.FFmpeg`

## Tabbladen en hulpmiddelen

### 1. Hoezen

- PicoManager toont automatisch de spellen en mappen op de gekozen kaart en slaat `UPDATE`, `PicoPlayer` en `Dumps` over. Per spel zie je of er een hoes (`.cov`) en een cheatbestand (`.cht`) zijn.
- Kies een afbeelding in `.png`, `.jpg`, `.jpeg`, `.webp` of `.bmp`. PicoManager reduceert het aantal kleuren zorgvuldig en zet de afbeelding om naar het PS1-formaat van `128×128` pixels, 8 bpp met een geïndexeerd BGR555-palet (16.896 bytes).

### 2. PicoPlayer (audio)

Beheer `SD:/PicoPlayer/` met titels, artiesten, albums, formaten, bitrates en `.cov`-hoezen. Importeer `.flac`, `.wav`, `.mp3`, `.ogg`, `.m4a`, `.aac`, `.opus` of `.wma` en kies een profiel.

- **VBR V0** (circa 245 kbps, `LAME -V 0 -q 0`, aanbevolen) klinkt vrijwel als een cd. De kleine bestanden zijn geschikt voor de SRAM-decoder van PicoStation.
- **320 kbps CBR** (`LAME -b 320 -q 0`) gebruikt de hoogste constante MP3-bitrate.
- **16-bits WAV, 44,1 kHz** bewaart PCM zonder verlies in het Red Book-formaat voor audio-cd’s.

Bij 44,1 kHz blijven de samples ongewijzigd tijdens de samplefrequentiestap. Bij 48/96 kHz gebruikt SoXR `precision=28` en driehoekige dither (`triangular_hp`). Ingesloten hoezen (ID3 `APIC` of FLAC Picture) en losse afbeeldingen worden automatisch `.cov`-bestanden van 128×128 pixels en 8 bpp.

**Inhoudsopgave bijwerken (index.pp)** bouwt `SD:/PicoPlayer/index.pp` in minder dan een seconde opnieuw op. De index bevat een hash van de map, de exacte speelduur (Xing/Info/VBRI) en ID3-metadata. Dankzij SHA-256 hoeft elke hoes maar één keer in de index en openen albums sneller op de PS1.

### 3. Instellingen en achtergrond

- **Taal van PicoManager** wijzigt de taal op de computer voor deze sessie. **Taal van PicoMenu** bepaalt de taal van PicoMenu en PicoPlayer op de console. Kies Engels (`lang=0`), Braziliaans-Portugees (`lang=8`) of Nederlands (`lang=11`) en sla `config.ini` op de kaart op. PicoMenu ondersteunt ook Duits, Spaans, Frans en Italiaans.
- Pas de kleuren van PicoMenu aan (`background`, `frame`, `filelist`, `cursor`, `text`). De sleutels `theme`, `opt_overclock`, `opt_edc`, `opt_bootsector`, `save_target`, `rev` en `crc32` blijven tot op de bit compatibel met PicoMenu 2.8 en oudere configuraties.
- Versie 2.6.1 voegt feestdagen toe (`snow=0|1|2` voor Uit, Kerst of Nieuwjaar), houdt `latest=` (zoals `latest=2.9`) buiten de CRC32-berekening en slaat `/Dumps/` over bij het zoeken naar spellen en images. Ook de opslaglocatie, de westerse en Aziatische knopindeling en de synchronisatie van de themakeuze zijn hersteld.
- Kies lijststijl 0 met hoezen of 1 voor de volle breedte, stel de wachttijd voor de `screensaver` in en wijs Openen en Terug toe. Zet met één klik een afbeelding om naar `SD:/background.raw` (320×240, 8 bpp, 77.312 bytes) en schakel `wallpaper = 1` in.

### 4. SD formatteren

De knop met het schild bovenaan toont alleen verwisselbare SD-kaarten en USB-stations. Interne schijven en systeemschijven zijn uitgesloten. **Formatteren wist alle gegevens.** Pas bij bevestiging zijn beheerdersrechten nodig. De aanbevolen indeling gebruikt MBR (DOS), uitlijning op 4 MiB (sector `8192`) en standaard exFAT of naar keuze FAT32 LBA. De clusters zijn 32 KB, of 64 KB vanaf 128 GB. Ook op Windows kun je hiermee FAT32 boven 32 GB gebruiken. Linux controleert bij exFAT of `exfatprogs` aanwezig is.

## Starten vanuit de Python-broncode

```sh
cd picomanager
python3 -m venv .venv
source .venv/bin/activate   # Windows: .venv\Scripts\activate
pip install -r requirements.txt
python app.py
```

[← PicoPlayer & SoundScope](PicoPlayer.md) | [Index](README.md) | [README](../../README.nl.md)
