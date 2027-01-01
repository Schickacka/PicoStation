[Português (BR)](../../hardware/DOC_A_ARQUITETURA_GERAL.md) · [English](../../en/hardware/DOC_A_ARQUITETURA_GERAL.md) · **Nederlands**

# Document A — Architectuur en revisies van de Sony PlayStation 1 (PS1 / PSone)

> **Betrouwbaarheid van de gegevens**
> - `[BEVESTIGD]` — Expliciet vermeld in de geraadpleegde primaire bronnen (`psx-spx.consoledev.net`, `psdevwiki.com/ps1/*`, `consolemods.org/wiki/PS1:*`, aangehaalde schema’s en datasheets, officiële handleidingen van `x-station/xstation-releases`, het schema van `paulocode/picostation_pcb.kicad_sch` of de broncode van `PicoStation-main`).
> - `[ONDERBOUWD]` — Meerdere onafhankelijke technische bronnen komen overeen (bijvoorbeeld `psx-spx` + `psdevwiki` plus praktijkmetingen en handleidingen).
> - `[AFGELEID]` — Afgeleid uit de ontwikkeling van de serie, pinbezetting of schema’s als er voor die revisie geen aparte tabel is.
> - `[ONBEKEND]` — Ontbreekt in de geraadpleegde documenten of is daarin niet geverifieerd (zie ook `DOC_G`).

---

## 1. Systeemarchitectuur en vier generaties cd-romhardware

Van `PU-7` tot `PM-41(2)` gebruikt de PlayStation 1 dezelfde processorkern. De MIPS R3000A RISC-CPU (`LSI CW33300` + `COP0` + `COP2/GTE` + `MDEC` + zevenkanaals DMA-controller) communiceert met `Main RAM` via een eigen 32-bits bus en met de `GPU` via de parallelle 32-bits `VBUS`. De `BIOS`, de `SPU`, het `CD-ROM`-subsysteem en de uitbreidingspoort (`PIO`) delen de 16/8-bits systeembus `SBUS` `[BEVESTIGD]`.

Tussen 1994 en 2004 bracht Sony de beeld- en geluidsverwerking en vooral het **cd-romsubsysteem** in vier stappen op minder chips onder. De generatie bepaalt waar een **ODE** als `PicoStation` of `xStation` de digitale I²S- en subcodebussen kan aftakken `[BEVESTIGD]`.

```mermaid
flowchart TD
    subgraph Core["Kern (alle revisies)"]
        CPU["IC103 CPU (CXD8530xQ / CXD8606xQ)<br/>MIPS R3000A 33.8688 MHz + GTE + MDEC + DMA"]
        RAM["Main RAM 2 MB<br/>(4x28p PU-7..PU-18-21 of 1x70p PU-18-31+ / PSone)"]
        BIOS["IC102 BIOS ROM 512 KB (40p / 32p)<br/>(PU-16 VCD: 44p 1 MB)"]
        GPU["IC203 GPU (160p CXD8514Q of 208p CXD8561xQ/CXD9500Q)"]
        VRAM["VRAM 1 MB<br/>(2x64p Dual-Port, 1x100p SGRAM of On-Chip PM-41-61+)"]
        SIO["SIO0 (Controllers / MemCard) & SIO1 (Serial Fat)<br/>CN103 PIO 68p (PU-7..PU-22)"]
        CPU <-->|"RAM Bus 32-bit"| RAM
        CPU <-->|"VBUS 32-bit + DMA2"| GPU
        GPU <--> VRAM
        CPU <-->|"SBUS 16/8-bit"| BIOS
        CPU <--> SIO
    end

    subgraph Gen1["Cd-generatie 1: PU-7, PU-8, PU-16"]
        G1_RF["RF Amp + Servo<br/>IC702 CXA1782BR (48p)"]
        G1_DSP["CD DSP<br/>IC309 CXD2516Q (PU-7)<br/>CXD2510Q (PU-8/PU-16)"]
        G1_DEC["CD Decoder + FIFO<br/>IC305 CXD1199BQ / CXD1815Q"]
        G1_HC05["Mechacon IC304<br/>80p HC05L16 / 52p HC05G6<br/>Clock: X302 4.000 MHz"]
        G1_SPU["IC308 SPU CXD2922Q / CXD2925Q<br/>+ IC310 512KB + IC402 AK4309VM"]
        G1_RF --> G1_DSP -->|"DA15/16, LRCK, C2PO (PicoStation TAP)"| G1_DEC
        G1_HC05 <-->|"XLAT, CMD, SENS, SCOR, SQCK/SQSO"| G1_DSP
        G1_HC05 <--> G1_RF
        G1_DEC -->|"CD Audio / SBUS"| G1_SPU
    end

    subgraph Gen2["Cd-generatie 2: PU-18"]
        G2_RF["Aparte RF-versterker<br/>IC703 CXA1791N (20p)"]
        G2_DSP["CD DSP + Servo<br/>IC701 CXD2545Q (100p)"]
        G2_DEC["CD Decoder + SRAM<br/>IC305 CXD1815Q + IC303"]
        G2_HC05["Mechacon IC304 (52p HC05G6)<br/>Clock 4.2336 MHz van IC701.68"]
        G2_SPU["IC308 SPU CXD2925Q + IC310"]
        G2_RF --> G2_DSP -->|"I2S / C2PO (8 losgemaakte pinnen)"| G2_DEC
        G2_HC05 <--> G2_DSP
    end

    subgraph Gen3["Cd-generatie 3: PU-20"]
        G3_RF["RF Amp CXA2550N (20p)"]
        G3_COMBO["IC720 CXD1817R (144p)<br/>DSP + Servo + Decoder + SRAM 32KB on-chip"]
        G3_HC05["IC304 HC05G6 (4.2xxx MHz van IC720)"]
        G3_SPU["IC308 CXD2925Q + IC310"]
        G3_RF --> G3_COMBO <--> G3_HC05
    end

    subgraph Gen4["Cd-generatie 4: PU-22, PU-23, PM-41, PM-41(2)"]
        G4_RF["IC723 CXA2575N-T4 (20p)<br/>RF Matrix (SCEx data op SPU.42)"]
        G4_COMBO["IC732 CXD2938Q (208p)<br/>of CXD2941R (176p PM-41(2) met SPU_RAM on-chip)<br/>DSP + Servo + Decoder + SPU + Audio DAC"]
        G4_HC05["IC304 HC05G6"]
        G4_RF --> G4_COMBO <--> G4_HC05
    end

    CPU <-->|"SBUS /CS5 + /IRQ2 + DREQ/DACK"| G1_DEC
    CPU <-->|"SBUS /CS5 + /IRQ2"| G2_DEC
    CPU <-->|"SBUS /CS5 + /IRQ2"| G3_COMBO
    CPU <-->|"SBUS /CD + /SPU + DMA4"| G4_COMBO
```

