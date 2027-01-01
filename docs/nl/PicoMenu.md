[Português (BR)](../PicoMenu.md) · [English](../en/PicoMenu.md) · **Nederlands**

# PicoMenu — Opensourcemenu voor PlayStation 1

[← Index](README.md) | [Firmware](PicoStation-Firmware.md) | [PicoPlayer →](PicoPlayer.md)

**PicoMenu** verschijnt zodra je de console aanzet. Het menu zit in de PicoStation-firmware en is geschreven in C/MIPS met `ps1-bare-metal`. Het beeld van `320×240p` gebruikt twee buffers. Je kunt spellen kiezen, cheats beheren, opties per spel wijzigen en PicoPlayer openen.

**De taal wijzigen** kan vanuit de hoofdmap met **△ → Taal → Nederlands → Opslaan**. Op de eerste regel staat elke taal in haar eigen spelling. In het Portugees heten de opties **Idioma** en **Salvar**. PicoPlayer volgt de keuze voor Nederlands, Engels of Braziliaans-Portugees. Bij andere menutalen blijft de speler Portugees.

## Bediening op het hoofdscherm

| Knop | Functie |
|---|---|
| ↑ / ↓ | Door de lijst bewegen. Houd ingedrukt om te herhalen. |
| ← / → of L1 / R1 | Vorige of volgende pagina |
| L2 / R2 | Naar de vorige of volgende beginletter springen. De huidige letter verschijnt in beeld. |
| ✕ (Openen) | Een map of de opties van het gekozen `.cue`-bestand openen |
| ○ (Terug) | Een map omhoog |
| □ | PicoPlayer openen vanuit de hoofdmap als er een SD-kaart is geplaatst |
| △ | Instellingen openen vanuit de hoofdmap |
| SELECT | Tools openen vanuit de hoofdmap |

> Wissel Openen (`actopen`) en Terug (`actback`) om of wijs andere knoppen toe via `config.ini` of **PicoManager**.

## Spelopties

Kies een `.cue`-bestand voor de volgende opties.

1. **Fast Boot** koppelt het spel, leest `SYSTEM.CNF`, stuurt de GameID naar de virtuele memorycard en start het spel rechtstreeks via de BIOS-kernel. De console hoeft niet opnieuw op te starten.
2. **Full Boot** (Regular Boot) koppelt het spel, stuurt de GameID en doorloopt bij het herstarten de volledige BIOS-procedure met de logo’s van Sony en PlayStation. Gebruik deze optie bij speciale beveiliging of afwijkende opstartschermen.
3. **Cheats** laadt het `.cht`-bestand van het spel en toont een interactieve lijst met GameShark-codes.
4. **PicoPlayer-media** koppelt de gekozen `.cue`-image zonder herstart. PicoPlayer 2.4 opent in videomodus om FMV/MDEC-streams van de disc af te spelen.
5. **Overclock** schakelt de hogere Mechacon-kloksnelheid voor deze sessie in of uit. Bij bekende incompatibele spellen blijft de normale snelheid actief.
6. **EDC-correctie** schakelt het in realtime opnieuw berekenen van EDC/ECC in of uit.
7. **Bootsectorherstel** past de licentie- en logosectoren (LBA `0..11`) aan zodat vertaalde spellen en spellen uit andere regio’s starten, ook op consoles met een Japans `SCEI`-BIOS.

## Tools (SELECT, PicoMenu 2.8)

Druk in de hoofdmap op **SELECT** voor het centrale venster Tools.

