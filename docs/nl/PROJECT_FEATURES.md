[Português (BR)](../PROJECT_FEATURES.md) · [English](../en/PROJECT_FEATURES.md) · **Nederlands**

# PicoStation — Overzicht van geïmplementeerde functies (`PROJECT_FEATURES.md`)

> **Onderhoud.** Raadpleeg dit overzicht voordat je functies voorstelt of implementeert. Zo voorkom je dubbel werk en zie je bestaande functies niet over het hoofd. Werk het bij na elke voltooide functie.

- **PicoStation firmware (RP2040)** — Release 2.9
- **PicoMenu (PS1-lader)** — Release 2.8 introduceerde Tools 4A/4B, feestdagen, zes talen en alfabetisch springen met L2/R2. Deze branch voegt Nederlands als zevende taal toe.
- **PicoPlayer (audio + MDEC/STR)** — Release 2.4 behield de 24 SoundScope-patronen in BIOS-stijl zonder beeldscheuren en de correctie voor videowissels. Deze branch voegt Engelse en Nederlandse bediening toe.
- **PicoManager (desktop)** — 2.6.1 voegde feestdagen (`snow=0|1|2`), behoud van `latest=`, uitsluiting van `Dumps/` en correcties in Instellingen toe. Deze branch biedt PT-BR, EN en NL.

## 1. RP2040-firmware (`src/`, `include/`, `pio/`)

### Emulatie van het optische station en PS1-hardware

- **Core 0** regelt reset, 1×/2×-snelheid, slede/Mechacon, SOCT en SubQ. **Core 1** verzorgt I2S-DMA (`pio0`), SD-lezingen (FatFS SPI1) en de SCEX-modchip (`pio1`). Rechtstreekse ondersteuning voor `.CUE` met meerdere BIN-bestanden via `cueparser` en voor `.ISO`.
- **LibCrypt.** `DiscImage::loadSbi()` in `src/disc_image.cpp` laadt naast het cuebestand een Redump-`.sbi` of `.lsd`. De gegevens bij de `.cue` worden in het geheugen gesorteerd. Binair zoeken in `O(log N)` emuleert een SubQ-CRC-fout (`CRCF=0` op CXD2510Q/CXD2545Q in `src/subq.cpp`). Een destructieve PPF-patch is overbodig. De limiet van LibCrypt is 64 sectoren. Bij 233 lokale Redump-SBI-bestanden was het waargenomen maximum 32 sectoren (227 discs). Geen enkel bestand overschreed de limiet. Zie `PS1_NOTAS` D6 en `DOC_D` §4.4 voor de werkelijke SubQ-CRC-parameters.
- **SCEX-hardware** (`pio1`, `src/modchip.cpp`) ondersteunt SCEA (`LICENSEA.DAT`), SCEE (`LICENSEE.DAT`), SCEI en Generic (beide `LICENSEJ.DAT`), automatische aanpassing van de timing bij `_OC` en open-drain.
- **Bootsectorpatch en EDC-omzeiling** (`src/disc_image.cpp`, `EXTENDED_SKIP_BOOTSECTOR`, `EXTENDED_SKIP_EDC`) laten spellen uit elke regio draaien op Japanse (SCEI), Amerikaanse of Europese consoles.
- **Dynamische Mechacon/RP2040-overclock** (`_OC` + `EXTENDED_OVERCLOCK`) is optioneel op PU-8/PU-18. CMake weigert andere borden en `plus`-varianten met `_OC` zonder Mechacon-klokpin.
- **Harde reset** (`EXTENDED_HARD_RESET`) geeft een puls op `Pin::RESET` voor een schone Full Boot. Discwissels en spellen met meerdere discs gebruiken de dekselsensor `Pin::DOOR` en uitbreidingsknoppen.
- **USB en SD-bootloader** (`CMakeLists.txt`, `tools/picostation-sdcard-bootloader-main/bootloaderpicostation.uf2`). `PICO_FLASH_SPI_CLKDIV=4` in `bs2_default` zorgt voor betrouwbaar direct starten via USB op beide borden en updates uit `SD:/UPDATE/` via `bootloaderpicostation.uf2` (0BSD). `EXTENDED_SAVE_CFG` gebruikt `config.tmp` → `f_sync` → rotatie `config.ini→config.bak` → `f_rename` zodat na stroomuitval een leesbare configuratie overblijft. `CACHED_SECS=32` blijft gelijk. `PICO_CMD_BOOTLOADER` met argument `0xBEEF` activeert BOOTSEL zonder de console te openen.
- **Telemetrie** (`EXTENDED_GET_SYSINFO`, virtuele LBA 160 / sector 4810) toont firmware, bord, overclock, SCEX, werkelijke RP2040-klok in MHz, RAM (statisch + heap + stack / 264 KB), flash (binair bestand / 2048 KB), ADC4-temperatuur in 0,1 °C, SD-bestandssysteem (FAT16/FAT32/exFAT) en gebruik in procenten en gebruikte/totale GB (FAT32 FSInfo, exFAT Allocation Bitmap).
- **Kaartwissels en herhaalde koude start** (`EXTENDED_SD_REMOUNT`, `DirectoryListing::init`, `sd_spi.c`) ontkoppelen FatFS/SPI bij het openen (`Pin::DOOR`) en koppelen bij sluiten opnieuw (maximaal vijf aanroepen van `f_mount`, 50/80/100/120 ms, bevestiging via `"LST1"`). SPI Mode 0 start met maximaal acht pogingen voor `CMD0`. `sd_deinit()` houdt de juiste pull-weerstanden actief.
- **Versies 2.8/2.9** sturen `CMD12` na fouten bij `CMD18`. SPI draait op 24 MHz met `MAX_RETRIES = 100000` en `GPIO_SLEW_RATE_FAST`/12 mA op SCK/MOSI/CS. Schrijven en `CTRL_SYNC` hebben een time-out van 500 ms. `disk_read()` probeert de hardware opnieuw te initialiseren en een reset koppelt de kaart veilig opnieuw. Core 1 gebruikt een stack van 4 KB. Na verwijdering van unwind-tabellen blijft >33 KB heap vrij. SDIO 2.9 bedient `/Dumps/BIOS` en `/Dumps/MemoryCards` onder de verborgen map Dumps. `TIMER_IRQ_0` in RAM regelt SubQ met een stabiele `SCOR` van 5 µs. `ModChip` en `DriveMechanics` gebruiken snelle timing in RAM. Full Boot en I2S herstarten met veilige PWM-volgorde en begrensde time-outs. Bij het koppelen sluiten de menubestanden.

