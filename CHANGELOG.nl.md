[Português (BR)](CHANGELOG.md) · [English](CHANGELOG.en.md) · **Nederlands**

# Wijzigingslogboek — PicoStation

Dit bestand beschrijft de belangrijke wijzigingen in de PicoStation-firmware (RP2040), PicoMenu, PicoPlayer en PicoManager.

## Release 2.9 (2026-12-30)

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

## Release 2.7.1 / 2.7

- **PicoStation 2.7** verbeterde het koppelen bij een koude start (maximaal vijf pogingen, SPI Mode 0, tot acht keer `CMD0`), herkende het openen van het deksel (`Pin::DOOR`) en synchroniseerde kaartwissels (`EXTENDED_SD_REMOUNT`).
- **PicoMenu 2.6** kreeg meldingen voor een open deksel en een ontbrekende kaart. Zonder SD verdwenen □ PicoPlayer en de mogelijkheid naar `.ini` te schrijven. Ook kwamen er een memorycardsave (`BIPICO-00001`) met gekleurd Raspberry-pictogram en bediening met ←/→ in Instellingen.
- **PicoPlayer 2.2** stopte audio, video en screensaver veilig bij het openen van het deksel en gaf zonder SD-kaart uitleg in het Braziliaans-Portugees.
- **PicoManager 2.6 / 2.5** introduceerde de themakeuze voor PicoPlayer en SD formatteren (MBR + 4 MiB + exFAT / FAT32).
