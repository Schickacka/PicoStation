[Português (BR)](../PicoStation-Firmware.md) · [English](../en/PicoStation-Firmware.md) · **Nederlands**

# PicoStation — RP2040-firmware

[← Index](README.md) | [README](../../README.nl.md)

Met **PicoStation** emuleert een Raspberry Pi Pico (`RP2040`) in realtime het optische station van een PlayStation 1 (`PU-8` en `PU-18`). Dat werkt voor speldiscs (`.cue`/`.bin`) en virtuele audio-cd’s (`.mp3`/`.wav` in **PicoPlayer**).

## Architectuur (dualcore-RP2040 en PIO)

De RP2040 draait op `271.2 MHz`. De twee kernen verdelen het werk als volgt.

### Core 0 — realtime aansturing en subkanaalgegevens

- Ontvangt seriële Mechacon-opdrachten (`HC05`) via PIO (`XLAT`, `CMD_CK`, `CMD_DATA`) en antwoordt via `SENS` (`GFS`, `FOK`, `COUT`, `XBUSY`, `LMTSW`).
- Simuleert hoe de laserslede zich verplaatst tussen cd-zones met verschillende hoeksnelheden.
- Genereert **SubQ** in realtime (`SCOR`, `SQCK`, `SQSO`), inclusief de TOC in de lead-in (`A0`/`A1`/`A2` krijgen voorrang bij spellen met meerdere tracks), de MSF-positie en LibCrypt-patches (`.sbi`).
- Bewaakt **Reset** (kort indrukken om het spel te herstarten, langer dan één seconde voor PicoMenu) en de dekselschakelaar (`DOOR`, voor spellen met meerdere discs).

### Core 1 — SD-kaart lezen, decoderen en streamen via I2S

- Bewaart 32 sectoren (`CACHED_SECS = 32`) en de laatst gebruikte track in de cache. `FatFS CLMT` maakt zoeken in O(1) mogelijk op FAT32 en bij aaneengesloten exFAT-bestanden met `NoFatChain`.
- Plaatst de gegevens voor het koppelen van images met `DiscImage::load()` op de heap. Zo blijft ruimte vrij op de stack van 4 KB (4.096 bytes). Tracks openen pas als ze nodig zijn. Daardoor duurt het koppelen van CDDA-spellen met tientallen tracks maar enkele milliseconden.
- Een eigen toestandsmachine op `PIO1` voegt de ModChip-regiocode (`SCEX`) zonder jitter in, ook bij intensief SD-gebruik. DMA voedt de I2S-bus van de PS1 synchroon met `LRCK` en `BCLK`.
- PicoPlayer gebruikt vrije cachesectoren (circa 141 KB) als vaste werkruimte om fragmentatie van de heap te voorkomen. MP3 (`libhelix-mp3` in SRAM) en WAV PCM worden in realtime gedecodeerd.
- `EXTENDED_GET_SYSINFO` levert actuele gegevens over firmwareversie, moederbord, overclock, SCEX-regio, werkelijke RP2040-klok (MHz), RAM- en flashgebruik, interne temperatuur via `ADC4` (°C), kaartgebruik en bestandssysteem (`FAT16`/`FAT32`/`exFAT`). `EXTENDED_SAVE_CFG` slaat `SD:/config.ini` atomair op (`config.tmp` → `f_sync` → `f_rename`).

### Deksel, kaartwissel en koude start

**Je kunt de microSD-kaart wisselen terwijl de PS1 aanstaat.** Zodra je het deksel opent (`Pin::DOOR`), voert de firmware `EXTENDED_SD_REMOUNT` uit. PicoPlayer stopt de muziek of video, FatFS/SPI wordt afgesloten en de kaart wordt veilig ontkoppeld. Wacht op de melding voordat je de kaart wisselt.

Na het sluiten probeert de RP2040 maximaal vijf keer `f_mount`, met `sd_deinit()` en oplopende pauzes van 50/80/100/120 ms tussen pogingen. Pas na het opnieuw inlezen van de hoofdmap stuurt hij `"LST1"` (`MenuDataKind::LISTING`). PicoMenu wacht op die bevestiging. Zonder kaart verschijnt **Geen SD-kaart**, verdwijnt de sneltoets **□ PicoPlayer**, werkt die niet meer en slaat het menu op de memorycard op.