> **Gevolgen voor PicoStation en xStation.** Alleen bij **generatie 1 en 2** (`PU-7`, `EARLY-PU-8`, `LATE-PU-8` en `PU-18`, plus `PU-16` met enkele afwijkingen) is de fysieke bus tussen de **cd-DSP** en de **cd-decoder (`IC305 CXD1815Q` / `CXD1199BQ`)** via externe pinnen bereikbaar `[BEVESTIGD]`. Vanaf **generatie 3 (`PU-20`)** verenigt de `CXD1817R` DSP en decoder in één chip. Rechtstreekse injectie van `DA15/DA16/LRCK/C2PO` door een ODE vervalt daarmee. Alternatieven zijn de interface met de `SBUS` vervangen (zoals `PSIO` via `/CS5` + `/IRQ2`) of het analoge RF-signaal nabootsen zoals `ArcStation` `[ONDERBOUWD]`.

---

## 2. Hardwareverschillen tussen PlayStation Fat (PSX) en PS one

| Kenmerk | PS1 Fat (`PU-7` t/m `PU-23`) | PS one (`PM-41` en `PM-41(2)`) | Status |
|---|---|---|---|
| **Voeding** | Interne modulaire AC→DC-voeding via `CN602`, **7 pinnen** (`PU-7..PU-16`, met `STAND-BY 3.54V`) of **5 pinnen** (`PU-18..PU-23`, zonder stand-bypin) `[BEVESTIGD]`. | Externe DC-voeding **+7.5V 2.0A** (of **3.0A** `SCPH-120/121` voor LCD, positieve middenpin `Ø 0.8mm` / buitendiameter `Ø 5.0mm`). Omzetting op het bord via `IC601` (`78M05`/`+5.0V`), `IC602` (`LP29851MX-3.5`/`+3.48V`), PWM `IC606/607` (`TL594CD`/`T594`) `[BEVESTIGD]`. | `[BEVESTIGD]` |
| **Reset (`/RES`)** | `IC101` (`M51957B`, 5 pinnen) op de interne **voedingsprint** `[BEVESTIGD]`. | Op het moederbord `IC002` (8p) of `IC003` (5p + `Q004`), plus `Q002` `[BEVESTIGD]`. | `[BEVESTIGD]` |
| **Zekeringen (`PSnnn`)** | KOA `CCP2E15/20/50` (`PS601..PS605`) aan de secundaire kant `+3.5V` en `+8V` `[BEVESTIGD]`. | `PM-41 -11`: 5× KOA 800mA op `+7.5V` (`PS602` beveiligt de 3.5V voor de controller op de 8V-lijn). `PM-41 -21..-61`: extra `PS600` (2.5A) en 3.5V voor de controller valt onder `PS606`. `PM-41(2) -71/-81`: SMD-zekeringen `1608` (`PS600` 2.0A, geen aparte `PS603`) `[BEVESTIGD]`. | `[BEVESTIGD]` |
| **Parallelle poort (`CN103` PIO)** | 68 pinnen van `PU-7` t/m `PU-22` (achter de behuizing bij enkele vroege `SCPH-9000`). **Vervallen bij** `PU-23` `[BEVESTIGD]`. | **Afwezig** (geen sporen of connector) `[BEVESTIGD]`. | `[BEVESTIGD]` |
| **Seriële poort (`SIO1`)** | 8-polige connector op **alle** Fat-modellen, ook `PU-23` `[BEVESTIGD]`. | Connector **vervallen**. Alleen **6 testpunten** onder CPU-pinnen 52 en 100 op `PM-41` `[BEVESTIGD]`. | `[BEVESTIGD]` |
| **A/V-uitgangen** | `PU-7`: Multi-Out + RCA + **S-Video**. `PU-8`/`PU-16`: Multi-Out + RCA. `PU-18..PU-23`: **alleen AV Multi-Out** `[BEVESTIGD]`. | **Alleen AV Multi-Out** (`PM-41 1-679-335-21` heeft een onvolledige of gebrekkige RGB-uitgang tegenover volledige RGB op `-51`) `[BEVESTIGD]`. | `[BEVESTIGD]` |
| **Controllerpoorten (`SIO0`)** | Losse module. Bij `PU-23` via dochterbord en lintkabel `CN102` (10 pinnen) `[BEVESTIGD]`. | Controller- en memorycardaansluitingen direct op het moederbord gesoldeerd `[BEVESTIGD]`. | `[BEVESTIGD]` |
| **Oscillatoren en kloksignalen** | `PU-7..PU-18` (en tegenstrijdige gegevens over `PU-20`): twee 4-polige oscillatoren (`X101 67.737MHz` + `X201 53.20/53.69MHz`). `PU-7..PU-16` hebben ook `X302 4.000MHz` voor HC05. `PU-22/23`: één kristal `X201` + PLL `IC204` `[BEVESTIGD]`. | Eén 2-polig kristal `X201` (`17.734MHz` PAL `4×Fsc` / `14.318MHz` NTSC `4×Fsc`) + `IC204` (`CY2081 SL-509/500` of `2294A`) `[BEVESTIGD]`. | `[BEVESTIGD]` |
| **Bijzonderheden van firmware en hardware** | Beperkte BIOS-controles bij `PU-7..PU-23` (behalve regio’s `SCPH-xxx0`). Pollingfout in cd-controller `HINTSTS` op oudere borden zoals `LATE-PU-8`. `DRAM_CTRL` vereist ondersteuning voor vier banken t/m `PU-8` `[BEVESTIGD]`. | `SCPH-102` (PAL PSone) controleert de regio in het BIOS en vereist een modchip met BIOS-patch zoals OneChip of PSNee. Het BIOS wijzigt bit `14` / `DRAM` en koppelt RAM-lijn `/OE` aan `GND`. Fout `HINTSTS` in de chip verholpen `[BEVESTIGD]`. | `[BEVESTIGD]` |
| **Cd-mechaniek en laser** | `KSM-440AAM` (kunststof, slijtage bij de voeding op `PU-7`/`PU-8`) → verder van de voeding bij `PU-18` + gegoten metalen geleider en dempers `[ONDERBOUWD]`. | Compact loopwerk `KSM-440BAM`, 100% automatische afstelling, geen potmeters op de print `[BEVESTIGD]`. | `[ONDERBOUWD]` |

