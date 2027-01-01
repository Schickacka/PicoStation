[Português (BR)](../../hardware/DOC_E_PROJETOS_ENGENHARIA_REVERSA.md) · [English](../../en/hardware/DOC_E_PROJETOS_ENGENHARIA_REVERSA.md) · **Nederlands**

# Document E — Reverse-engineeringprojecten, modchips, ODE’s en randapparatuur voor de PS1

> Technische vergelijking op basis van `psdevwiki.com/ps1/*`, `psx-spx.consoledev.net`, `consolemods.org/wiki/PS1:*`, `github.com/x-station`, `github.com/paulocode/picostation`, `github.com/megavolt85/picostation`, `github.com/tzmwx/PICOSTATION-PU8-PU18`, `github.com/kalymos/PsNee`, `github.com/postal2201/PSNee_V8`, `github.com/dangiu/PicoMemcard`, `github.com/darthcloud/BlueRetro`, `github.com/brad-lin/FreePSXBoot` en lokaal onderzoek van `PicoStation-main`.

---

## 1. Typen modchips (omzeilen van wobble `SCEx` en BIOS-patches) `[ONDERBOUWD]`

Klassieke modchips behouden het optische loopwerk. Ze wekken het digitale authenticatiesignaal `"SCEA"`/`"SCEE"`/`"SCEI"` (250 bps) op en/of passen tijdens gebruik een *patch* toe op de bus van de boot-ROM.

| Project | Hardware | Geschikte revisies | Signalen / Aansluitpunten | Stealth / Werking | Beperkingen / Opmerkingen |
|---|---|---|---|---|---|
| **Old Crow** (1997) | `Z8` / `PIC16C54/84` / `PIC12C508` (4 draden) | `PU-7..PM-41` *(gedeeltelijk bij vergrendelde BIOS-versies)* | `VCC`, `GND`, `DATA (SCEx)`, `GATE` (`PU-7/8`) | Voortdurende blinde injectie van `SCEx` zonder `DOOR`/`SQCK` | **Geen stealth**. Wordt herkend door spellen met modchipdetectie (`19h,04h/05h`). Leg bij originele discs `GATE` aan massa om conflicten te voorkomen `[BEVESTIGD]`. |
| **Mayumi v4** | `PIC12C508` / `509` / `12F629` | **`PU-18` en later** (**incompatibel met `PU-7`/`PU-8`**) | `VCC`, `GND`, `DATA`, `XLAT`, **`CLK` (`4.23 MHz` MechaCon)**, `DOOR`/`WFCK` | Gebruikt de HC05-klok (geen drift van de RC-oscillator) en bewaakt `XLAT` om `SCEx` na het opstarten uit te schakelen `[BEVESTIGD]` | Vereist twee timingprofielen voor `PU-18/20`. Werkt niet op `PU-7/8` vanwege de klok van `X302` op `4.000 MHz` `[BEVESTIGD]`. |
| **MM3** | `PIC12F629` / `12C508` | **`PU-7`..`PM-41`** (gedeeltelijke stealth op `PU-7/8`) | `VCC`, `GND`, `DATA`, `GATE`/`WFCK`, `DOOR`, `RESET` | Mayumi v4 met de **interne PIC-oscillator** (geen HC05-klokdraad, optie met vier draden zonder stealth) `[BEVESTIGD]` | Baudrate minder nauwkeurig dan bij een externe klok. Op `PU-7/8` is stealth niet 100% ongevoelig voor temperatuurschommelingen `[ONDERBOUWD]`. |
| **OneChip** | `PIC12C508` / `12F629` | **PAL PSone (`SCPH-102`)** exclusief | `DATA`, `WFCK`, **`BIOS D2/A18` (ROM patch)** | MM3 + *BIOS-patch tijdens gebruik* (dwingt bij het lezen van de boot-ROM een bit af voor JP/US-spellen) `[BEVESTIGD]` | Geen moduswissel via Reset (de PSone mist de aparte draad van de Fat). Voor kleur op PAL-tv’s is een DFO/NTSC-fix nodig `[BEVESTIGD]`. |
| **PsNee (`v7`/`v8`)** | `ATtiny25/45/85` *(zonder BIOS-patch)*, **`ATmega328/168/32U4`**, `CH32V003`, `RP2040` (`kalymos` / `postal2201`) | **`PU-7`..`PM-41(2)`** *(universeel)* | `VCC`, `GND`, `DATA`, `GATE`/`WFCK`, **`SQCK` + `SUBQ`**, optioneel **`BIOS Ax/Dx` + `RESET`** (8–10 draden) | **100% stealth op `PU-7/PU-8`**. Decodeert **SubQ in realtime** via `SQCK`/`SQSO` en injecteert `SCEx` alleen in het opstartgebied. **Alle I/O gaat naar Hi-Z** tussen injecties om RF-ruis te voorkomen op `PM-41(2)` `[BEVESTIGD]` | `ATmega328` vereist `BOD = 2.7V` en **ISP**-programmering zonder bootloader vanwege de strikte timing van de BIOS-patch (`H:DF, L:EE/FF` in `PSNee_V8`) `[BEVESTIGD]`. |
| **Chipless (`psx-spx`)** | 0 IC’s (2 diodes + jumper op de print) | Prototype / alleen `PU-22+` (`[ONDERBOUWD]`) | `SCEx` / `GND` / handmatige pull `[ONDERBOUWD]` | Alleen historisch vermeld als handmatig opstarten via doorverbonden pinnen | Geen stealth of automatische ondersteuning voor spellen met modchipdetectie. |

