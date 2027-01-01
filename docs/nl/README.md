[Português (BR)](../README.md) · [English](../en/README.md) · **Nederlands**

# PicoStation — Documentatie

Kies een handleiding per onderdeel of bekijk het [functieoverzicht](PROJECT_FEATURES.md).

| Onderdeel | Inhoud |
|---|---|
| [**PicoStation-firmware**](PicoStation-Firmware.md) | RP2040-kernen 0/1 en PIO, hardware- en SD-telemetrie, SDIO 2.9 (`/Dumps/`), kaart wisselen via het deksel (`Pin::DOOR` + `EXTENDED_SD_REMOUNT`), SPI/SD-correcties (`CMD12` na fouten bij `CMD18`, 24 MHz, schrijftime-out), 4 KB stack op Core 1, >33 KB heap, stabiliteit van RAM en Full Boot, 16 `.uf2`-varianten en compilatie |
| [**PicoMenu**](PicoMenu.md) | PS1-bediening, alfabetisch springen met L2/R2, Tools (SELECT) met memorycardback-ups op SD maken, herstellen en wissen, controllertest, 240p/256p-video, SPU-audio, cd-romtest, BIOS-dump, systeeminformatie, BOOTSEL-updater en credits. Instellingen (△), feestdagen (`snow=0\|1\|2` + `latest=2.9`), zeven talen, cheats (`.cht`) en screensaver |
| [**PicoPlayer en SoundScope**](PicoPlayer.md) | Ingebouwde 640×480i-speler in PU-20-stijl (PlayStation/PSone), MP3/WAV in `SD:/PicoPlayer/` met `index.pp`, hardwarematige FMV/MDEC in PiP of schermvullend, stabiele videowissels, veilig onderbreken via het deksel en 24 BIOS-achtige visualisaties in 320×240p/320×256p zonder beeldscheuren |
| [**PicoManager**](PicoManager.md) | Desktopversie 2.6.1 voor Windows, Linux en macOS. SD formatteren (standaard exFAT of FAT32), spellen en hoezen (`Dumps/` wordt overgeslagen), audio importeren en omzetten (VBR V0, 320k CBR, WAV), `index.pp`, feestdagen (`snow=0\|1\|2`) en behoud van `latest=` in `config.ini` |
| [**VirtualPicoStation**](https://github.com/Schickacka/VirtualPicoStation) | Bijbehorend project met HLE-emulatie van het PicoStation-ODE-protocol in PCSX-Redux voor tests op Windows |

## Hardware

- [A · Architectuur en revisies](hardware/DOC_A_ARQUITETURA_GERAL.md)
- [B · Onderdelen en pinbezetting](hardware/DOC_B_INVENTARIO_COMPONENTES.md)
- [C · Bedrading en soldeerpunten](hardware/DOC_C_MAPA_ELETRICO_PONTOS_SOLDA.md)
- [D · Protocollen en timing](hardware/DOC_D_PROTOCOLOS_E_TEMPORIZACAO.md)
- [E · Reverse-engineering](hardware/DOC_E_PROJETOS_ENGENHARIA_REVERSA.md)
- [F · Architectuur van PicoStation](hardware/DOC_F_ARQUITETURA_PICOSTATION.md)
- [G · Open vragen en werkbankcontroles](hardware/DOC_G_LACUNAS_TECNICAS_BANCADA.md)

De oorspronkelijke index noemt ook vijf bestanden die in deze revisie ontbreken. Hieronder staat wat erin zou staan.

| Bestand | Onderwerp |
|---|---|
| `PS1_NOTAS_DESENVOLVIMENTO.md` | Werkelijke VRAM-indeling, afspraken voor GPU/DMA/MDEC/cd/polling, tijdsbudgetten en controlelijst vóór wijzigingen als aanvulling op document D |
| `RP2040-PS1-EXPANSION.md` | Mogelijkheden van RP2040, PicoStation, gebruiksgemak, ODE PU7..PM41(2), PU8+PU18 |
| `PU-8-SUBREVISIONS.md` | 1-658-467-11..-42, EARLY/LATE, X302, IC304, CXD8514Q/CXD8561Q, PU8, `_OC` |
| `PU-18-SUBREVISIONS.md` | 1-664-537-11..-82, verschillen, DRAM, IC304/701, PU-8 + PU-18, `_OC`, PicoStation |
| `MOTHERBOARDS-PU8-PU18.md` | Vergelijking PU8/PU18, subrevisies, pinbezetting, FFC20 |

## Aanbevolen indeling van de microSD-kaart

```text
SD:/
├── config.ini              # Weergave, taal, knoppen, snow en latest voor PicoMenu
├── background.raw          # Optionele achtergrond van 320x240, 8 bpp uit PicoManager
├── Dumps/                  # Aangemaakt door firmware 2.9, verborgen in de spellenlijst
│   ├── BIOS/               # PS1-BIOS-dumps (512 KB, BIOS-dump)
│   └── MemoryCards/        # .mcr-back-ups (maken, herstellen, wissen)
├── PicoPlayer/             # Muziekbibliotheek van PicoPlayer
│   ├── index.pp            # Optionele inhoudsopgave met gedeelde hoezen uit PicoManager
│   ├── cover.cov           # Optionele maphoes (128x128, 8 bpp)
│   ├── 01. Musica.mp3      # MP3 (CBR/VBR tot 320 kbps) of WAV (16-bits, 44,1 kHz)
│   └── 01. Musica.cov      # Optionele trackhoes (128x128, 8 bpp)
└── Jogos/
    └── Meu Jogo/
        ├── Meu Jogo.cue    # Cuesheet van het spel
        ├── Meu Jogo.bin    # Data- en audiotracks (ook CDDA met meerdere tracks)
        ├── Meu Jogo.cov    # Optionele hoes (128x128, 8 bpp), mag ook een map hoger
        ├── Meu Jogo.cht    # Optionele GameShark-codes
        └── Meu Jogo.sbi    # Optionele LibCrypt-subkanaalgegevens voor PAL (.sbi / .lsd)
```

[← README](../../README.nl.md) · [PicoMenu-lader](../../picomenu/Readme.nl.md) · [Bouwgereedschap](../../tools/README.nl.md)