---

## 3. Overzicht van alle PlayStation 1-moederbordrevisies

### 3.1 Borden, `SCPH` modellen, chips en ODE-ondersteuning

| Revisie | Printnummer (Sony) | Jaar en modellen `SCPH` / `DTL` | Regio / Basisklokken | CPU (`IC103`) | Main RAM (`IC106..109`) | GPU (`IC203`) & videogeheugen | DAC / Video-encoder | SPU (`IC308`/`IC732`) & audio | BIOS (`IC102`) | Mechacon (`IC304`) & ROM (`19h,20h`) | Cd-romchipset en instelpotmeters (`RV70x`) | ODE-compatibiliteit (`PicoStation` / `xStation` / `PSIO`) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| **PU-7** | `1-655-322-11`, `-13`, `-13A`, `-14`, `-14A`, `-15`, `-16` `[BEVESTIGD]` | sep 1994 – Nov 1995.<br/>`SCPH-1000`, vroege `1001`, zeer vroege `3000/3500`, `DTL-H1000` (`-14`) `[ONDERBOUWD]` | `NTSC-J` (`vC0` alleen JP `[BEVESTIGD]`); `DTL` Multi. `X101 67.737` + `X201 53.xx` + `X302 4.000 MHz` `[BEVESTIGD]` | `CXD8530Q`, `CXD8530AQ`, `CXD8530BQ` (0.6µm metal→ASIC), `CXD8530CQ` (208p) `[ONDERBOUWD]` | **4× 28p** 512Kx8 (`[ONBEKEND]` exact type) `[BEVESTIGD]` | `CXD8514Q` (160p) + **2× 64p VRAM** (`uPD482445LGW-A70-S` of `KM4216Y256G-60`) `[BEVESTIGD]` | `IC207 CXD2923AR` (64p) + `IC501 CXA1645M` (24p) `[BEVESTIGD]` | `IC308 CXD2922Q` (100p) + `IC402 AK4309VM` (`[ONDERBOUWD]`) + `IC310` 40p (`3.5V` `[AFGELEID]`) | **40p** 512Kx8 (`MX23L4100`, `/BYTE=GND`) `[BEVESTIGD]` | **80p** `MC68HC05L16` (`424666`, `424660`) `[BEVESTIGD]`; `DTL`: `MC68HC705L16CFU` (`D62P`).<br/>ROM: `vC0 (a/b)` (`94h,09h,19h,C0h` / `94h,11h,18h,C0h`) `[BEVESTIGD]` | `IC305 CXD1199BQ` (100p), `IC309 CXD2516Q` (100p!), `IC702 CXA1782BR` (48p), `IC704 BA6398FP` (28p), `IC303` 32KB, discrete RF, `IC701` 8p NC.<br/>Potmeters: `RV701, RV704, RV705` `[BEVESTIGD]` | `xStation`: **Ja** (losmaken `CXD2516Q` `11,14,18,72`).<br/>`PicoStation`: **Niet getest / geen officiële ondersteuning** (`tzmwx`; `CXD2516Q` wijkt af).<br/>`PSIO`: Ja `[ONDERBOUWD]` |
| **EARLY PU-8** | `1-658-467-11`, `-12`, `-13` (`N4` op `-11`) `[BEVESTIGD]` | Nov 1995+.<br/>Eerste `SCPH-1001/1002`, `3000/3500`, `DTL-H1102` (`-13`) `[ONDERBOUWD]` | NTSC-J / U / PAL.<br/>`X101 67.737` + `X201 53.20/53.69` + `X302 4.000 MHz` `[BEVESTIGD]` | `CXD8530CQ` (208p) `[BEVESTIGD]` | **4× 28p** `NEC 424805AL-A60` of `SEC KM48V514BJ-6` `[BEVESTIGD]` | `CXD8514Q` (160p) + **2× 64p VRAM** (`uPD482445LGW-A70-S`) `[BEVESTIGD]` | `IC207 CXD2923AR` (64p) + `IC501 CXA1645M` (24p) `[BEVESTIGD]` | `IC308 CXD2922Q` / `CXD2922BQ` (100p) + `IC402 AK4309VM` + `IC405 NJM2100E` + `IC310 TC51V4260DJ-70` (`3.5V`) `[ONDERBOUWD]` | **40p** 512Kx8 (`SONY ...`) `[BEVESTIGD]` | **80p** `MC68HC05L16` (`424686`, `424659`, `424684`, `424694`) `[BEVESTIGD]`.<br/>ROM: `vC1` (`95-05-16` / `95-07-24`) `[BEVESTIGD]` | `IC305 CXD1815Q` (100p), `IC309 CXD2510Q` (80p), `IC702 CXA1782BR` (48p), `IC704 BA6398FP` (op `-11`), `IC303 HM62W256LFP-7T`, discrete RF, `IC701` 8p NC.<br/>Potmeters: `RV701, RV702, RV704` (`RV705` niet geplaatst) `[BEVESTIGD]` | `xStation`: **Ja** (QSB Early, `IC309` pinnen losmaken `44,63,66,69`, draden `APLL`+`IO35`).<br/>`PicoStation`: **Compatibel met PU-8-pinindeling** (let op `X101` / OC en draden `APLL`/`IO35`) `[ONDERBOUWD]` |
| **LATE PU-8** | `1-658-467-21`, `-22`, `-23`, `-41`, `-42` (+ `-43` DTL) `[BEVESTIGD]` | Eind 1995–1996+.<br/>Meeste `SCPH-1001/1002`, `3000/3500`, `5000`, `DTL-H1202` (`-43`), `DTL-H3001` (`-23` Yaroze) `[ONDERBOUWD]` | NTSC-J / U / PAL / Debug / Yaroze.<br/>`X101` + `X201` + `X302 4.000 MHz` `[BEVESTIGD]` | `CXD8530CQ` (`-21+`) t/m `CXD8606Q/AQ` (`psdevwiki/CPU` vermeldt laatste serie `PU-8`) `[ONDERBOUWD]` | `-21..-23`: **4× 28p** (`KM48V514BJ-6` / `424805AL`).<br/>`-41/-42`: **1× 70p** (`psdevwiki/Motherboards`) `[BEVESTIGD]` | `CXD8561Q` (**208p**) + **1× 100p SGRAM** (`KM4132G271BQ-10`) `[ONDERBOUWD]` | `IC202` 44p `TDA8771H/AN` (JP/EU) of `MC141685FT` (US/Asia) + `IC501 CXA1645M` `[BEVESTIGD]` | `IC308 CXD2925Q` (100p) + `IC402 AK4309VM` + `IC405 NJM2100E` + `IC310 TC51V4260DJ-70` (`3.5V`) `[ONDERBOUWD]` | **32p** 512Kx8 (`M534031C-25`, `SONY 2022` op `-23`) *(opmerking `-21` nog in de overgang vóór `-22`)* `[BEVESTIGD]` | **52p** `MC68HC05G6` (`SC430911PB`, `16PB`, `17PB`, `18PB`, `20PB` D1, `26PB`/`27PB` Yaroze).<br/>ROM: `vC1 (a/b)`, `vD1`, `vC1 yaroze` `[BEVESTIGD]` | `IC305 CXD1815Q` (`CXD1815BQ` Yaroze), `IC309 CXD2510Q` (80p), `IC702 CXA1782BR` (48p), `IC722 BA6397FP` (28p), `IC303 HM62W256LFP-7T`.<br/>Potmeters: `RV701, RV702, RV704` `[BEVESTIGD]` | **Primair doel (`PU-8 OC/SCEI`).** `xStation` & `PicoStation`: **Ja** (`IC309` pinnen losmaken `44,63,66,69`, draad `IO16`, 3R onderop + R/L osc. bovenop).<br/>`PSIO`: Ja `[BEVESTIGD]` |
| **PU-9** | `0-369-414-02` `[BEVESTIGD]` | Kiosk/Demo `NOT FOR SALE, SONY` (`DTL-H1201`) `[BEVESTIGD]` | Geen consumenten-BIOS (`[ONBEKEND]` klokdetails) | `[ONBEKEND]` | `[ONBEKEND]` | `[ONBEKEND]` | `[ONBEKEND]` | `[ONBEKEND]` | `[ONBEKEND]` | **80p** `MC68HC705L16CFU` (ROM intern / sticker `"7/24, 2.'E"`) `[BEVESTIGD]` | `[ONBEKEND]` (7-pin PSU bevestigd) | `[ONBEKEND]` |
| **PU-16** | `1-665-191-11` + dochterbord `MP-45 1-665-192-11` `[BEVESTIGD]` | 1996–1997.<br/>`SCPH-5903` (Azië VCD, wit) `[BEVESTIGD]` | `NTSC-J` / Azië.<br/>Main: `X101/X201/X302 4.000`; MP-45: `X103 45M`, `X104 12M`, `X105 28.636MHz` `[BEVESTIGD]` | `CXD8530CQ` `[BEVESTIGD]` (`psdevwiki/CPU`) | **4× 28p** (`[AFGELEID]` base Late PU-8) | `CXD8561BQ` (`psdevwiki/GPU`) + 100p SGRAM `[AFGELEID]` | `IC202 TDA8771H/AH` + `IC110` (MP-45) + `IC501 CXA1645M` + muxes `4053C`/`NJM2283` `[BEVESTIGD]` | `IC308 CXD2925Q` + audiomux `4053C` `[BEVESTIGD]` | **44p 1MB** `M538032E-02` (`MSM538032E`) `[BEVESTIGD]` | **52p** `SC430924PB` (`C 4021`, `vC2 VCD` cmd `1Fh` Port F, `96-08-15`) `[BEVESTIGD]` | `IC305 CXD1815Q`, `IC309 CXD2510Q`, `BA6397FP`, + `MP-45` (`CXD1852AQ` MPEG-1, `CXP10224-603R`).<br/>Potmeters: `RV701, RV702, RV704` `[BEVESTIGD]` | `xStation`: Ja (`tzmwx`).<br/>`PicoStation`: **Afwijking gemeld op `tzmwx` (werkt in de praktijk niet met standaardfirmware)** `[BEVESTIGD]` |
| **PU-18** | `1-664-537-11`, `-21`, `-31`, `-41`, `-52`, `-62`, `-72`, `-82` `[BEVESTIGD]` | mei 1997 – apr 1998.<br/>`SCPH-5500/5501/5502/5503/5552`, enkele vroege `700x/750x` `[BEVESTIGD]` | NTSC-J / U / PAL.<br/>`X101 67.737` + `X201 53.xx`; **GEEN `X302`** (`IC304.14` krijgt `4.2336 MHz` van `IC701.68 FSOF`) `[BEVESTIGD]` | `CXD8606Q` / `CXD8606AQ` (208p) `[BEVESTIGD]` | **`-11,-21,-52,-62`: 4× 28p**.<br/>**`-31,-41,-72,-82`: 1× 70p** (`K4Q153212M-JC60` / `T7X16`) `[BEVESTIGD]` | `CXD8561BQ` (208p) + 100p SGRAM (`KM4132G271BQ-10`) `[ONDERBOUWD]` | DAC intern/extern `[ONDERBOUWD]` + `CXA1645M` (`216:2922`, zie `DOC_G`) | `IC308 CXD2925Q` (100p) + `IC310` 40p (`[AFGELEID]`) | **32p** 512Kx8 (`SONY 2030`) `[BEVESTIGD]` | **52p** `MC68HC05G6` (`SC430925PB` `1030`, `29PB` `3030`, `30PB` `2030`).<br/>ROM: `vC2 (a.jap / a)` (`96-09-12`, `97-01-10`) `[BEVESTIGD]` | **`IC701 CXD2545Q`** (100p DSP+Servo), `IC305 CXD1815Q` (100p), `IC303 CXK5V8257BTM`, `IC703 CXA1791N` (20p RF), `BA6392FP` (28p).<br/>Eén potmeter: **`RV703`** `[BEVESTIGD]` | **Volgend doel (`PU-18`).** `xStation` & `PicoStation`: **Ja** (`IC701` 8 pinnen losmaken `45,46,47,56,74,77,78,80` + 1R onderop `APLL`).<br/>`PSIO`: Ja `[BEVESTIGD]` |
| **PU-20** | `1-668-413-12`, `-21`, `-22`, `-32`, `-42` `[BEVESTIGD]` | apr – aug 1998.<br/>Meeste `SCPH-700x`, `SCPH-7503` `[BEVESTIGD]` | NTSC / PAL.<br/>*Tegenstrijdig `psx-spx`*: `X101+X201` vs één kristal + `IC204 CY2081 SL-500` `[BEVESTIGD]` | `CXD8606BQ` (208p) `[BEVESTIGD]` | `-12/-21`: 4× 28p.<br/>**`-22+`: 1× 70p** `[BEVESTIGD]` | `CXD8561AQ` / `BQ` / `CQ` (208p) + SGRAM `[BEVESTIGD]` | `IC502`: **`CXA2106R`** of **`BH7240AKV`** (48p DAC+Encoder) `[BEVESTIGD]` | `IC308 CXD2925Q` (100p) `[BEVESTIGD]` | **32p** 512Kx8 `[AFGELEID]` | **52p** `MC68HC05G6` (`SC430934PB`, `SC430935PB`).<br/>ROM: `vC2 b` (`97-08-14`) `[BEVESTIGD]` | **`IC720 CXD1817R`** (144p DSP+Servo+Decoder+SRAM), `CXA2550N` (20p RF), `BA5977FP` (28p). Geen onderdelen onderop.<br/>Eén potmeter: **`RV703`** `[BEVESTIGD]` | `PicoStation`/`xStation`: **Incompatibel** (DSP↔decoderbus in `CXD1817R`).<br/>`PSIO`: Ja `[BEVESTIGD]` |
| **PU-22** | `1-671-858-11`, `-12`, `-21`, `-22`, `-32` `[BEVESTIGD]` | aug 1998 – mei 1999.<br/>Late `SCPH-750x`, `9903`, vroege `900x` `[BEVESTIGD]` | NTSC / PAL.<br/>Eén kristal `X201` (`17.734` PAL / `14.318` NTSC) + `IC204` (`CY2081`/`2294A`) `[BEVESTIGD]` | `CXD8606BQ` (208p) `[BEVESTIGD]` | **1× 70p** `[ONDERBOUWD]` | `CXD8561AQ` / `CQ` (208p) + 100p SGRAM `[BEVESTIGD]` | `IC502 CXA2106R-T4` / `BH7240AKV` `[ONDERBOUWD]` | **`IC732 CXD2938Q`** (208p, DAC intern, zonder AK4309) + `IC405 NJM2100E` + `IC310` `5.0V` `[BEVESTIGD]` | **32p** 512Kx8 `[AFGELEID]` | **52p** `MC68HC05G6` (`SC430938PB`, `39PB`, `40PB`).<br/>ROM: `vC3 a` (`98-06-10`) `[BEVESTIGD]` | `IC732 CXD2938Q`, `IC723 CXA2575N-T4` (20p RF), `IC722 BA5977FP` / `AN8732SB`. **Geen potmeters** `[BEVESTIGD]` | `PicoStation`/`xStation`: **Incompatibel**.<br/>`PSIO`: Ja (laatste met PIO `CN103`) `[BEVESTIGD]` |
| **PU-23** | `1-674-987-11`, `-21`, `-31`, `-41`, `-51` `[BEVESTIGD]` | mei 1999 – aug 2000.<br/>Late `SCPH-900x` (zonder `CN103` PIO; ctrl via `CN102`) `[BEVESTIGD]` | NTSC / PAL.<br/>Eén kristal `X201` + `IC204` `[BEVESTIGD]` | `CXD8606BQ` (208p) `[BEVESTIGD]` | **1× 70p** `[ONDERBOUWD]` | `CXD8561CQ` (208p) + 100p SGRAM 1MB `[BEVESTIGD]` | `IC502 CXA2106R-T4` / `BH7240AKV` `[ONDERBOUWD]` | `IC732 CXD2938Q` `[BEVESTIGD]` + `IC310`: op `-41`, **TSOP-II** `NN514256ALTT-50` `[BEVESTIGD]` | **32p** 512Kx8 `[AFGELEID]` | **52p** `MC68HC05G6` (`SC430942PB`, `44PB`).<br/>ROM: `vC3 b` (`99-02-01`) `[BEVESTIGD]` | `IC732 CXD2938Q`, `IC723 CXA2575N-T4`, `BA5977FP` / `AN8732SB`. Geen potmeters `[BEVESTIGD]` | `PicoStation`/`xStation`: **Incompatibel**.<br/>`PSIO`: Zeer lastig rechtstreeks soldeerwerk.<br/>`ArcStation`: Ja `[ONDERBOUWD]` |
| **PM-41** | `1-679-335-11`, `-21`, `-31`, `-41`, `-51`, `-61` `[BEVESTIGD]` | Jun 2000+.<br/>`SCPH-100/101/102/103` (PS one). Externe voeding `7.5V` `[BEVESTIGD]` | NTSC / PAL.<br/>`X201` (`17.734`/`14.318`) + `IC204 CY2081 SL-509/500` of `2294A` `[BEVESTIGD]` | `CXD8606BQ` / `CXD8606CQ` (208p) `[BEVESTIGD]` | **1× 70p** (`K4Q153212M-JC60` / `T7X16`; `/OE=GND`) `[BEVESTIGD]` | `-11..-51`: `CXD8561CQ` + `IC201 K4G163222A-PC70` (slechts 1MB).<br/>`-61`: **`CXD9500Q`** (SGRAM on-chip) `[BEVESTIGD]` | `IC502 CXA2106R-T4` (`-21` met onvolledige RGB; `-51` OK) `[BEVESTIGD]` | `IC732 CXD2938Q` (208p) + `IC405 NJM2174` (14p) + `IC310 M11B416256A-35J` (SOJ `5.0V`) `[BEVESTIGD]` | **32p** `M534031E-47` / `M27V401D-41` (`Pin1=A19`) `[BEVESTIGD]` | **52p** `MC68HC05G6PB` (`SC430943PB`, `G63C 185`).<br/>ROM: `vC3 b` (`99-02-01`) `[BEVESTIGD]` | `IC732 CXD2938Q`, `IC723 CXA2575N-T4`, `IC722 BA5947FP` / `AN8732SB` (28p), `KSM-440BAM`. Geen potmeters `[BEVESTIGD]` | `PicoStation`/`xStation`: **Incompatibel**.<br/>`ArcStation`: Ja `[ONDERBOUWD]` |
| **PM-41 (2)** | `-71` (`P-161125S-31-71`), `-81`, `-82` (`1-679-335-82`) `[BEVESTIGD]` | T/m dec 2004 (`"4D"`).<br/>`SCPH-100..103` late modellen `[BEVESTIGD]` | NTSC / PAL.<br/>`X201` + `IC204` (`2294A`/etc.) `[BEVESTIGD]` | `CXD8606CQ` / laatste chipversie `[AFGELEID]` | **1× 70p** (`-82` stapt over op PS2 IOP-RAM-behuizing) `[BEVESTIGD]` | **`CXD9500Q`** (VRAM on-chip, zonder `IC201`) `[BEVESTIGD]` | `IC502 CXA2106R-T4` `[AFGELEID]` | **`IC732 CXD2941R`** (176p, **SPU-RAM on-chip**, zonder `IC310`) `[BEVESTIGD]` | **32p** `M534031E-47` `[BEVESTIGD]` | **52p** (`SC430947`, `48PB`, `49`, `52`).<br/>ROM: `vC3 c` (`A1-03-06`) `[BEVESTIGD]` | `IC732 CXD2941R`, `IC723 CXA2575N-T4`, `IC722 BA5947FP` / `AN8732SB`. Geen potmeters `[BEVESTIGD]` | `PicoStation`/`xStation`: **Incompatibel**.<br/>`ArcStation`: Ja `[ONDERBOUWD]` |