---

## 2. Architecturen van PS1-ODE’s (`xStation`, `PSIO`, `MODE`, `ArcStation`, `PicoStation`) `[ONDERBOUWD]`

In het cd-romsignaalpad van de PS1 zijn **drie elektrische interfaces** geschikt om signalen te onderscheppen en de disc te emuleren.

```mermaid
flowchart LR
    A["1. Analoge RF<br/>Laser Pick-up / RF-Amp<br/>(ArcStation: emuleert RF EFM)"] --> B["2. Digitale DSP <-> Decoder<br/>DA15, DA16, LRCK, C2PO, SQSO, SENS<br/>(xStation, MODE, PicoStation)"]
    B --> C["3. CPU-bus SBUS<br/>/CS5, /IRQ2, D0..D7 via PIO<br/>(PSIO + Switch Board)"]
```

| ODE-project | Architectuur / MCU / FPGA | Interface | Ondersteunde modellen / borden | Behoudt loopwerk? | Soldeerwerk | Voor- en nadelen en gedocumenteerde details |
|---|---|---|---|---|---|---|
| **xStation** (`@ramapcsx2`) | **ESP32 (WROOM-32)** + hulplogica | **2 (DSP ↔ Decoder)**: I²S + SubQ + SENS + `SCEx` | `PU-7`, `EARLY-PU-8`, `LATE-PU-8`, `PU-16` (`tzmwx`), **`PU-18`** | Nee | QSB + losmaken van **4 pinnen** (`PU-7/8`) of **8 pinnen** (`PU-18`) + passieve onderdelen verwijderen + draad `APLL`/`IO` | Gebruikt de originele Sony-chips `CXD1815Q` en `MC68HC05` voor zeer nauwkeurige emulatie (`DMA3`, echte HC05-timing), geen DRM. Alleen voor borden met een toegankelijke externe DSP-bus `[BEVESTIGD]`. |
| **PicoStation** (`paulocode` / `megavolt85` / onze fork) | **Raspberry Pi Pico (`RP2040` / `RP2350` + PIO/PWM/DMA)** | **2 (DSP ↔ Decoder)** — zelfde 20p-QSB als xStation | `EARLY-PU-8`, `LATE-PU-8`, **`PU-18`** *(werkt in de praktijk niet op `PU-16` volgens `tzmwx`)* | Nee | Zoals bij xStation (`QSB + FFC 20p`) of fly-wire (`tzmwx`). `RC5` gebruikt ook `GPIO 3` voor de HC05-klok | Zeer goedkoop, open source (Apache 2.0 in `src/`, `RC5` heeft gesloten binaries in `releases/RC5/`). Compatibiliteit in ontwikkeling. Vereist **exFAT** (megavolt85). Let op de **afwijking `+0.092%` (`67.8 MHz`)** en **RP2040-spanning `3.3V`** `[BEVESTIGD]`. |
| **MODE** (`Terraonion`) | FPGA / SoC | **2 (DSP ↔ Decoder)** | `PU-7`, `PU-8`, `PU-18` (zelfde QSB-serie als xStation) | Nee | Zoals bij xStation | Ondersteunt SATA-schijven en SD. Duur, gesloten firmware met DRM en eerdere problemen met haperende CD-DA op de PS1 (`consolemods`) `[BEVESTIGD]`. |
| **PSIO** (`Cybdyn`) | FPGA + ARM in PIO-cartridge + Switch Board | **3 (`SBUS /CS5, /IRQ2`)** | **`PU-7`..`PU-22`** officieel (`PU-23`/PSone met veel soldeerwerk) | **Ja** (wisselen tussen echte cd en SD) | Monteer Switch Board op `CN103` PIO + onderbreek 3 sporen (`/CS5`, `/IRQ2`, `SBEN`) | Onafhankelijk van externe `CXD1815Q` (emuleert de volledige controller en HC05). Problemen met hardwaregevoelige spellen (bijv. `Vib Ribbon`), firmware met DRM en bezet de PIO-poort `[BEVESTIGD]`. |
| **ArcStation** | FPGA / snelle DAC | **1 (Pickup RF / analoge EFM)** | **Alle (`PU-7` t/m `PM-41(2)`)** | Nee (vervangt de lasermodule, plug-and-play) | **Geen soldeerwerk** (stekker in connector `CN701/CN702` + FFC) | Enige soldeervrije ODE die werkt met `PU-20..PM-41(2)`. VMC op de Fat, duur en lastig verkrijgbaar `[ONDERBOUWD]`. |

