[Português (BR)](README.md) · [English](README.en.md) · **Nederlands**

# PicoStation

**PicoStation** is een volledig opensource-emulator voor het optische station (ODE) van de **PlayStation 1 (PU-8 en PU-18)** op basis van een **Raspberry Pi Pico (RP2040)**. Je krijgt **PicoMenu** met hardwaretests en screensaver, **PicoPlayer** voor MP3/WAV, FMV/MDEC-video via de hardware en SoundScope, en **PicoManager** voor SD-kaartbeheer op Windows, Linux en macOS.

[**Documentatie**](docs/nl/README.md) · [**Firmware installeren**](docs/nl/PicoStation-Firmware.md) · [**Downloads en versiegeschiedenis van upstream**](https://github.com/Schickacka/PicoStation/releases)

> **Talen in deze branch.** Druk in de hoofdmap van PicoMenu op **△**, kies **Idioma → Nederlands** en sla op. PicoPlayer volgt de menutaal. In PicoManager kies je bij Instellingen de taal op de computer los van de taal op de console. Engels gebruikt `lang=0`, Braziliaans-Portugees `lang=8` en Nederlands `lang=11`. **Bouw eerst [PicoMenu](docs/nl/PicoMenu.md) vanuit de broncode en daarna de firmware** om de nieuwe vertalingen mee te nemen. De bestaande downloads en meegeleverde menubestanden dateren van vóór deze wijziging.

## Onderdelen

###  [PicoStation — RP2040-firmware](docs/nl/PicoStation-Firmware.md)

Beide kernen en de PIO-eenheden emuleren de optische bus van de PS1 in realtime. De firmware ondersteunt PU-8/PU-18, optionele overclock (`_OC`), de regio’s SCEA/SCEE/SCEI/Generic, CDDA met meerdere tracks, LibCrypt, realtime audiodecodering en telemetrie voor hardware en SD. Automatisch herstel gebruikt `CMD12` na fouten bij `CMD18`, SPI op 24 MHz, veilige schrijftime-outs en `CTRL_SYNC`. SDIO 2.9 leest en schrijft in `/Dumps/BIOS` en `/Dumps/MemoryCards`. De map `Dumps/` blijft buiten de spellenlijst.

Core 1 heeft een stack van 4 KB en er blijft ruim 33 KB heap vrij. Een eigen SubQ-alarm in RAM (`TIMER_IRQ_0`) houdt de `SCOR`-pulsen stabiel op 5 µs. I2S en Full Boot herstarten netjes. De firmware sluit menubestanden bij het koppelen van spellen en ontkoppelt en koppelt de kaart veilig bij het openen en sluiten van het deksel.

### [PicoMenu — PS1](docs/nl/PicoMenu.md)

Blader door microSD-mappen, spring met **L2/R2** naar een letter, bekijk `.cov`-hoezen, kies Fast Boot of Full Boot, stel Overclock/EDC/Bootsector in, gebruik GameShark-cheats (`.cht`) en stuur de GameID naar OpenWirelessMC, MemCard PRO of SD2PSX. **SELECT** opent Tools. Memorycardbeheer in BIOS-stijl ondersteunt hotplug, kopiëren naar vrije blokken, back-ups op SD maken, herstellen en wissen en dynamisch koppelen via Game ID. Verder vind je de controllertest, automatische NTSC/PAL-videotests in 240p/256p, SPU-audiotest, cd-romtest, BIOS-dump, systeeminformatie, BOOTSEL-updater en credits.

Het menu heeft zeven talen, een screensaver tegen inbranden, een sneltoets voor PicoPlayer en feestdageffecten (Uit, sneeuw met Kerst of vuurwerk met Nieuwjaar, eenmalig geactiveerd via `latest=2.9`).

### [PicoPlayer — Audio, FMV/MDEC & SoundScope](docs/nl/PicoPlayer.md)

De ingebouwde speler in 640×480i biedt de thema’s PlayStation (donker, PU-20) en PSone (licht, PM-41). Speel `.mp3` (CBR/VBR tot 320 kbps) of `.wav` rechtstreeks uit `SD:/PicoPlayer/` af met ID3-tags en hoezen. De 24 BIOS-achtige visualisaties van SoundScope gebruiken gescheiden buffers in 320×240p NTSC / 320×256p PAL om beeldscheuren te voorkomen.

De videohardware ondersteunt STR/BS v1–v3, SMJ, Polyphony IKI met GT-ZIP LZSS, `.HOG`-containers, rechtstreeks scannen van de disc, XA-ADPCM en stereo AKAO SPU-ADPCM op 44,1 kHz. Wissel van video in PiP of op het volledige scherm. Bij het openen van het deksel stopt de weergave veilig.

### [PicoManager — Windows, Linux & macOS](docs/nl/PicoManager.md)

Maak een microSD-kaart klaar met MBR, uitlijning op 4 MiB, exFAT (standaard) of FAT32 en clusters van 32/64 KB. Windows ondersteunt kaarten boven 32 GB en vraagt zo nodig beheerdersrechten. Linux herkent `exfatprogs`. Beheer spellen, converteer `.cov`-hoezen en importeer `.flac`, `.wav`, `.mp3`, `.ogg`, `.m4a` en `.opus` als LAME VBR V0, 320 kbps CBR of verliesvrije WAV. Maak `index.pp` met gedeelde hoezen, bewerk `config.ini` (thema, opstartopties en screensaver) en maak `background.raw`.

## De kaart wisselen terwijl de console aanstaat

1. **Open het cd-deksel** in PicoMenu of PicoPlayer terwijl de PS1 aanstaat.
2. **Wacht op de dekselmelding.** Dan heeft PicoStation de SD-kaart veilig ontkoppeld, SPI gestopt en eventuele muziek, video of screensaver onderbroken.
3. **Verwijder de microSD-kaart en plaats de andere kaart.**
4. **Sluit het deksel.** De nieuwe kaart wordt automatisch gekoppeld. De spellenlijst en instellingen worden meteen opnieuw geladen zonder herstart.

> **Verwijder de kaart nooit bij gesloten deksel of tijdens het opslaan van instellingen.** Sluit je het deksel zonder kaart, dan verschijnt **Geen SD-kaart**, verdwijnt □ PicoPlayer en kun je alleen opslaan op de memorycard in slot 1.

## Achtergrond en oorsprong

Een Raspberry Pi Pico vervangt de oorspronkelijke cd-speler en laadt spellen (`.cue`/`.bin`) en audio vanaf microSD met de snelheid van een optisch station. Het gedrag van de originele console blijft behouden. Deze opensourcefork bouwt voort op het werk van de PS1-gemeenschap.

- [paulocode/picostation](https://github.com/paulocode/picostation) — oorspronkelijke maker
- [megavolt85/PicoStation](https://github.com/megavolt85/PicoStation) en [megavolt85/picostation-menu](https://github.com/megavolt85/picostation-menu) — basis voor firmware en menu
- `ps1-bare-metal` (spicyjpeg), `FatFS`, `cueparser`, `libhelix-mp3`
- [VirtualPicoStation](https://github.com/Schickacka/VirtualPicoStation) — HLE-emulator van het ODE-protocol in PCSX-Redux voor tests op Windows

Het doel is de volledige broncode van RP2040-firmware, MIPS-menu, speler en computerprogramma open te houden. Centraal staan stabiliteit op echte hardware, CDDA-spellen met meerdere tracks, alle BIOS-regio’s (SCEA/SCEE/SCEI), moderne accessoires (OpenWirelessMC, MemCard PRO, SD2PSX, BlueRetro) en ondersteuning voor PU-8 en PU-18.

## Werking

De microcontroller van het station (Mechacon / `HC05`) communiceert met de cd-signaalprocessor (DSP) via seriële commando’s, het SubQ-subkanaal (`SCOR`, `SQCK`, `SQSO`), mechanische sensoren (`LMTSW`, slede/focus) en de I2S-bus voor sectoren en audio (`DATA`, `BCLK`, `LRCK`). De RP2040 emuleert deze bus in realtime met twee kernen en PIO-toestandsmachines.

- **Core 0** beantwoordt Mechacon-opdrachten, simuleert de slede, genereert SubQ (TOC, MSF-positie, LibCrypt) en voegt het ModChip-regiosignaal `SCEX` in.
- **Core 1** leest `.bin`/`.cue`-sectoren of decodeert MP3/WAV vanaf microSD via SPI/FatFS, past cd-romscrambling toe en voedt I2S via DMA.
- **PicoMenu** start vanaf een virtuele disc die de RP2040 aanbiedt. Kies je een spel of open je PicoPlayer, dan maakt die disc plaats voor de gekozen SD-image.

## Praktijktips voor stabiel gebruik

### microSD

- **Gebruik originele kaarten** zoals SanDisk Ultra/Extreme, Samsung EVO/PRO of Kingston Canvas Select/Go! Merkloze of nagemaakte kaarten kunnen onverwachte vertragingen geven. Video’s blijven dan hangen, geluid hapert of spellen met meerdere tracks laden niet.
- **SD formatteren** in PicoManager 2.6.1 gebruikt MBR (DOS), uitlijning op 4 MiB, standaard exFAT of naar keuze FAT32 en clusters van 32 KB (64 KB vanaf 128 GB).
- **Beperk fragmentatie.** Kopieer grote aantallen spellen naar een pas geformatteerde kaart om de zoektijd te beperken, vooral bij CDDA-spellen met tientallen `.bin`-bestanden.

### Solderen, bedrading en elektrische voorzorgsmaatregelen (PU-8 en PU-18)

- **Houd de draden kort**, vooral voor klok/I2S (`BCLK`, `LRCK`, `DATA`), microSD-SPI en `MECHACON_CLK` (`GPIO 3`). Lange draden werken als antennes en kunnen ruis, leesfouten en opstartproblemen veroorzaken.
- Gebruik **28–30 AWG** voor signalen en **24–26 AWG** voor `3.3V`/`GND`. Zorg voor een goede massa bij het PS1-bord en de microSD-module.
- Kies bij voorkeur een passieve lezer die **rechtstreeks op 3,3 V** werkt. Een 5V→3,3V-regelaar of niveauomzetter in serie kan de spanning verlagen en het SPI-signaal aantasten.
- **Verplichte voorzorgsmaatregelen.** Bij een aangesloten netsnoer blijft de stand-byrail van de PU-8 op `~3.54 V`, ook als de console uitstaat. **Trek de stekker uit het stopcontact** voordat je soldeert, doormeet of USB op de Pico aansluit. Neem ESD-maatregelen, controleer vóór inschakelen de FFC-richting (blauwe kant boven op de QSB) en meet de pinnen door naar massa om kortsluiting uit te sluiten.
- **Logische niveaus (3,3 V tegenover 3,5 V). De RP2040 verdraagt geen 5 V.** Bij uitgeschakelde Pico kan een GPIO boven circa 0,5 V de chip via de ESD-beveiliging voeden. Gebruik USB met aangesloten FFC alleen als de QSB beveiligingsdiode `D1 / 1N5819` heeft. Koppel bij losse draden de console volledig los voordat je USB gebruikt.
- **Voorkom busconflicten en kortsluiting.** Til op PU-8 van `IC309` de pinnen `44, 63, 66, 69` op. Verwijder de drie I2S-serieweerstanden aan de achterzijde en de weerstand of het filter bij `X101`. Til op PU-18 van `IC701` de pinnen `45, 46, 47, 56, 74, 77, 78, 80` op en verwijder de weerstand bij de oscillator van 67,737 MHz.
- **Niet ondersteund** zijn PU-16 (SCPH-5903) en PU-20 en later (bus intern in `CXD1817R`/`CXD2938Q`).
- **Belangrijke waarschuwing voor overclock (`_OC`). Verbind `GPIO 3` (`MECHACON_CLK`) van de RP2040 nooit met `OSC1` op `IC304` zolang de oorspronkelijke klok is aangesloten** (`IC701.68` op PU-18 of kristal `X302` op PU-8). Bij de HC05 met 52 pinnen (late PU-8 en PU-18) is OSC1 **pin 14**. Bij de vroege PU-8 met 80 pinnen (`MC68HC05L16`) is dat **pin 21**.
- Verwijder fluxresten met isopropylalcohol om parasitaire capaciteit op DSP- en Mechacon-pinnen te voorkomen.

## Het juiste `.uf2`-bestand kiezen

Elke release voor de Raspberry Pi Pico (RP2040) bevat **16 varianten**.

| Kenmerk | Opties | Keuze |
|---|---|---|
| Bord | `PU8` / `PU18` | Volg de revisie van je moederbord. |
| Klok | Standaard / `_OC` | Gebruik `_OC` **alleen** met de Mechacon-klokdraad op GPIO 3. |
| Regio (SCEX) | SCEA (VS), SCEE (EUR), SCEI (JPN), Generic | Volg de BIOS-regio of kies bij twijfel Generic. |

Zie de [projectwiki](docs/nl/README.md) voor de installatie, de microSD-indeling en bouwinstructies.

## Credits en licentie

- **Fork en onderhoud** — **Schickacka**
- **Met dank aan** Gemmi, megavolt85, paulocode, Rama, Skitchin, Raijin, spicyjpeg, Danhans42, NicolasNoble, Maniac Vera en de hele PSX.dev-gemeenschap.
- Apache License 2.0 ([LICENSE](LICENSE))

## Release 2.9 (2026-12-30)

[CHANGELOG](CHANGELOG.nl.md)

**PicoStation** 2.9 (RP2040) · **PicoMenu** 2.8 (PS1) · **PicoPlayer** 2.4 (audio, FMV/MDEC, SoundScope, ongewijzigd) · **PicoManager** 2.6.1 (desktop)

### PS1-diagnose, feestdagen en ruim 33 KB vrij

Fase 4A en 4B brachten diagnosefuncties naar **Tools** (SELECT) in PicoMenu. Deze versie verbeterde het schrijven naar SD-kaart en memorycard en voegde alfabetisch springen met L2/R2, kerst- en nieuwjaarseffecten en volledige vertalingen in zes talen toe. FMV-streaming en Full Boot werden stabieler op echte consoles. PicoManager ging naar versie 2.6.1.

### PicoStation 2.9 (RP2040)

- **SDIO 2.9** maakt mappen aan, controleert de status en draagt bestanden over in `/Dumps/BIOS` en `/Dumps/MemoryCards`. De spellenlijst in de hoofdmap verbergt `Dumps` naast `UPDATE` en `PICOPLAYER`.
- **Betrouwbaar schrijven.** Schrijven en `CTRL_SYNC` hebben een time-out van 500 ms. Core 0 en 1 gebruiken de gedeelde buffers nooit tegelijk. Het openen van het deksel en het starten of beëindigen van SDIO maken de assetcache netjes ongeldig.
- **SRAM.** Core 1 kreeg een stack van 4 KB. Overbodige unwind-tabellen zijn uit het RAM verwijderd. De SDIO-buffers gebruiken de assetcache veilig opnieuw. Op PU-8 en PU-18 blijft ruim 33 KB heap vrij. Kritieke sectorlezingen blijven in SRAM zonder sprongen naar flash in tijdkritische lussen.
- **Audio, FMV en Full Boot.** Een `TIMER_IRQ_0`-alarm in RAM genereert SubQ zonder flashtoegang in de tijdkritische lussen van Core 0. RAM-routines stabiliseren de `SCOR`-puls van 5 µs en versnellen de aansturing en sledetiming. Full Boot en I2S herstarten met begrensde time-outs en een veilige PWM-volgorde na het stilleggen. Het koppelen van een image sluit menubestanden netjes af.

### PicoMenu 2.8

- **Videotests in 240p/256p** omvatten raster en overscan, SMPTE-kleurbalken, grijstinten en PLUGE, dambord en scherpte, schaduw en scrollen. NTSC/PAL wordt automatisch herkend. Het HUD toont alle actieve knoppen.
- **SPU-audiotest** biedt vijf losse tests (links/rechtsbalans, sinus, sweep, witte ruis en achtstemmige ADSR), een markering van de actieve test en uitleg per regel. Bij het afsluiten wordt het geluid gedempt.
- **Cd-romtest** meet continu streamen op 1×/2× en korte en lange zoektijden. De test controleert de integriteit en toont een referentiepaneel dat op echte PU-8- en PU-18-borden is gekalibreerd.
- **BIOS-dump** kopieert het volledige BIOS van 512 KB naar `SD:/Dumps/BIOS/` en toont versie, regio en CRC32.
- **Memorycardbeheer** kan via het actiemenu back-ups maken, herstellen en verwijderen als `.mcr`-bestanden in `SD:/Dumps/MemoryCards/`. Na controle van de directory schrijft het programma eerst de gegevens en als laatste de directory.
- **L2/R2** springt per letter. De letter blijft zichtbaar zolang je de knop ingedrukt houdt. Na het openen en sluiten van het deksel krijgt een mapwissel voorrang op het vooraf laden van hoezen.
- **Full Boot** wacht vóór een harde reset op de stopbevestiging van de cd-romspeler (`INT3` + `INT2`). Bij een zachte reset wordt de SPU gedempt en worden timers op nul gezet. Uitzonderingen voor overclock gebruiken nu het echte spelpad.
- **Feestdagen** (`snow=0|1|2`) biedt Uit, Kerst (alleen dan sneeuw en een muts op het logo) en Nieuwjaar (vuurwerk op de achtergrond). De eerste start na de update activeert Nieuwjaar eenmalig en legt `latest=2.9` buiten CRC32 vast. Latere handmatige keuzes blijven bewaard.
- **Zes talen** (PT-BR, EN, DE, ES, FR, IT) voor instellingen, memorycardbeheer, back-up en herstel, 240p-video, cd-romtest en cheats. De knopsymbolen zijn overal gelijk. De bewegende pijl verschijnt alleen in lijsten. Alle vier de vensters voor onomkeerbare acties hebben dezelfde bevestigingsregel.

### PicoPlayer 2.4

Ongewijzigd en volledig compatibel met PicoStation 2.9 en PicoMenu 2.8.

### PicoManager 2.6.1

- Instellingen heeft een keuzelijst voor feestdagen (`snow=0|1|2` voor Uit, Kerst met sneeuw of Nieuwjaar met vuurwerk). `latest=`, waaronder `latest=2.9`, blijft buiten CRC32 bewaard.
- Bij het zoeken naar spellen en images wordt `Dumps/` in de hoofdmap overgeslagen. Daardoor verschijnen BIOS-dumps en `.mcr`-back-ups niet als spellen.
- Hersteld zijn de opslaglocatie (`config.ini` op SD of memorycard in slot 1), de westerse/Aziatische knopkeuze en de synchronisatie van de themakeuze met `theme=` in `config.ini`.

## Release 2.8 (2026-12-24)

[CHANGELOG](CHANGELOG.nl.md)

**PicoStation** 2.8 (RP2040) · **PicoMenu** 2.7 (PS1) · **PicoPlayer** 2.4 (audio, FMV/MDEC, SoundScope) · **PicoManager** 2.6 (desktop, ongewijzigd)

### Waarom de firmware naar 2.8 ging

Bij intensieve tests op PU-8 en PU-18 kwamen ernstige fouten aan het licht tijdens videoweergave, streamwissels en bepaalde laadreeksen. Het project verhielp en controleerde alle vier de punten op echte consoles vóór het vastleggen van de release.

1. Bij een fout tijdens het lezen van meerdere blokken met `CMD18` ontbrak `CMD12`. Na een tijdelijke storing in SPI Mode 0 bleef de kaart in de leesstand hangen.
2. Bij het openen van een image kwamen alle koppelgegevens op de stack van 2.048 bytes van Core 1. Die liep daardoor over.
3. Bij pauzeren of wisselen van video kon de leesinterrupt van de cd-romspeler tijdens het afsluiten van de stream nog een pauzeopdracht sturen.
4. Vergelijking met het gedecompileerde PS1-BIOS toonde verschillen bij het opruimen voor Fast Boot, SPU-aansturing, ISO9660-lezingen over meerdere sectoren, formatteren van blok 0 op de memorycard en de veiligheidsmarge van de PS1-stack.

### PicoStation 2.8 (RP2040)

- **SD/SPI** stuurt nu `CMD12` na fouten bij `CMD18` en wacht na STOP tot de kaart vrij is. SPI draait op 24 MHz met een hogere `MAX_RETRIES` en `GPIO_SLEW_RATE_FAST` / 12 mA op `SCK`, `MOSI` en `CS`. Bij leesfouten volgt een poging tot fysieke herinitialisatie. Opeenvolgende fouten worden geteld en een consolereset koppelt de kaart veilig opnieuw.
- **Stack van Core 1.** Door de koppelgegevens naar de heap te verplaatsen daalde het stackgebruik van `DiscImage::load()` van 3.088 naar 64 B en van `fileopen()` van 568 naar 64 B.
- **Prestaties.** Bij het lezen van SD-sectoren blijft de laatste track in de cache. De cache wordt geleegd bij het laden of ontkoppelen van een image.

### PicoMenu 2.7

- **Tools (SELECT)** bundelt memorycardbeheer, controllertest, systeeminformatie, systeemupdate (BOOTSEL) en credits. ○ gaat op elk scherm terug. De dubbele sneltoets in Instellingen is verwijderd.
- **Memorycardbeheer in BIOS-stijl** herkent plaatsing en verwijdering en wist de slotweergave direct. Kopieën van meerdere blokken komen in vrije blokken terecht zonder saves te overschrijven. Het menu ondersteunt atomair verplaatsen tussen slots, meervoudige selectie met □, de screensaver en sneeuw. Volledig formatteren van blok 0 schrijft de lijst met defecte sectoren (frames `16..35`) en een kopie van de `'MC'`-header (frame `63`).
- **Dynamische Game ID** koppelt elke `.cue` op SD voor OpenWirelessMC, MemCard PRO, SD2PSX en compatibele apparaten. PicoStation-memorycard (`PICO-00001`) blijft bovenaan. `[D] ..` gaat een map omhoog. De scrollpijlen zijn symmetrisch (5 px) en het PSone-contrast is verbeterd.
- **Controllertest.** Verbeteringen in de timing en toestandsmachine van `SIO0` stabiliseerden originele Sony-controllers, 8BitDo en BlueRetro. De BIOS-indeling toont digitale knoppen, analoge X/Y-positie, uitersten en drift. Wissel tussen digitaal en analoog en stuur elke trilmotor afzonderlijk aan, ook in digitale modus. Ondersteunt screensaver en sneeuw.
- **BIOS-controle.** Fast Boot wacht op de stopbevestiging, wist CD-ROM-IRQ’s, dempt de SPU-kanalen en het volume en reset de timers vóór de start. De ISO9660-hoofdmap mag 16 sectoren beslaan. Zowel de hoofdmap als `SYSTEM.CNF` wordt gelezen ongeacht hoofdletters, spaties en `;1`. Met `_heapLimit = 0x801F4000` blijft 48 KB vrij tot `$sp` voor de overgang van muziek via hoezen naar video.

### PicoPlayer 2.4

- **SoundScope** gebruikt gescheiden buffers in 320×240p NTSC / 320×256p PAL en bewaart de interface in 640×480i. Het wissen van de framebuffer (`GP0(02h)`), legen van de textuurcache (`GP0(01h)`), resetten van textuurvenster en masker (`GP0(E2h)`/`GP0(E6h)`) en opdelen van feedback zonder UV-omloop voorkomen toenemende onscherpte, verzadiging en zwarte strepen op echte hardware.
- Wachten op een nieuwe VBlank-flank houdt snelle patronen op 60 fps zonder horizontale beeldscheuren, ook bij 12 en 24. SPU-opname volgt de actieve bufferhelft met veilige time-outs. Verder zijn er exacte goniometrische tabellen en beveiliging voor **× + ↑/↓**.
- **FMV/MDEC.** Het oplossen van de raceconditie bij pauzeren en wisselen voorkomt vastlopers en wegvallende SD-kaarten bij alle discimages.

### PicoManager 2.6

Ongewijzigd en compatibel met PicoStation 2.8, PicoMenu 2.7 en PicoPlayer 2.4.

### Plannen ten tijde van de release (fase 4A)

De volgende ronde zou alfabetisch springen met L2/R2 aan de spellenlijst toevoegen. Voor Tools stonden 240p-beeldkalibratie, SPU-tests (links/rechts, tonen en sweep) en leesmetingen en diagnose tussen cd-romspeler en PicoStation op de planning.

## Release 2.6 — PicoStation 2.6 / PicoMenu 2.5.1 / PicoPlayer 2.2 / PicoManager 2.5

- **Kerstsneeuw.** Twee zachte lagen achter vensters in elk thema en over achtergronden. Het PicoStation-logo krijgt een kerstmuts bij opstarten, in het hoofdmenu, bij autostart en in Systeeminformatie. Standaard ingeschakeld. Wijzig via **△ → Instellingen → Laat het sneeuwen → Ja/Nee**. Opslag in `SD:/config.ini` is volledig compatibel met PicoManager 2.5.
- **PicoPlayer 2.2** decodeert de VLC-bitstream in software terwijl MDEC-DMA1-blokken en GPU-uploads lopen, in PiP en schermvullend (≤320 px in 24 bits, >320 px geschaald in 16 bits). Zo gaan bij zware FMV’s geen frames verloren.
- **PiP in hoge resolutie** buffert 40 kolommen (320 KiB, zo nodig 20) voor behoud van verhoudingen en scherpte bij 512/640 px. DMA3 (cd-rom) valt buiten DMA1 (MDEC-out), `DMA_DPCR` regelt de prioriteit en de SPU-FIFO van 64 bytes loopt leeg tussen uploads links en rechts. Dat voorkomt tikken in AKAO SPU-ADPCM.
- **640×480i** synchroniseert op het even veld om zwarte horizontale strepen bij de cursor en het bladeren te voorkomen. Muziek- en videorasters hebben een dubbel gebufferde screensaver die correct ontwaakt. De overgang muziek ↔ SoundScope verloopt zonder beeldfouten. IKI leest niet-uitgelijnde bytes veilig.
- **PicoMenu 2.5.1 en firmware 2.6** keren na PicoPlayer terug zonder dubbele pagina’s of onterecht lege mappen bij multitrackspellen. De RP2040 breekt een reset veilig af bij een time-out tijdens het stilleggen. Hoezen, cheats, BG en cfg worden afwisselend in twee buffers geladen. `PicoAudio` laat bij afsluiten via een callback de buffers leeglopen. `SCEx` is open-drain op PU-18 en push-pull op PU-8. Cheats staan bij aanvang uit, met bescherming tegen afgebroken paren en slides en sneltoetsen ←/→ en L2/R2.

## Release 2.5 — PicoStation 2.5 / PicoMenu 2.5 / PicoPlayer 2.1 / PicoManager 2.5

- **31,7 KB extra SRAM/heap.** Weinig gebruikte start-, koppel- en lijstcode verhuisde naar flash-XIP. Realtime Mechacon, `SubQ`, I2S, sector-/SD-lezingen, `readLastGame()` en `libhelix-mp3` bleven volledig in SRAM. Zo kwam ruimte vrij voor multitrack-CDDA met behoud van `CACHED_SECS=32`.
- **Autostart** bewaart en herstelt Fast Boot, Regular Boot of Cheats en het cheatmasker (`PICO_EXT_SET_LASTCHEATS`) via `lastgame.txt`. Vooraf laden gebeurt veilig buiten de I2S-lus.
- **PicoPlayer 2.1** introduceerde het vaste lichte PSone-raster op basis van PM-41, een horizontale L/R-meter die bij video verdwijnt, een geïntegreerd scanvenster, een voortgangsbalk en flikkervrij gedeeltelijk verversen op 640×480i.
- **SoundScope** heeft 24 patronen. SELECT kiest bij de eerste start een willekeurig patroon en keert netjes terug naar 640×480i. In deze versie bevroor △ de sporen, koos ○ een willekeurig patroon en wisselde □ van palet.
- **PiP in twee stappen** decodeert naar een buffer en tekent na de upload één vierhoek bij VBlank om beeldscheuren te voorkomen. Gekoppelde images sturen hun GameID naar de virtuele memorycard. Tijdens muziek, ook in SoundScope, herstart L1 eerst de huidige track voordat je terugspringt.
- **PicoManager 2.5** kiest PlayStation of PSone voor de speler en synchroniseert `config.ini`. De themanamen van het menu werden PlayStation, PSone, Midnight, OLED en Aangepast.

## Release 2.4 — PicoStation 2.4 / PicoMenu 2.5 / PicoManager 2.4

- **Direct starten via USB en regionale licenties.** `boot2` gebruikt `PICO_FLASH_SPI_CLKDIV=4` voor een betrouwbare USB-start op PU-8 en PU-18 zonder externe bootloader. Updates via `SD:/UPDATE/` blijven compatibel met de meegeleverde `bootloaderpicostation.uf2`. SCEA en SCEE tonen de oorspronkelijke regionale schermen. SCEI en Generic gebruiken de universele Japanse licentie.
- **Instellingen van PicoMenu 2.5 (△ in de hoofdmap)** toont opties en waarden in twee kolommen. Kies PS1 Fat, PSone Slim (3D-raster en contrasterende pulserende cursor), Midnight/OLED of Aangepast. Stel lijststijl, achtergrond indien beschikbaar, screensaver, X/O-wissel en algemene waarden voor Overclock/EDC/Bootsector in, los van keuzes per start. Sla atomair op in `SD:/config.ini` (`EXTENDED_SAVE_CFG`) of op de memorycard in slot 1 (`BIPICO-00001`), de automatische keuze zonder SD.
- **SD formatteren in PicoManager 2.4** voegt een schildknop toe voor uitsluitend verwisselbare schijven. Het vraagt zo nodig rechten via Windows UAC (exFAT en FAT32 >32 GB), Linux `pkexec` met controle op `exfatprogs` of macOS `diskutil`. De indeling is MBR + 4 MiB + exFAT (standaard) of FAT32 met clusters van 32/64 KB.