### 3.2 Tegenstrijdige of onduidelijke primaire bronnen

Bij vergelijking van `psx-spx` met `psdevwiki` kwamen vier verschillen aan het licht.

1. **`PU-18` Main RAM (4× 28 pinnen vs. 1× 70 pinnen)**
   - *Tegenstrijdigheid* — `psx-spx` vermeldt in één paragraaf dat `PU-18` voor het eerst `single 32bit Main RAM` gebruikte. Een andere tabel vermeldt `IC106..IC109 (four 28pin chips, on PU-8, PU-18 boards)`.
   - *Verklaring (`psdevwiki/Motherboards` `[BEVESTIGD]`)* — Beide kloppen deels, afhankelijk van de **subrevisie**. In de `PU-18 (1-664-537-xx)` serie hebben borden **`-11, -21, -52, -62`** nog **4 8-bits DRAM-chips**. **`-31, -41, -72, -82`** gebruiken **1 32-bits DRAM-chip (70 pinnen)**. Bij `LATE-PU-8` gebruiken de revisies **`-41/-42`** al één RAM-chip.

2. **`PU-20` kloksysteem (`X101` vs. één kristal + `IC204`)**
   - *Tegenstrijdigheid* — Het klokoverzicht in `psx-spx` plaatst `PU-20` bij `PU-7..PU-18` (`67.737 MHz` + `53.20/53.69 MHz`), maar de paragraaf over `IC204` vermeldt `"PSone, and PSX/PU-20 and up"` met `"single oscillator, and CY2081 SL-500 divider"`.
   - *Gedeeltelijke verklaring (`[ONDERBOUWD]` / `[ONBEKEND]`)* — Zowel `PU-20` als `PU-22` kregen een geïntegreerde encoder (`CXA2106R` / `BH7240AKV`). `PU-22+` gebruikt `IC204` + een kristal van `17.734`/`14.318 MHz`. Detailfoto’s van een `PU-20` (`1-668-413-xx`) moeten uitwijzen of `IC204` voor het eerst verscheen op `PU-20` of `PU-22` (zie `DOC_G`).