### Realtime audio vanaf SD (`src/pico_audio.cpp`, `third_party/libhelix-mp3/`)

- De RP2040 decodeert MP3 (CBR/VBR tot 320 kbps met geoptimaliseerde `libhelix-mp3` in SRAM, grenscontroles op SideInfo/CRC en gedefinieerd gedrag van `CLZ`) en WAV (16-bits PCM, 44,1 kHz) voor I2S. **Zet FLAC en OGG Vorbis op de computer met PicoManager om naar MP3/WAV.**
- Gedeelde werkruimte in `pioSamples[2..31]` (`CACHED_SECS = 32`) bespaart RAM. De catalogus in `/PicoPlayer/` (`PPA1`) leest titel, artiest, album, duur, bitrate, samplefrequentie, formaat en `.cov`-hoezen van 128×128 pixels, 8 bpp (`PP_ART`).

## 2. PicoMenu (`picomenu/src/`)

### Navigatie en opstarten

- Gesorteerde mappen met submappen, vloeiend schuivende lange namen, teller X van Y en ondersteuning voor `config.ini` en `background.raw`. Asynchroon geladen `.cov`-hoezen (128×128, 8 bpp) voor mappen en `.cue`-bestanden. `pm_lang.c` gebruikt standaard PT-BR (`lang=8`) en ondersteunt EN, DE, ES, FR, IT en NL (`lang=11`).
- **Spelopties** (`OVERLAY_OPTIONS`) omvatten Fast Boot (GameID `0x21` naar MemCard PRO/SD2PSX en LoadExec), Full Boot (harde reset via Sony-BIOS), PM Cheat Engine (`.cht`, afzonderlijk of tegelijk schakelen), discvideo in PicoPlayer 2.4 (`.cue` koppelen zonder reset) en per sessie Overclock, EDC-correctie en Bootsectorherstel.
- **Sneltoetsen.** X/O (`openMask`) opent mappen of spelopties. □ opent SD-muziek in PicoPlayer 2.4 en is zonder SD verborgen en geblokkeerd. SELECT opent Tools.
- **Tools** (`pm_mcman.c`, `pm_padtest.c`, `pm_sysinfo.c`)
  - Memorycardbeheer ondersteunt hotplug, kopiëren naar vrije blokken, atomair verplaatsen, meervoudige selectie met □, volledig formatteren van blok 0 (defecte sectoren `16..35` en `'MC'`-reservekopie op `63`), dynamische Game ID-keuze vanaf SD en een vaste PicoStation-memorycard (`PICO-00001`).
  - Controllertest stabiliseert `SIO0` voor Sony-controllers en Bluetooth-adapters, leest digitale en analoge invoer (uitersten en drift), wisselt van modus en stuurt beide motoren apart aan. Beide hulpmiddelen ondersteunen sneeuw en screensaver.
  - Systeeminformatie toont actuele BIOS-versie, datum, model en CRC32, regio, NTSC 60Hz/PAL 50Hz, GPUv0/GPUv2, datum en versie van de HC05-Mechacon, RAM/VRAM en alle RP2040-telemetrie (bord, overclock, SCEX, MHz, °C, SD-gebruik). Systeemupdate opent USB-BOOTSEL (`RPI-RP2`). Credits vermeldt medewerkers en licenties. ○ gaat terug vanuit informatie en credits.