1. **Memorycardbeheer** (`pm_mcman.c` + `pm_mcbackup.c`)
   - De weergave in BIOS-stijl toont slot 1 en 2, pictogrammen, titels en bezette en vrije blokken. Het menu herkent plaatsing en verwijdering automatisch. Als je een kaart verwijdert, wordt het slot direct leeg weergegeven.
   - Bij kopieën van meerdere blokken zoekt het menu `N` vrije doelblokken. Net als het BIOS bouwt het de keten opnieuw op (`0x51`/`0x52`/`0x53` en XOR-controlesom). Bestaande saves blijven behouden.
   - Markeer met **□** meerdere saves om ze samen te kopiëren of atomair te verplaatsen. Wissel van slot met **←/→** en blader snel met **L1/R1**.
   - Via de acties van het actieve slot kun je back-ups maken, herstellen en wissen als `.mcr`-bestanden in `SD:/Dumps/MemoryCards/`. Het menu controleert de directorystructuur vooraf en schrijft eerst de gegevens en als laatste de directory.
   - Formatteren herschrijft heel blok 0, inclusief de `'MC'`-header, vrije vermeldingen, de lijst met defecte sectoren (frames `16..35`) en de reservekopie van de header (frame `63`).
   - **Spel laden (△)** opent de SD-kaart (`[D] ..` gaat een map omhoog, met symmetrische pijlen van 5 px). Stuur de Game ID van een `.cue` naar OWMC, MemCard PRO of SD2PSX. De vaste eerste optie **PicoStation-memorycard** herstelt `PICO-00001`.
   - Ondersteunt de screensaver, feestdagen en alle zeven menutalen, met aangepast contrast voor het PSone-thema.

2. **Controllertest** (`pm_padtest.c`) gebruikt een BIOS-indeling en stabiele `SIO0`-uitlezing voor originele Sony-controllers en draadloze adapters (8BitDo, BlueRetro). Test de D-pad, actieknoppen, L1/L2/R1/R2, Start/Select, L3/R3, beide sticks (X/Y, min./max. en drift), de wissel tussen digitaal en analoog en beide trilmotoren afzonderlijk, ook in digitale modus. De screensaver en feestdageffecten werken hier ook.
3. **Videotest 240p/256p** (`pm_vidtest.c`) herkent NTSC/PAL en toont schermvullende kalibratiepatronen voor raster en overscan, SMPTE-kleurbalken, grijstinten en PLUGE, dambord en scherpte, schaduw en scrollen. De legenda toont per patroon alle actieve knoppen.
4. **SPU-audiotest** (`pm_sputest.c`) biedt vijf onafhankelijke tests voor links/rechtsbalans, een sinustoon, een frequentiesweep, witte ruis en achtstemmige ADSR. De actieve test is gemarkeerd en toegelicht. Bij afsluiten wordt het geluid netjes gedempt.
5. **Cd-romtest** (`pm_cdbench.c`) meet continu streamen op 1× en 2× en korte en lange zoektijden. De test controleert de integriteit en toont referentiewaarden die op echte PU-8- en PU-18-borden zijn bepaald.
6. **BIOS-dump** (`pm_biosdump.c`) kopieert het volledige BIOS van 512 KB naar `SD:/Dumps/BIOS/` en toont versie, regio en CRC32. Vereist firmware 2.9 of hoger.
7. **Systeeminformatie** (`pm_sysinfo.c`) toont PS1-gegevens (BIOS, datum, model, CRC32, GPU, Mechacon, RAM/VRAM), actuele RP2040-metingen (versie 2.9, bord, overclock, SCEX, klok in MHz, temperatuur in °C en SD-gebruik) en `Menu 2.8 / Player 2.4`. Ga terug met ○.
8. **Systeemupdate (BOOTSEL)** zet de RP2040 in de USB-bootloadermodus (`RPI-RP2`) zonder dat je de console hoeft open te maken.
9. **Credits** toont de medewerkers en licenties van PicoStation 2.9, PicoMenu 2.8 en PicoPlayer 2.4. Ga terug met ○.

### Screensaver tegen inbranden (dvd-effect)

Na de ingestelde wachttijd (standaard 60 seconden) wordt het scherm zwart (`RGB 0,0,0`) en kaatst het gekleurde PlayStation-logo langs de randen. Elke knop brengt het menu direct terug. Stel de wachttijd in of schakel de screensaver uit (`screensaver = 0`) via `config.ini` of PicoManager.

## Cheats (`.cht` / GameShark)

Plaats een `.cht`-bestand met dezelfde basisnaam naast de bijbehorende `.cue`, bijvoorbeeld `Meu Jogo.cht`. **Alle cheats staan aanvankelijk uit**, net als in de emulator. Zo overschrijven alternatieve blokken elkaar niet bij elke VBlank. Autostart met een opgeslagen masker herstelt de vorige selectie.

- **↑/↓** kiest een code. **←/→** zet die code uit of aan. **L2/R2** zet alle codes uit of aan.
- **✕** start het spel met de ingeschakelde codes in de VBlank-hook van GameShark. **○** sluit het menu.

## Hoezen, achtergronden en instellingen

