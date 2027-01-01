[Português (BR)](../PicoPlayer.md) · [English](../en/PicoPlayer.md) · **Nederlands**

# PicoPlayer en SoundScope — Audio en FMV/MDEC-video op de PS1

[← Index](README.md) | [PicoMenu](PicoMenu.md) | [PicoManager →](PicoManager.md)

**PicoPlayer** draait rechtstreeks op de PS1 als onderdeel van PicoStation en PicoMenu. De interface van `640×480i` is gebaseerd op de cd-speler van Sony’s PU-20-BIOS. Kies het donkere thema **PlayStation** of het vaste lichte **PSone**-thema (PM-41). Speel MP3/WAV af vanaf microSD, bekijk de 24 muziekgestuurde SoundScope-patronen in BIOS-stijl of speel FMV/MDEC-video uit `.cue`/`.bin`-images via de hardware af in een klein venster (PiP) of op het volledige scherm. PicoPlayer volgt de taalkeuze in PicoMenu.

## Afspelen en bestandsformaten

Druk in de hoofdmap van PicoMenu op **□**. De RP2040 leest **`SD:/PicoPlayer/`** en koppelt een virtuele Red Book-audio-cd. Hij decodeert de tracks in realtime en stuurt 16-bits PCM van 44,1 kHz via I2S rechtstreeks naar de SPU en DAC van de PS1.

| Formaat | Ondersteuning |
|---|---|
| MP3 (`.mp3`) | MPEG-1 Layer III stereo/mono, CBR en VBR tot 320 kbps inclusief LAME VBR V0. Rechtstreeks op 44,1 kHz en automatische resampling bij 48/32/22,05 kHz. De geoptimaliseerde `libhelix-mp3` draait in het SRAM van de RP2040 met een buffer van 16 KB in afwisselende sectoren tegen haperingen. |
| WAV (`.wav`) | Ongecomprimeerde 16-bits PCM op 44,1 kHz, stereo of mono, zonder kwaliteitsverlies. |
| Metadata | ID3v2.3/2.4 (`TIT2`, `TPE1`, `TALB`) en ID3v1. Het scherm toont ook de bitrate en samplefrequentie. |
| Albumhoes (`.cov`) | 128×128, 8 bpp (16.896 B). Gebruik een hoes per track (`Musica.cov`) of per map (`cover.cov`). |

## Sneller laden met `index.pp` en gedeelde hoezen

- [PicoManager](PicoManager.md) maakt automatisch een inhoudsopgave in `SD:/PicoPlayer/index.pp` bij het ordenen van `SD:/PicoPlayer/`. Bij het starten controleert de firmware de maphash in circa 5 ms en laadt alle tracks, speeltijden en ID3-tags in minder dan 20 ms zonder elk bestand te openen.
- Hoezen met dezelfde SHA-256-hash delen één `artGroup`. Iedere unieke hoes gaat maar één keer naar de PS1. Voor een album met 13 tracks zijn zo vaak maar één of twee overdrachten nodig. Kopieer je de bestanden zelf, dan scant de RP2040 de kaart automatisch.

## Bediening (640×480i)

| Knop | Functie |
|---|---|
| D-pad (↑ ↓ ← →) | Wissel tussen de muzieklijst, de afspeelknoppen links en de modusknoppen onderaan |
| ✕ | Speel de gekozen track af of activeer de geselecteerde knop |
| START | Afspelen/pauzeren |
| L1 / R1 | Vorige/volgende pagina in het raster, elders de vorige/volgende track. In het menu, bij de afspeelknoppen, op het cijfertoetsenbord en in de visualisatie start L1 eerst de huidige track opnieuw. Druk binnen een seconde nogmaals voor de vorige track. |
| L2 / R2 | 5 s terug of vooruit. Houd ingedrukt om te herhalen. |
| □ | Open het cijfertoetsenbord voor het tracknummer |
| △ | Open de mediakiezer |
| SELECT | Open SoundScope op het volledige scherm |
| ○ of SLUITEN | Terug naar PicoMenu |

### Onderste paneel

- **DOORGAAN** speelt tracks op volgorde af.
- **SHUFFLE** speelt elke track één keer per ronde. Je kunt in de willekeurige volgorde vooruit en terug springen.
- **PROGRAMMA** stelt een eigen afspeellijst samen.
- **HERHALEN** wisselt tussen uit, EEN HERHALEN en ALLES HERHALEN.
- **TIJD** wisselt tussen verstreken tijd, REST TRACK en REST DISC.
- **SLUITEN** laat het opschrift vervagen naar zwart, ontkoppelt de virtuele audio-cd en keert terug naar PicoMenu.

## Videomodus (FMV/MDEC via hardware)

PicoPlayer 2.4 speelt video rechtstreeks af via de MDEC, GPU en SPU van de PS1. Omzetten op een computer is overbodig. Samen met de SD/SPI-correcties in firmware 2.8 en hoger verhelpt versie 2.4 een raceconditie bij het pauzeren of wisselen van streams. De speler blijft compatibel met firmware 2.9 en PicoMenu 2.8.

### Video’s openen

- Kies in PicoMenu een `.cue` en **PicoPlayer-media**. De image wordt zonder herstart gekoppeld en de videolijst verschijnt.
- Gebruik in het muziekscherm **△** om op de SD-kaart een `.cue` te kiezen of de huidige image los te koppelen en terug te gaan naar muziek.

### Formaten, containers en audio