- **BIOS-controle (2.7/2.8).** Fast Boot en Full Boot wachten op `CDROM_CMD_STOP` (`INT3` + `INT2` vóór `PICO_EXT_HARD_RESET`), wissen CD-ROM-IRQ’s, dempen de SPU en zetten de timers op nul, ook bij een zachte reset. Uitzonderingen voor overclock volgen het echte spelpad. ISO9660 leest de hoofdmap over maximaal 16 sectoren en negeert net als `SYSTEM.CNF` verschillen in hoofdletters. `_heapLimit = 0x801F4000` beschermt 48 KB stackruimte.
- **Instellingen** (`pm_settings.c`, △, `OVERLAY_SETTINGS`) gebruikt kolommen voor optie en waarde, ←/→ en pijlen in de themakleur. Kies taal, thema (PlayStation, PSone met vast grijs raster en contrasterende pulserende cursor, Midnight/OLED, Aangepast), spelerthema (PlayStation/PSone), feestdagen (Uit/Kerst/Nieuwjaar, `snow=0|1|2`, eenmalig via `latest=2.9`), lijststijl 0/1, achtergrond als `SD:/background.raw` bestaat, screensaver 0/30/60/120/300, autostart 0/3/5/10 en bevestigen/terug X/O of O/X. Standaardwaarden zijn `opt_overclock` (verborgen zonder `_OC`), `opt_edc` en `opt_bootsector`. Opslaan kan op SD (config.ini, standaard voor snel starten) of in slot 1 (automatisch zonder SD).
- **Kaartwissel tijdens gebruik** (`main.c`, `pm_settings.c`). Open het deksel voor een kaartwissel met de console aan. Sluiten koppelt de kaart opnieuw. Het venster wacht op `"LST1"` van de firmware, herhaalt `EXTENDED_SD_REMOUNT` halverwege de 2500 ms en stopt veilig bij INT5 of time-out. Zonder SD verschijnt Geen SD-kaart, wordt □ PicoPlayer verborgen en geblokkeerd, mislukt schrijven naar `.ini` met een melding en staat opslaan vast op slot 1. Opnieuw koppelen synchroniseert telemetrie en achtergrond.
- **Slot 1** (`pm_memcard.c`) bewaart een PS1-`SC`-blok van 8 KB met gekleurd Raspberry-pictogram van 16×16, titel `Configurações do PicoStation` en serienummer/Game ID `BIPICO-00001`. Compatibel met PSXMemCard/SD2PSX/MemCard PRO/OWMC. Nieuwe poging bij koude start zonder SD. `EXTENDED_SAVE_CFG` schrijft `config.ini` atomair.
- **Beeld.** Witte titel bij Systeeminformatie op PSone, ondoorzichtige achtergrond, verversing van de rechter textuurstrook en sneeuw zonder sporen. Na inactiviteit (standaard `screensaver=60` seconden in `config.ini` of PicoManager, 0 schakelt uit) kaatst het officiële PlayStation-logo in de originele kleuren onder willekeurige hoeken als een dvd-logo over zwart (`RGB 0,0,0`). Elke knop wekt het menu direct.

## 3. PicoPlayer 2.4 (`picomenu/src/picoplayer/`)

### Muziek en SoundScope

- **PlayStation/PSone** toont in 640×480i genummerde tracks (gekleurde stip per slot, > bij afspelen), raster, hoes, groene voortgangsbalk, horizontale L/R-meter die bij video verdwijnt, herhalen (uit/één/alles), shuffle, programma en afspeelknoppen.
- **SoundScope** toont 24 BIOS-patronen in 320×240p NTSC / 320×256p PAL met gescheiden buffers `(0,0)` en `(320,0)`, `GP0(02h)` FillRect, `GP0(01h)` om de cache te legen, reset van `GP0(E2h)`/`GP0(E6h)`, feedback in stroken zonder UV-omloop en nieuwe VBlank-flanken (60 fps zonder beeldscheuren bij 12 en 24). Gesynchroniseerde SPU-opname gebruikt veilige time-outs, exacte `sin`/`cos`-tabellen en een nette terugkeer naar 640×480i.
- **Bron kiezen (△)** opent video van een `.cue` op SD. Zonder kaart toont de lege catalogus ‘GEEN SD-KAART. PLAATS EEN SD-KAART EN SLUIT HET DEKSEL’. `No SD Card` verschijnt nooit als map. Openen van het deksel tijdens muziek, video (PiP/volledig scherm) of screensaver stopt de weergave, ontkoppelt image en kaart veilig en opent de dekselmelding in PicoMenu.