### Spelhoezen (`.cov`)

Geïndexeerd, **128×128 pixels, 8 bpp** (512 B BGR555-palet + 16.384 B pixels = 16.896 B). Plaats `Meu Jogo.cov` naast de map `Meu Jogo/` of in die map met dezelfde basisnaam als het `.cue`-bestand. PicoManager zet `.png`/`.jpg`/`.webp` automatisch om naar `.cov`.

### Achtergrond (`SD:/background.raw`)

Geïndexeerd, **320×240 pixels, 8 bpp** (512 B palet + 76.800 B pixels = 77.312 B). Zet `wallpaper = 1` in `SD:/config.ini` of gebruik het tabblad Instellingen in PicoManager.

### `SD:/config.ini`

```ini
background     = 080828
frame          = 3141C5
filelist       = 222662
cursor         = 4C5EF0
text           = FFFFFF
style          = 0        ; 0 = lijst met hoes rechts | 1 = alleen lijst
wallpaper      = 0        ; 0 = thema | 1 = SD:/background.raw
actopen        = 14       ; knopbit Openen (14 = X, 13 = O)
actback        = 13       ; knopbit Terug (13 = O, 14 = X)
lang           = 8        ; 0=EN, 1=DE, 2=ES, 3=FR, 5=IT, 8=PT-BR, 11=NL
screensaver    = 60       ; seconden (0 = uit)
theme          = 0        ; 0 = PlayStation | 1 = PSone | 2 = Midnight/OLED | 3 = Aangepast
opt_overclock  = 1        ; standaard voor overclock (1 = aan, 0 = uit)
opt_edc        = 1        ; standaard voor EDC-correctie
opt_bootsector = 0        ; bootsectorherstel (standaard aan bij SCEI-BIOS)
snow           = 2        ; 0 = uit | 1 = Kerst (sneeuw + muts) | 2 = Nieuwjaar (vuurwerk)
latest         = 2.9      ; buiten CRC32, activeert het standaardeffect eenmaal na update
save_target    = 0        ; 0 = SD (config.ini) | 1 = memorycard (slot 1)
```

## Compatibele accessoires

- **OpenWirelessMC (OWMC), MemCard PRO en SD2PSX** ontvangen vóór het starten de GameID (`0x81 0x21`) op poort 1 en 2. Zo wisselt het virtuele memorycardkanaal automatisch.
- **BlueRetro en draadloze controllers.** Het uitlezen van `SIO0` wacht tot GPU-DMA klaar is (`waitForDMADone()` + `waitForGP0Ready()`). Zo voorkom je busruis en onbedoeld trillen in menu’s.

## PicoMenu bouwen

Gebruik `mipsel-none-elf-gcc`, `cmake`, `ninja` en `mkpsxiso`. Activeer een Python-omgeving met de afhankelijkheden uit `ps1-bare-metal/tools/requirements.txt`. De laatste opdracht vervangt het lokaal meegeleverde menu. Je kunt ook `PICOSTATION_MENU_BIN` naar de gewenste regionale build laten wijzen, bijvoorbeeld `picomenu/build/picostation-menu-scee.bin`.

```sh
cd picomenu
cmake -B build -G Ninja
cmake --build build
cp build/picostation-menu.bin ./picostation-menu.bin
```

## Instellingen (△) en opslaan op de memorycard (PicoMenu 2.8)

**Kaart wisselen.** Open het deksel (`Pin::DOOR`) terwijl de console aanstaat. Wacht op de melding dat de microSD-kaart veilig is ontkoppeld voordat je wisselt. Na het sluiten probeert de firmware de kaart met oplopende tussenpozen te koppelen. PicoMenu wacht op de nieuwe `"LST1"`-lijst. Zonder kaart verschijnt **Geen SD-kaart**. Het menu verbergt en blokkeert □ PicoPlayer, werkt de telemetrie bij en schakelt de achtergrond uit tot de kaart terug is. De mediakiezer vraagt je een kaart te plaatsen en het deksel te sluiten.

Druk in de hoofdmap op **△**. De twee kolommen tonen de instelling en de waarde. Wijzig de waarde met **←/→**. Pijlen in de themakleur tonen de beschikbare richtingen en verdwijnen bij één optie. Bij het verlaten van het menu krijg je een waarschuwing voor niet-opgeslagen wijzigingen. De screensaver werkt ook in dit venster.