### Ontwikkeling van de PicoStation-branches (`[BEVESTIGD]` via lokale repositories en GitHub)
1. **`paulocode/picostation` (2022–2024, gearchiveerde C-code)** — Proefversie in zuiver C met één vast image `UNIROM.bin/.cue`. Instabiel bij meerdere tracks, aanvankelijk onbetrouwbare `SCEx` (latere patch van `OldBoredEE`), afhankelijk van `picostation_pcb` (`LM78M05` + `1N5819`).
2. **`megavolt85/picostation` (2025+, C++, stabiliteit en exFAT)** — Herschreven in C++ met de CUE-parser van `PCSX-Redux`, SD-SPI-driver `carlk3` op `30 MHz`, menulader (`DirectoryListing`), **SRAM-cache van 32 sectoren**, kritieke functies in SRAM (`__time_critical_func`) en gesloten `RC5` binaries (`PU8`, `PU18`, `PU8_OC`, `PU18_OC`, varianten `_SCEA`/`_SCEE`/`_SCEI` en `_fast`). Zoals beschreven in `DOC_F`, `RC5` introduceerde PWM op `GPIO 3` (HC05 klok `3.988 MHz`/`4.238 MHz`), `UART1` op `GPIO 4` (258.6 bps 8N1→patch 8N2) en een dynamische OC-modus (`6.46 MHz`/`7.53 MHz`), maar ook een fout in de zoneberekening (`sectorMax=333000 -> cur_zone=14`).
3. **`tzmwx/PICOSTATION-PU8-PU18`** — Beschrijft **directe bedrading (*fly-wire*) zonder QSB** voor `PU-8` en `PU-18`. Adviseert om `DOOR` aan te sluiten om bij tests een gesloten klep te simuleren en meldt uitval bij `PU-16 SCPH-5903`.
4. **Onderzochte lokale fork (`PicoStation-main`)** — Combineert de C++-basis met kritieke patches uit `HANDOFF.md` en `docs/source-changes.patch`. Optionele SubQ CRC-16 CCITT (`PICOSTATION_SUBQ_CRC`), nauwkeurige bit-banging van `SCEx` op **250.0 bps 8N2** geïnverteerd, hysterese `17` en correcties voor zoekstatus en zone-indeling in `drive_mechanics.cpp`/`cmd.cpp` (zie `DOC_F`).