- **SPI-initialisatie.** `sd_init()` gebruikt SPI Mode 0 (`CPOL=0`/`CPHA=0`, net als de SD-standaard en `boot3`). Na `sd_deinit()` krijgt de bus 2 ms om te stabiliseren. `CS`, `MOSI` en `MISO` hebben een pull-up en `SCK` een pull-down. Met CS hoog volgen 32 klokbytes (256 cycli) vóór `CMD0`. Bij maximaal acht pogingen blijven de pinnen actief zonder tussentijdse de-initialisatie. Tussen mislukte pogingen zitten 16 dummybytes en 10 ms. Het wachten op MISO is beperkt tot 64 bytes om vastlopen na plaatsing te voorkomen.
- **Nieuwe pogingen.** `acmd41_loop()` en `cmd1_loop()` weigeren negatieve busresultaten. `sd_deinit()` laat de vier pinnen als ingangen met de weerstanden voor Mode 0 staan. `DirectoryListing::init()` en `remount()` proberen `f_mount(&s_fatFS, "", 1)` maximaal vijf keer met dezelfde wachttijden. Lukt het meteen, dan komt er 0 ms bij. Pas als alle pogingen mislukken, melden ze `SD_MOUNT_FAIL` en blijft `sd_present = false` staan.
- **Betrouwbaarheid van SD/SPI (2.8 en 2.9).** `sd_spi.c` draait op `24 MHz` met `MAX_RETRIES = 100000` en `GPIO_SLEW_RATE_FAST` / `12 mA` op `SCK`/`MOSI`/`CS`. De driver stuurt `CMD12` als `CMD18` mislukt en wacht tot de kaart na STOP weer vrij is. Voor schrijven en `CTRL_SYNC` geldt een time-out van 500 ms. `disk_read()` probeert één fysieke herinitialisatie voordat het een fout meldt. De firmware telt opeenvolgende fouten. Bij een reset probeert de console een afwezige of defect gemelde kaart veilig opnieuw te koppelen.
- **SDIO 2.9 en ruim 33 KB vrije heap.** Bij overdrachten naar `SD:/Dumps/BIOS/` en `SD:/Dumps/MemoryCards/` worden de mappen automatisch aangemaakt. `Dumps`, `UPDATE` en `PICOPLAYER` blijven buiten de spellenlijst in de hoofdmap. Core 1 kreeg een stack van 4 KB. Overbodige unwind-tabellen zijn uit het RAM verwijderd. De SDIO-buffers delen de assetcache met wederzijdse uitsluiting en correcte invalidatie. Kritieke sectoroverdracht blijft volledig in SRAM, zonder veneers naar flash in de tijdkritische lussen.
- **Realtime werking en Full Boot (2.9).** Een eigen `TIMER_IRQ_0`-alarm in RAM genereert SubQ, vangt de telleromloop na 71 minuten op en voorkomt flashtoegang vanaf Core 0. RAM-routines verzorgen een stabiele `SCOR`-puls van 5 µs en snelle timing voor `ModChip` en `DriveMechanics`. Full Boot schakelt IRQ’s uit en weer in met begrensde time-outs, reset de I2S-toestandsmachine met gestopte DMA en past de PWM-delers pas in rust aan. De menubestanden worden bij het koppelen van een image netjes gesloten.

## De juiste firmware uit 16 varianten kiezen

`PicoStation_Release_2.9_Firmwares.zip` bevat 16 `.uf2`-bestanden in `PU8/` en `PU18/` en de optionele SD-bootloader `bootloaderpicostation.uf2` (`0BSD`).

| Kenmerk | Opties | Keuze |
|---|---|---|
| Moederbord | `PU8` / `PU18` | Kies de revisie van je PS1 (PU-8 of PU-18). |
| Mechacon-overclock | Standaard / `_OC` | Gebruik `_OC` **alleen** als de aangepaste Mechacon-klok op `GPIO 3` is aangesloten. Kies zonder die draad de standaardversie. |
| Regio (`SCEX`) | `SCEA`, `SCEE`, `SCEI`, `Generic` | Volg de BIOS-regio. SCEA = NTSC-U (Amerika), SCEE = PAL (Europa), SCEI = NTSC-J (Japan). Bij twijfel stuurt Generic alle regio’s. |

> **Waarom 2.8?** Tijdens het afspelen en wisselen van video’s kon de verbinding met de kaart wegvallen. De oorzaken waren een ontbrekende `CMD12` bij fouten in `CMD18`, een stackoverflow op Core 1 in `DiscImage::load()` en een raceconditie bij pauzeren in de CD-ROM-ISR. Ook automatisch herstel en de trackcache zijn verbeterd. Het project heeft dit op PU-8 en PU-18 getest.
>
> **USB en licenties.** Sinds 2.4 gebruikt `boot2` de instelling `PICO_FLASH_SPI_CLKDIV=4` voor een betrouwbare directe USB-installatie op beide borden. Versie 2.6 zet `SCEx` op open-drain op PU-18 en push-pull op PU-8 en breekt een reset veilig af als Core 1 bij het stilleggen nog met FatFS bezig is. Versie 2.7 herhaalt `f_mount` bij een koude start en gebruikt `EXTENDED_SD_REMOUNT` bij het openen en sluiten van het deksel. SCEA en SCEE bevatten respectievelijk `LICENSEA.DAT` en `LICENSEE.DAT`. SCEI en Generic gebruiken `LICENSEJ.DAT` voor compatibiliteit met Japanse BIOS-versies.