### Spelvideo

- **Scanner** (`pp_iso_scan.c`) doorzoekt ISO9660 iteratief in de breedte, detecteert lussen (`s_visitedDirs`), leest volledige sectoren van 2340 bytes veilig bij Form 2 en verwijdert dubbele LBA’s. Ondersteunt `.STR`, `.FMV`, `.MOV`, `.BS`, `.IKI`, `.MDEC`, cameraheaders op `+0x28`, Polyphony IKI `0x0160/"IS"` met LZSS, Eidetic `.HOG` en Konami `ZMOVIE.STR`. Een ruwe scan gebruikt priemstap 2557 en een voortgangsbalk voor discs zonder ISO-index, inclusief `0x8001`/`0x8101`, `SMJ\x01` en `STREAM.DAT`. De geschatte duur verschijnt als `| HH:MM:SS | EXT |`.
- **Hardware-MDEC** (`pp_mdec.c`) verwerkt BS v1/v2/v3, prefix `+0x28`, Square `SMJ\x01` (2040 B/sector) en Polyphony IKI met GT-ZIP LZSS (eigen `qscale` en 10-bits DC per blok van 8×8, hoogten die niet deelbaar zijn door 16 zoals 640×216 → 640×224). VLC/RLE in software levert via MDEC DMA0/DMA1 aan hardware voor IDCT en YUV→RGB zonder ongedefinieerd gedrag. Automatische keuze tussen 1×/2× voor briefings op 1× en clips op 30 fps.
  - XA-ADPCM gebruikt cd-rom-/SPU-hardware. Square AKAO stereo SPU-ADPCM op 44,1 kHz gebruikt een DMA4-ringbuffer en `IRQ_SPU` op stemmen 22/23 (`SMN\x01`/`SMR\x01`). Pauzeren en stoppen dempen direct.
  - Hardware-VBlank (`g_vblankCounter`) verzorgt exacte timing op 1,000× en `GETLOC_P` pauzeert en hervat tot op het frame.
  - 16-bits PiP op `(111, 161, 238×126)` in 640×480i toont beelden na VBlank om een flikkerende lijst en verticale beeldscheuren te voorkomen.
  - Schermvullend beeld gebruikt 24-bits True Color 320×240p/256p of HDMI-veilige 512×240p in 16 bits bij `w > 320`. De GPU schaalt 640→512 zonder horizontaal afsnijden bij 640×192, 640×216 en 640×224 en houdt rekening met `rawH`. Verticale dubbele buffering op nieuwe VBlank-flanken voorkomt beeldscheuren en laat VRAM `x >= 640` intact.
  - De 24-bits melding linksboven blijft uit als je tijdens het afspelen het scherm vult. Wisselen of hervatten toont 3 s lang `▶ NAAM.EXT`. Bij pauze verschijnt `|| PAUZE NAAM.EXT` in goud. Bij EOF volgt de volgende video of na de laatste het PicoPlayer-menu. △ opent het goudomrande venster **IMAGE LOSKOPPELEN?** met de `.cue`-naam.

## 4. PicoManager (`picomanager/`)

- Platformonafhankelijk Python-programma voor `.cue`/`.bin`-spellen, Game ID-uitlezing, downloaden en converteren van `.cov`-hoezen, `.cht`-cheats, `config.ini`, achtergronden en de audiocatalogus in `/PicoPlayer/`.
- **2.6.1 (release 2.9)** voegt feestdagen toe (`snow=0|1|2`), houdt `latest=` buiten CRC32, slaat `Dumps/` over bij spel- en imagescans en herstelt opslaglocatie, westerse/Aziatische knopindeling en themasynchronisatie. **SD formatteren** (`sd_format.py`) vraagt zo nodig beheerdersrechten en gebruikt MBR + 4 MiB + exFAT (standaard) of FAT32, 32/64 KB.

## 5. Werkbankfuncties (4A en 4B, PicoMenu 2.8 / FW 2.9)

- Alfabetisch springen met L2/R2 en een vloeiende letterweergave in de spellenlijst.
- Tools bevat automatische NTSC/PAL-kalibratie in 240p/256p met volledig HUD, vijf losse SPU-tests en een cd-romtest tussen PS1 en PicoStation die op echte hardware is gekalibreerd.
- BIOS-dump (512 KB → `SD:/Dumps/BIOS/`) en memorycardback-ups maken, herstellen en wissen (`.mcr` ↔ `SD:/Dumps/MemoryCards/`).