---

## 3. Andere relevante reverse-engineeringprojecten (`[BEVESTIGD]` / `[ONDERBOUWD]`)

- **Opensource-memorycards en exploits (`PicoMemcard`, `MemCard Pro`, `FreePSXBoot`, `tonyhax`, `UniROM`)**
  - **`PicoMemcard` / `PicoMemcard+` (`dangiu`)** — RP2040 met PIO op SPI-bus `SIO0` (`~250 kHz`, pinnen `1,2,4,5,6,7,9`, zonder `3=+7.5V` en `8=/IRQ10`). **Belangrijke waarschuwing** — Sluit de Pico zonder isolatie of diode nooit tegelijk op USB en de PS1 aan. Dit kan de PS1-bus van `3.5V` of de regelaar beschadigen! Slaat blokken van 128 KB op in intern flashgeheugen of op microSD (`PicoMemcard+`) en kan tussen virtuele kaarten wisselen.
  - **`MemCard Pro` / protocol `GameID` (`0x81`, subcommando `0x20`/`0x21`)** — ODE’s (`xStation`, `PSIO`, toekomstige PicoStation-uitbreidingen) sturen de **Game ID (bijv. `SLUS_00123`)** via bus `SIO0` met het fabrikantspecifieke commando **`0x21`** voor automatische selectie van een virtuele kaart. Het `FreePSXBoot` protocol benut een fout in de controle van de slot- of bestandssysteemindex in de memorycardroutine van het BIOS (ontbrekende grenscontrole in register/stack) om zonder modchip willekeurige code uit te voeren vanuit het memorycardslot `[ONDERBOUWD]`.
  - **`tonyhax` / `tonyhax international`** — Exploits in opgeslagen spellen + *Secret Unlock* (`50h..56h` op niet-Japanse BIOS/HC05 `vC1+`) + *CD swap* om beveiliging zonder extra hardware te omzeilen.
- **Controlleradapters (`BlueRetro` — `darthcloud`, `BlueMemCard` — `ChrispyNugget`)**
  - **ESP32** (`SPI/GPIO` met lage latentie emuleert protocol `SIO0` LSB-first `0x01`/`0x42`/`0x43`, DualShock `5A73h`, muis `5A12h`, Multitap `5A80h`) voor maximaal 4 gelijktijdige Bluetooth-controllers. `BlueMemCard` combineert `BlueRetro` + `PicoMemcard` in één interne printmodule of cartridge.
- **Digitale HDMI-opname en S/PDIF-audio (`PS1Digital` / `RetroGEM`, `Pep Audio 1.2`)**
  - **`PS1Digital` (`black-dog.tech` / `RetroGEM`)** — Specifiek voor **`PU-18` en `PU-20`** (`CXD8561xQ` 208p). Takt alle 24 digitale RGB-bits rechtstreeks af (`DAC.R0..7, G0..7, B0..7`, pinnen `160..189`), `PCK` (`199`), `/HSYNC` (`159`), `/VSYNC` (`158`), I²S-audio + **geïntegreerde `PSNee` en `IGR` (In-Game Reset)** op een flexprint die over de GPU/DAC is gesoldeerd `[BEVESTIGD]`.
  - **`S/PDIF Mod` (`Pep Audio 1.2` / `TheRetroChannel PIO Adapter`)** — Leest `DATA`, `BCK (BCLK)`, `LRCK`, `MCLK` (van SPU/DAC `IC402` of van pinnen `32/33/66/67` van parallelle poort `CN103` op `PU-7..PU-20`) en zet dit om in een optisch TOSLINK-signaal (`TX178A`) met voeding van `+5V` `[BEVESTIGD]`.
- **CPU-overklokmod (`ConsoleMods`)** — Vervangt de klok van `67.7376 MHz` op de CPU (`CPU = 33.8688 MHz`) op ingang **`IC103.4` (`CRYSTALP`, losgemaakte pin)** door een 4-polige oscillator zoals `80 MHz` (`CPU = 40 MHz`, houd de klokken gescheiden of let op de deling `÷0x600` voor audio en cd bij verwijdering van `X101`!) `[BEVESTIGD]`.