3. **Drukfout “206-pin GPU” in plaats van 208 pinnen in `psx-spx`**
   - *Verklaring (`[BEVESTIGD]`)* — De titel in `psx-spx` luidt `"New 206-pin GPU"`, maar de tabel en het overzicht tellen precies **208 pinnen** (`CXD8561xQ` / `CXD9500Q`). De opmerking over kleur in `psx-spx` vermeldt `"GPU pin 154"`. Volgens de juiste tabel zit `FSC` op **pin 153** en `VDD` op **pin 154**.

4. **Belangrijke verschillen tussen `EARLY-PU-8` (`-11/-12/-13`) en `LATE-PU-8` (`-21/-22/-23/-41/-42`) voor `PicoStation`**
   - Snelle visuele controle zonder de afscherming van alle IC’s te verwijderen (`[BEVESTIGD]` via `x-station` wiki + `PsNee` + `psdevwiki`)
     1. **Opdruk op de print** — `1-658-467-11/-12/-13` = **EARLY**, `1-658-467-21/-22/-23/-41/-42` = **LATE**.
     2. **GPU/VRAM (bovenkant)** — 2× VRAM 64p + `IC207` (`CXD2923AR`) + GPU 160p (`CXD8514Q`) = **EARLY**, 1× SGRAM 100p + RGB DAC 44p (`TDA8771H`/`MC141685FT`) + GPU 208p (`CXD8561Q`) = **LATE**.
     3. **Mechacon `IC304`** — Grotere rechthoekige of vierkante behuizing met **80 pinnen** (`MC68HC05L16`, `4246xx`) = **EARLY**, kleinere vierkante behuizing met **52 pinnen** (`MC68HC05G6`, `SC4309xx`) = **LATE**.
     4. **BIOS `IC102`** — 40 pinnen (`EARLY` en mogelijk de overgangsversie `-21`) vs. 32 pinnen (vanaf `-22`).