- **Thema** — PlayStation (blauwe PU-20-ringen), PSone (vaste grijstint van PM-41, vierkant raster en contrastrijke cursor), Midnight/OLED of Aangepast. **PicoPlayer-thema** — PlayStation of PSone.
- **Feestdagen** — Uit (`snow=0`), Kerst (`snow=1`, twee lagen sneeuw achter vensters en een kerstmuts op het PicoStation-logo) of Nieuwjaar (`snow=2`, vuurwerk achter het menu). De eerste start na de update naar 2.9 activeert eenmalig Nieuwjaar en slaat `latest=2.9` buiten CRC32 op. Latere handmatige keuzes blijven bewaard.
- **Lijstweergave** — Lijst met hoes of Alleen lijst. **Achtergrond** verschijnt alleen als `SD:/background.raw` bestaat.
- **Screensaver** — Uit (0), 30, 60, 120 of 300 s. **Autostart** — Uit, 3, 5 of 10 s. Herstelt Fast Boot, Full Boot of Cheats uit de vorige sessie.
- **Bevestigen/terug** — Westers (X/O) of Oosters (O/X). **Opstartinstellingen** — Overclock (verborgen in standaardfirmware zonder `_OC`), EDC-correctie en Bootsectorherstel. Een wijziging bij een spel geldt alleen voor die ene start.
- **Opslaan op** — SD (config.ini, standaard, direct opstarten) of Memorycard (slot 1). Zonder SD-kaart staat de keuze vast op slot 1 en verdwijnen de pijlen. Het menu weigert dan naar `.ini` te schrijven en meldt geen onterecht succes. Ontbreekt ook de memorycard, dan volgt een foutmelding.

### Details over opslag en opstarten

- **PicoPlayer afsluiten.** `PP_EXIT` leegt de sectorcache. De maplader controleert `"LST1"`-pagina’s op duplicaten. Dat voorkomt dubbele pagina’s en onterechte meldingen over lege mappen bij spellen met meerdere tracks.
- **Virtuele kaart `PICO-00001` en fysieke save `BIPICO-00001`.** Bij het starten verstuurt het menu `sendGameID("PICO-00001")` binnen 2 ms. PSXMemCard, SD2PSX, MemCard PRO en OWMC koppelen het kanaal op de achtergrond. Bij opslag op SD slaat het menu het lezen van de memorycard over. Bij slot 1 of starten zonder SD leest en schrijft het een geldige PS1-save van één blok (8 KB, `PicoStation Config`), met een gekleurd Raspberry-pictogram van 16×16, de volledige titel `Configurações do PicoStation` en CRC32-controle.
- **Atomair schrijven naar `SD:/config.ini`.** Via `EXTENDED_SAVE_CFG` schrijft Core 1 `config.tmp`, roept `f_sync()` aan, controleert het bestand en hernoemt het atomair naar `config.ini`. `rev`, `crc32`, `snow` en `latest` sluiten aan op PicoManager 2.6.1.
- **Fast Boot en Full Boot (2.7/2.8).** Fast Boot wacht op de stopbevestiging van het station, wist CD-ROM-IRQ’s, dempt de SPU en zet de timers op nul voordat het spel start. In 2.8 wacht Full Boot met een veilige time-out op `INT3` + `INT2` van `CDROM_CMD_STOP` vóór `PICO_EXT_HARD_RESET`. Bij terugval op een zachte reset wordt de SPU gedempt en worden de timers gewist. De uitzonderingen voor overclock gebruiken het werkelijke spelpad.
- **ISO9660 en geheugen.** Bij het lezen van de hoofdmap (maximaal 16 sectoren) worden spaties, verschillen in hoofdletters en het achtervoegsel `;1` geaccepteerd. Dat geldt ook voor `SYSTEM.CNF`. `_heapLimit` staat op `0x801F4000`. Dat laat 48 KB stackruimte tot `$sp`.
- **Beeldcorrecties.** De achtergrond is ondoorzichtig en de rechterstrook van de textuur wordt ververst. Sneeuw laat geen sporen of ophopingen achter. De titel van Systeeminformatie is wit en goed leesbaar in het PSone-thema.

[← Firmware](PicoStation-Firmware.md) | [Index](README.md) | [PicoPlayer & SoundScope →](PicoPlayer.md)