| Onderdeel | Ondersteuning |
|---|---|
| Scanner | Iteratieve ISO9660-scan (volledige sector van 2.340 B, bestand tegen Form 2-sectoren en maplussen), `.HOG`- en `ZMOVIE.STR`-containers. Automatische scan van de ruwe disc met voortgangsbalk als de ISO9660-index ontbreekt. |
| MDEC-video | STR/MDEC BS v1–v3 met automatische snelheidsdetectie (1×/2×), cameraprefix `+0x28`, `SMJ\x01` (2.040 B/sector) en Polyphony IKI (`0x0160 / "IS"`) met GT-ZIP LZSS-decompressie in software, veilige bytelezingen op niet-uitgelijnde adressen en precies bijsnijden tot de zichtbare hoogte (`rawH`). |
| VLC + MDEC | De CPU voert VLC-stappen uit terwijl MDEC-`DMA1`-blokken en GPU-uploads lopen. Dit werkt schermvullend (≤320 px in 24 bits, >320 px geschaald in 16 bits) en in PiP (16 bits). |
| Hardwareaudio | XA-ADPCM rechtstreeks via CD-ROM/SPU. Stereo AKAO SPU-ADPCM op 44,1 kHz gebruikt een DMA4-ringbuffer en `IRQ_SPU` (stemmen 22/23). Om tikken te voorkomen valt `DMA3` buiten `DMA1`, geldt een eigen prioriteit in `DMA_DPCR` en wordt de SPU-FIFO van 64 bytes tussen links en rechts geleegd. |
| Beeld | 16-bits PiP gebruikt 40 kolommen (320 KiB, zo nodig 20), synchroon na VBlank. Bij 640×480i wordt het even veld ververst om strepen te voorkomen. Schermvullend beeld zonder tearing (320×240p in 24 bits / 512×240p in 16 bits) en vloeiende overgangen naar SoundScope. |

### Videofuncties en bediening

- De MIN:SEC-teller loopt exact op 1,000× met de hardware-VBlank (`g_vblankCounter`). Pauzeren en hervatten gaat tot op het frame nauwkeurig via `GETLOC_P`. Schermvullende statusmeldingen blijven drie seconden staan. De volgende video start automatisch. △ vraagt **IMAGE LOSKOPPELEN?**
- Bij video verdwijnen de VU-meter, de omlijning en de labels. De screensaver met dubbele buffering werkt in de muziek- en videorasters en blijft uit tijdens afspelen en pauzeren van video. Bij het koppelen gaat de GameID uit `SYSTEM.CNF` naar de memorycard. Afsluiten of loskoppelen herstelt `PICO-00001`.
- Open je het deksel tijdens muziek, PiP, schermvullende video of de screensaver, dan stopt het afspelen. De image en kaart worden veilig ontkoppeld en PicoMenu toont de dekselmelding. Wissel de kaart met de console aan en sluit het deksel om de kaart automatisch te koppelen.
- Zonder kaart toont de mediakiezer **GEEN SD-KAART. PLAATS EEN SD-KAART EN SLUIT HET DEKSEL**. De catalogus blijft leeg tot er een kaart in zit. De interne vermelding `No SD Card` kun je niet als map openen.

| Knop | PiP (640×480i) | Volledig scherm (240p/256p) |
|---|---|---|
| ↑ / ↓ | Door video’s bladeren | — |
| ✕ | Geselecteerde video afspelen | Afspelen/pauzeren |
| SELECT | Volledig scherm | Terug naar PiP |
| START | Per frame afspelen/pauzeren | Per frame afspelen/pauzeren |
| L1 / R1 | Vorige/volgende pagina | Vorige/volgende video |
| △ | Loskoppelen bevestigen om van bron te wisselen | — |
| ○ | Stoppen of terug naar PicoMenu | Terug naar PiP |

## SoundScope — 24 realtimevisualisaties

Druk tijdens het afspelen op **SELECT**. SoundScope leest rechtstreeks uit de actieve helft van de CD-Left/CD-Right-opnamebuffers van de SPU, met veilige time-outs. Het berekent 60 keer per seconde een spectrum met 24 banden in 320×240p NTSC of 320×256p PAL. De twee buffers op `(0,0)` en `(320,0)` overlappen elkaar niet.

Versie 2.4 volgt het feedbackgedrag van de PS1-GPU (`GP0(02h)` FillRect, `GP0(01h)` om de cache te legen, reset van `GP0(E2h)`/`GP0(E6h)` en verdeling in stroken zonder UV-omloop). Exacte goniometrische tabellen en wachten op een nieuwe VBlank-flank voorkomen horizontale beeldscheuren, ook bij patroon 12 en 24. SELECT herstelt 640×480i zonder beeldfouten.

### SoundScope bedienen

| Knop | Functie |
|---|---|
| ← / → | Vorige of volgende van de 24 patronen |
| △ ingedrukt houden | Beeldsporen vasthouden. Laat los om ze te laten vervagen. |
| ↑ / ↓ | De tijd tussen audiometingen verkorten of verlengen (stand 0–8) |
| ✕ + ↑ / ↓ ingedrukt houden | De waarde van `scopeParamA` geleidelijk verhogen of verlagen |
| ○ | Kort achter elkaar willekeurige patronen tonen |
| □ ingedrukt houden | De kleurtint doorlopend veranderen |
| L1 / R1 | Vorige/volgende track |
| L2 / R2 | 5 s terug/vooruit |
| START | Afspelen/pauzeren |
| SELECT | Terug naar PicoPlayer |

> De knoppen hierboven volgen `picoplayer.c` in deze branch. De oorspronkelijke handleiding vermeldt voor SoundScope ook △ als patroonkeuze, een bereik van 1–8, vijf paletten bij ○ (Fire/Spectrum, Ice/Cyan, Neon/Magenta, Emerald, Gold/Solar) en vier standen voor beeldsporen bij □ (uit, kort, gemiddeld, lang). Die indeling wijkt af van de huidige code.

[← PicoMenu](PicoMenu.md) | [Index](README.md) | [PicoManager →](PicoManager.md)