---

## 4. Firmwareversies van de Mechacon (`IC304` — HC05 Mask ROM) `[BEVESTIGD]`

Vraag op een ingeschakelde console de versie op met **`19h, 20h`** (`INT3(yy, mm, dd, ver)`) en de regio met **`19h, 22h`** (vanaf `vC1+`).

| Sub-CPU / Behuizing | Opdruk / Masker | CRC32 (dump) | `19h,20h` (`yy-mm-dd, ver`) | `19h,22h` Tekst / Opmerkingen | Bord / Model |
|---|---|---|---|---|---|
| Sony `CXP82300` (SPC700 80p) | Piggyback `27C256A-15` EPROM | — | `94-11-28, 01h` (debug) | `v01` debug | `DTL-H2000` (dev kit PCI) |
| `MC68HC05L16` (80p) | `Sony E35D, 424666 185, SSAD9441D` | `60BC954E` | `94-09-19, C0h` (`vC0 a`) | `INT5(11h,10h)` (alleen JP `"SCEI"`) | `SCPH-1000` JP (`PU-7 1-655-322-11`) |
| `MC68HC05L16` (80p) | `Sony E35D, 424660 185, SSAK9502A` | `F82A2A46` | `94-11-18, C0h` (`vC0 b`) | Alleen JP `"SCEI"` | `SCPH-1000/3000` JP (`PU-7 -13/-15`) |
| `MC68HC705L16CFU` (80p) | `D62P SSAW9601A` | — | `(DTL)` | Regiovrij / CD-R | `DTL-H1000` (`PU-7 -14`), `PU-9` (`"7/24, 2.'E"`) |
| `MC68HC05L16` (80p) | `424686` (`SSBP9539B`) | `BB134697` | `95-05-16, C1h` (`vC1 a`) | `"for Europe"` (`SCEE`) | `SCPH-1002` PAL (`EARLY-PU-8 -11`) |
| `MC68HC05L16` (80p) | `424659` (`SSAC9539A`) | `426C05E7` | `95-07-24, C1h` (`vC1 b`) | `"for U/C"` (`SCEA`) | `SCPH-1001` US (`EARLY-PU-8 -11`) |
| `MC68HC05L16` (80p) | `424684` (`SSAM9542B`) | `84D46B2A` | `95-07-24, C1h` (`vC1 b`) | `"for Europe"` (`SCEE`) | `SCPH-1002` PAL (`EARLY-PU-8 -11`) |
| `MC68HC05G6` (52p) | `C 1021 SC430916PB` | `A730082B` | `95-07-24, C1h` (`vC1 b`) | `"for Japan"` (`SCEI`) | `SCPH-5000` JP (`LATE-PU-8 -42`) |
| `MC68HC05G6` (52p) | `C 3021 SC430917PB` | `96A79014` | `95-07-24, C1h` (`vC1 b`) | `"for Europe"` (`SCEE`) | `SCPH-1002` PAL (`LATE-PU-8 -22`) |
| `MC68HC05G6` (52p) | `C 2021 SC430918PB` | `1617EC6A` | `95-07-24, C1h` (`vC1 b`) | `"for U/C"` (`SCEA`) | `SCPH-1001` US (`LATE-PU-8 -23`) |
| `MC68HC05G6` (52p) | `D 2021 SC430920PB` | `7455BB05` | `95-07-24, D1h` (`vD1` debug) | `"for US/AEP"` (regiovrij + CD-R) | `DTL-H1202` (`LATE-PU-8 -43`), `DTL-H2500` |
| `MC68HC05G6` (52p) | `W2021 SC430926PB` / `W3021 27PB` | `DF333241` | `96-08-18, C1h` (`vC1` Yaroze) | `"for NETNA"` (`SCEI/E/A/W`) | `DTL-H3001/3002` Yaroze (`LATE-PU-8 -23`) |
| `MC68HC05G6` (52p) | `C 4021 SC430924PB` | `AB3E59EB` | `96-08-15, C2h` (`vC2 VCD`) | Cmd `1Fh` Port F (code ~`vC1`) | `SCPH-5903` VCD (`PU-16 -11` + `MP-45`) |
| `MC68HC05G6` (52p) | `C 1030 SC430925PB` | `A627277A` | `96-09-12, C2h` (`vC2 a.jap`) | `"for Japan"` (`SCEI`) | `SCPH-5500` JP (`PU-18 -11`) |
| `MC68HC05G6` (52p) | `C 3030 SC430929PB` / `2030 30PB` | `BA87A3E0` / `2A93140F` | `97-01-10, C2h` (`vC2 a`) | `"for Europe"` / `"for U/C"` | `SCPH-5502` / `5501` (`PU-18 -62`) |
| `MC68HC05G6` (52p) | `C 1040 SC430934PB` / `3040 35PB` | `F38341C4` / `33899F2A` | `97-08-14, C2h` (`vC2 b`) | JP / PAL | `SCPH-7000/7002` (`PU-20 -22/-32`) |
| `MC68HC05G6` (52p) | `C 1050 38PB` / `3050 39PB` / `2050 40PB` | `191772D1` / `9EAFB045` / `184D34B6` | `98-06-10, C3h` (`vC3 a`) | JP / PAL / US | `SCPH-7500/7502/7501` (`PU-22 -11/-32`) |
| `MC68HC05G6` (52p) | `C 1060 42PB` / `3060 43PB` / `2060 44PB` | `7F90B681` / `2669A1A7` / `BD117489` | `99-02-01, C3h` (`vC3 b`) | JP / PAL / US | `PU-23` (`-11`) & `PM-41` (`-51`) |
| `MC68HC05G6` (52p) | `C 3070 SC430948PB` (+ `47/49/52`) | `0E8AD915` | `A1-03-06, C3h` (`vC3 c`) | 06 Jun 2001 | `PM-41(2)` (`-71/-82`) |

*Opmerking over `SCEx`. Hoewel `GetID` en andere commando’s op `PU-8`/`PU-18` afhangen van de bovenstaande Mechacon-firmware, bepaalt het schijfimage **niet** welke `SCEx` tekst PicoStation moet versturen. De controle van `SCEx` gebeurt door de **HC05 van de console** `[BEVESTIGD]`. Een Japanse `SCEI` console heeft dus `"SCEI"` van de modchip of PicoStation nodig en een BIOS-patch of bootloader om de regioblokkering voor geïmporteerde spellen te omzeilen `[BEVESTIGD]`.*