## Firmware installeren of bijwerken

### 1. USB (BOOTSEL)

1. Haal de stekker van de PS1 uit het stopcontact.
2. Houd **BOOTSEL** op de Pico ingedrukt terwijl je de USB-kabel op de computer aansluit.
3. Laat de knop los. Het verwisselbare station **RPI-RP2** verschijnt.
4. Kopieer het gekozen `.uf2`-bestand naar **RPI-RP2**, of gebruik `bootloaderpicostation.uf2` voor toekomstige updates via de SD-kaart.
5. Na het flashen start de Pico automatisch opnieuw op.

### 2. De bootloader openen vanuit PicoMenu

1. Druk in de hoofdmap van PicoMenu op **SELECT** voor **Tools**.
2. Kies **Systeemupdate (BOOTSEL)**. De RP2040 gaat naar **RPI-RP2**. Als je bij de USB-kabel kunt, hoef je de console niet te openen om de fysieke knop in te drukken.

### 3. Automatisch bijwerken via SD (`SD:/UPDATE/`)

1. Flash `bootloaderpicostation.uf2` **eenmalig** via USB (BOOTSEL). Deze bootloader zit bij de release en is gebaseerd op `pico-sdcard-bootloader` onder `0BSD`.
2. Kopieer bij elke update alleen het `.uf2`-bestand voor je model naar `SD:/UPDATE/` en zet de console aan.
3. De bootloader controleert de image, werkt de firmware in ongeveer twee seconden bij, verwijdert het `.uf2`-bestand uit `UPDATE/` en start PicoMenu opnieuw.

## Bedrading, solderen en microSD-kaarten

- Gebruik originele kaarten van SanDisk Ultra/Extreme, Samsung EVO/PRO of Kingston Canvas. **SD formatteren** in PicoManager 2.6.1 kiest MBR, uitlijning op 4 MiB, exFAT (standaard) of FAT32 en clusters van 32 KB of vanaf 128 GB van 64 KB.
- Houd de draden kort, vooral voor `BCLK`, `LRCK`, `DATA`, microSD-SPI en `GPIO 3` (`MECHACON_CLK`). Gebruik 28–30 AWG voor signalen en 24–26 AWG voor 3.3V/GND, met een goed massapunt bij het bord. Gebruik een passieve 3,3V-lezer zonder 5V→3,3V-regelaar of niveauomzetter in serie.
- **Belangrijk bij `_OC`.** Verbind `GPIO 3` pas met `IC304` pin 14 (`OSC1` bij 52 pinnen) nadat je de originele klok hebt geïsoleerd (`IC701.68` op PU-18 of kristal `X302` op PU-8). Zie de [README](../../README.nl.md) voor de uitzondering met 80 pinnen.

## Bouwen vanuit de broncode

### Benodigdheden

- `cmake >= 3.24` + `ninja`
- `arm-none-eabi-gcc`
- [Raspberry Pi Pico SDK 2.1.1](https://github.com/raspberrypi/pico-sdk)

### Volledige reeks (16 `.uf2`-bestanden)

**Bouw eerst [PicoMenu](PicoMenu.md)** om de vertalingen op te nemen. Configureer CMake voor elke combinatie van `PICOSTATION_MAINBOARD` (`PU8`/`PU18`), `PICOSTATION_OVERCLOCK` (`OFF`/`ON`), `PICOSTATION_SCEX_REGION` (`0`..`3`) en `PICOSTATION_MENU_BIN` (`picostation-menu-scea.bin`, `picostation-menu-scee.bin`, `picostation-menu.bin`). Je kunt ook `./tools/build_release_matrix.sh Release_2.9` uitvoeren om alle 16 bestanden in `releases/Release_2.9/PU8/` en `releases/Release_2.9/PU18/` te genereren.

De verwijzingen naar `docs/PU-18-SUBREVISIONS.md` (PU-18-subrevisies) en `docs/MOTHERBOARDS-PU8-PU18.md` (vergelijking PU8/PU18) betreffen bestanden die in deze revisie ontbreken.

[← Index](README.md) | [PicoMenu →](PicoMenu.md)
