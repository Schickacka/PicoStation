[Português (BR)](../../hardware/DOC_A_ARQUITETURA_GERAL.md) · **English** · [Nederlands](../../nl/hardware/DOC_A_ARQUITETURA_GERAL.md)

# Document A — Sony PlayStation 1 (PS1 / PSone) architecture and revision matrix

> **Confidence levels**
> - `[CONFIRMED]` — Explicit in the primary sources reviewed (`psx-spx.consoledev.net`, `psdevwiki.com/ps1/*`, `consolemods.org/wiki/PS1:*`, cited schematics/data sheets, official `x-station/xstation-releases` guides, the `paulocode/picostation_pcb.kicad_sch` schematic or `PicoStation-main` source code).
> - `[CORROBORATED]` — Independent technical sources agree (e.g. `psx-spx` + `psdevwiki` + field measurements and guides).
> - `[INFERRED]` — Deduced from changes in the family, pinouts or schematics where the revision has no separate table.
> - `[UNKNOWN]` — Missing or unverified in the documents reviewed (also listed in `DOC_G`).

---

## 1. System architecture and four generations of CD-ROM hardware

From `PU-7` to `PM-41(2)`, the PlayStation 1 uses the same processing core. A MIPS R3000A RISC CPU (`LSI CW33300` + `COP0` + `COP2/GTE` + `MDEC` + seven-channel DMA controller) connects to `Main RAM` over a dedicated 32-bit bus, to the `GPU` over the parallel 32-bit `VBUS` and to the `BIOS`, `SPU`, `CD-ROM` subsystem and expansion port (`PIO`) over the 16/8-bit `SBUS` system bus `[CONFIRMED]`.

Between 1994 and 2004 Sony integrated the video and audio hardware and especially the **CD-ROM subsystem** in four stages. Each stage determines where an **ODE** such as `PicoStation` or `xStation` can intercept the digital I²S and subcode buses `[CONFIRMED]`.

```mermaid
flowchart TD
    subgraph Core["Core (all revisions)"]
        CPU["IC103 CPU (CXD8530xQ / CXD8606xQ)<br/>MIPS R3000A 33.8688 MHz + GTE + MDEC + DMA"]
        RAM["Main RAM 2 MB<br/>(4x28p PU-7..PU-18-21 or 1x70p PU-18-31+ / PSone)"]
        BIOS["IC102 BIOS ROM 512 KB (40p / 32p)<br/>(PU-16 VCD: 44p 1 MB)"]
        GPU["IC203 GPU (160p CXD8514Q or 208p CXD8561xQ/CXD9500Q)"]
        VRAM["VRAM 1 MB<br/>(2x64p Dual-Port, 1x100p SGRAM or On-Chip PM-41-61+)"]
        SIO["SIO0 (Controllers / MemCard) & SIO1 (Serial Fat)<br/>CN103 PIO 68p (PU-7..PU-22)"]
        CPU <-->|"RAM Bus 32-bit"| RAM
        CPU <-->|"VBUS 32-bit + DMA2"| GPU
        GPU <--> VRAM
        CPU <-->|"SBUS 16/8-bit"| BIOS
        CPU <--> SIO
    end

    subgraph Gen1["CD generation 1: PU-7, PU-8, PU-16"]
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

    subgraph Gen2["CD generation 2: PU-18"]
        G2_RF["Dedicated RF amp<br/>IC703 CXA1791N (20p)"]
        G2_DSP["CD DSP + Servo<br/>IC701 CXD2545Q (100p)"]
        G2_DEC["CD Decoder + SRAM<br/>IC305 CXD1815Q + IC303"]
        G2_HC05["Mechacon IC304 (52p HC05G6)<br/>Clock 4.2336 MHz from IC701.68"]
        G2_SPU["IC308 SPU CXD2925Q + IC310"]
        G2_RF --> G2_DSP -->|"I2S / C2PO (8 lifted pins)"| G2_DEC
        G2_HC05 <--> G2_DSP
    end

    subgraph Gen3["CD generation 3: PU-20"]
        G3_RF["RF Amp CXA2550N (20p)"]
        G3_COMBO["IC720 CXD1817R (144p)<br/>DSP + Servo + Decoder + SRAM 32KB on-chip"]
        G3_HC05["IC304 HC05G6 (4.2xxx MHz from IC720)"]
        G3_SPU["IC308 CXD2925Q + IC310"]
        G3_RF --> G3_COMBO <--> G3_HC05
    end

    subgraph Gen4["CD generation 4: PU-22, PU-23, PM-41, PM-41(2)"]
        G4_RF["IC723 CXA2575N-T4 (20p)<br/>RF Matrix (SCEx data on SPU.42)"]
        G4_COMBO["IC732 CXD2938Q (208p)<br/>or CXD2941R (176p PM-41(2) with SPU_RAM on-chip)<br/>DSP + Servo + Decoder + SPU + Audio DAC"]
        G4_HC05["IC304 HC05G6"]
        G4_RF --> G4_COMBO <--> G4_HC05
    end

    CPU <-->|"SBUS /CS5 + /IRQ2 + DREQ/DACK"| G1_DEC
    CPU <-->|"SBUS /CS5 + /IRQ2"| G2_DEC
    CPU <-->|"SBUS /CS5 + /IRQ2"| G3_COMBO
    CPU <-->|"SBUS /CD + /SPU + DMA4"| G4_COMBO
```

> **Implications for PicoStation / xStation.** Only **generations 1 and 2** (`PU-7`, `EARLY-PU-8`, `LATE-PU-8` and `PU-18`, plus `PU-16` with caveats and anomalies) expose the physical bus between the **CD DSP** and **CD decoder (`IC305 CXD1815Q` / `CXD1199BQ`)** on external pins `[CONFIRMED]`. From **generation 3 (`PU-20`)** the `CXD1817R` combines DSP and decoder. ODEs can no longer inject `DA15/DA16/LRCK/C2PO` directly. Alternatives involve replacing the `SBUS` bus interface (as `PSIO` does on `/CS5` + `/IRQ2`) or emulating the analog RF signal like `ArcStation` `[CORROBORATED]`.

---

## 2. Hardware differences between PlayStation Fat (PSX) and PS one

| Feature | PS1 Fat (`PU-7` to `PU-23`) | PS one (`PM-41` and `PM-41(2)`) | Status |
|---|---|---|---|
| **Power supply** | Internal modular AC→DC supply via `CN602`, **7 pins** (`PU-7..PU-16`, including `STAND-BY 3.54V`) or **5 pins** (`PU-18..PU-23`, no standby pin) `[CONFIRMED]`. | External DC supply **+7.5V 2.0A** (or **3.0A** `SCPH-120/121` for LCD, positive center pin `Ø 0.8mm` / outer diameter `Ø 5.0mm`). Onboard conversion via `IC601` (`78M05`/`+5.0V`), `IC602` (`LP29851MX-3.5`/`+3.48V`), PWM `IC606/607` (`TL594CD`/`T594`) `[CONFIRMED]`. | `[CONFIRMED]` |
| **Reset (`/RES`)** | `IC101` (`M51957B`, 5 pins) on the internal **power supply board** `[CONFIRMED]`. | On the motherboard `IC002` (8p) or `IC003` (5p + `Q004`), plus `Q002` `[CONFIRMED]`. | `[CONFIRMED]` |
| **Fuses (`PSnnn`)** | KOA `CCP2E15/20/50` (`PS601..PS605`) on the secondary side `+3.5V` and `+8V` `[CONFIRMED]`. | `PM-41 -11`: 5× KOA 800mA on `+7.5V` (`PS602` protects controller 3.5V on the 8V line). `PM-41 -21..-61`: adds `PS600` (2.5A) and combines controller 3.5V in `PS606`. `PM-41(2) -71/-81`: SMD fuses `1608` (`PS600` 2.0A, no separate `PS603`) `[CONFIRMED]`. | `[CONFIRMED]` |
| **Parallel port (`CN103` PIO)** | 68 pins from `PU-7` through `PU-22` (hidden by the case on some early `SCPH-9000`). **Removed on** `PU-23` `[CONFIRMED]`. | **Absent** (no traces or connector) `[CONFIRMED]`. | `[CONFIRMED]` |
| **Serial port (`SIO1`)** | 8-pin connector on **all** Fat models, including `PU-23` `[CONFIRMED]`. | Connector **removed**. Only **6 test pads** remain below CPU pins 52 and 100 on `PM-41` `[CONFIRMED]`. | `[CONFIRMED]` |
| **A/V outputs** | `PU-7`: Multi-Out + RCA + **S-Video**. `PU-8`/`PU-16`: Multi-Out + RCA. `PU-18..PU-23`: **AV Multi-Out only** `[CONFIRMED]`. | **AV Multi-Out only** (`PM-41 1-679-335-21` has incomplete or faulty RGB output vs. full RGB on `-51`) `[CONFIRMED]`. | `[CONFIRMED]` |
| **Controller ports (`SIO0`)** | Plug-in unit. On `PU-23` via daughterboard and ribbon cable `CN102` (10 pins) `[CONFIRMED]`. | Controller and memory card connectors soldered directly to the motherboard `[CONFIRMED]`. | `[CONFIRMED]` |
| **Oscillators and clocks** | `PU-7..PU-18` (and conflicting data for `PU-20`): two 4-pin oscillators (`X101 67.737MHz` + `X201 53.20/53.69MHz`). `PU-7..PU-16` add `X302 4.000MHz` for HC05. `PU-22/23`: one crystal `X201` + PLL `IC204` `[CONFIRMED]`. | One 2-pin crystal `X201` (`17.734MHz` PAL `4×Fsc` / `14.318MHz` NTSC `4×Fsc`) + `IC204` (`CY2081 SL-509/500` or `2294A`) `[CONFIRMED]`. | `[CONFIRMED]` |
| **Firmware and hardware quirks** | Limited BIOS cross-checks on `PU-7..PU-23` (except regions `SCPH-xxx0`). CD controller polling bug `HINTSTS` on older boards such as `LATE-PU-8`. `DRAM_CTRL` requires four-bank compatibility through `PU-8` `[CONFIRMED]`. | `SCPH-102` (PAL PSone) checks the region in BIOS and requires a modchip with a BIOS patch such as OneChip or PSNee. BIOS changes bit `14` / `DRAM` and ties main RAM `/OE` to `GND`. Bug `HINTSTS` fixed in silicon `[CONFIRMED]`. | `[CONFIRMED]` |
| **CD mechanism and laser** | `KSM-440AAM` (plastic, wear near the power supply on `PU-7`/`PU-8`) → moved away from the supply on `PU-18` + cast metal rail and dampers `[CORROBORATED]`. | Compact drive `KSM-440BAM`, 100% automatic adjustment, no onboard potentiometers `[CONFIRMED]`. | `[CORROBORATED]` |

---

## 3. PlayStation 1 motherboard revision matrix

### 3.1 Boards, `SCPH` models, chips and ODE support

| Revision | PCB part number (Sony) | Year and models `SCPH` / `DTL` | Region / Base clocks | CPU (`IC103`) | Main RAM (`IC106..109`) | GPU (`IC203`) & video memory | DAC / Video encoder | SPU (`IC308`/`IC732`) & audio | BIOS (`IC102`) | Mechacon (`IC304`) & ROM (`19h,20h`) | CD-ROM chipset and trimmers (`RV70x`) | ODE compatibility (`PicoStation` / `xStation` / `PSIO`) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| **PU-7** | `1-655-322-11`, `-13`, `-13A`, `-14`, `-14A`, `-15`, `-16` `[CONFIRMED]` | Sep 1994 – Nov 1995.<br/>`SCPH-1000`, early `1001`, very early `3000/3500`, `DTL-H1000` (`-14`) `[CORROBORATED]` | `NTSC-J` (`vC0` JP only `[CONFIRMED]`); `DTL` Multi. `X101 67.737` + `X201 53.xx` + `X302 4.000 MHz` `[CONFIRMED]` | `CXD8530Q`, `CXD8530AQ`, `CXD8530BQ` (0.6µm metal→ASIC), `CXD8530CQ` (208p) `[CORROBORATED]` | **4× 28p** 512Kx8 (`[UNKNOWN]` exact part) `[CONFIRMED]` | `CXD8514Q` (160p) + **2× 64p VRAM** (`uPD482445LGW-A70-S` or `KM4216Y256G-60`) `[CONFIRMED]` | `IC207 CXD2923AR` (64p) + `IC501 CXA1645M` (24p) `[CONFIRMED]` | `IC308 CXD2922Q` (100p) + `IC402 AK4309VM` (`[CORROBORATED]`) + `IC310` 40p (`3.5V` `[INFERRED]`) | **40p** 512Kx8 (`MX23L4100`, `/BYTE=GND`) `[CONFIRMED]` | **80p** `MC68HC05L16` (`424666`, `424660`) `[CONFIRMED]`; `DTL`: `MC68HC705L16CFU` (`D62P`).<br/>ROM: `vC0 (a/b)` (`94h,09h,19h,C0h` / `94h,11h,18h,C0h`) `[CONFIRMED]` | `IC305 CXD1199BQ` (100p), `IC309 CXD2516Q` (100p!), `IC702 CXA1782BR` (48p), `IC704 BA6398FP` (28p), `IC303` 32KB, discrete RF, `IC701` 8p NC.<br/>Pots: `RV701, RV704, RV705` `[CONFIRMED]` | `xStation`: **Yes** (lift `CXD2516Q` `11,14,18,72`).<br/>`PicoStation`: **Untested / no official support** (`tzmwx`; `CXD2516Q` differs).<br/>`PSIO`: Yes `[CORROBORATED]` |
| **EARLY PU-8** | `1-658-467-11`, `-12`, `-13` (`N4` on `-11`) `[CONFIRMED]` | Nov 1995+.<br/>First `SCPH-1001/1002`, `3000/3500`, `DTL-H1102` (`-13`) `[CORROBORATED]` | NTSC-J / U / PAL.<br/>`X101 67.737` + `X201 53.20/53.69` + `X302 4.000 MHz` `[CONFIRMED]` | `CXD8530CQ` (208p) `[CONFIRMED]` | **4× 28p** `NEC 424805AL-A60` or `SEC KM48V514BJ-6` `[CONFIRMED]` | `CXD8514Q` (160p) + **2× 64p VRAM** (`uPD482445LGW-A70-S`) `[CONFIRMED]` | `IC207 CXD2923AR` (64p) + `IC501 CXA1645M` (24p) `[CONFIRMED]` | `IC308 CXD2922Q` / `CXD2922BQ` (100p) + `IC402 AK4309VM` + `IC405 NJM2100E` + `IC310 TC51V4260DJ-70` (`3.5V`) `[CORROBORATED]` | **40p** 512Kx8 (`SONY ...`) `[CONFIRMED]` | **80p** `MC68HC05L16` (`424686`, `424659`, `424684`, `424694`) `[CONFIRMED]`.<br/>ROM: `vC1` (`95-05-16` / `95-07-24`) `[CONFIRMED]` | `IC305 CXD1815Q` (100p), `IC309 CXD2510Q` (80p), `IC702 CXA1782BR` (48p), `IC704 BA6398FP` (on `-11`), `IC303 HM62W256LFP-7T`, discrete RF, `IC701` 8p NC.<br/>Pots: `RV701, RV702, RV704` (`RV705` unpopulated) `[CONFIRMED]` | `xStation`: **Yes** (QSB Early, `IC309` lift `44,63,66,69`, wires `APLL`+`IO35`).<br/>`PicoStation`: **Compatible with PU-8 mapping** (check `X101` / OC and wires `APLL`/`IO35`) `[CORROBORATED]` |
| **LATE PU-8** | `1-658-467-21`, `-22`, `-23`, `-41`, `-42` (+ `-43` DTL) `[CONFIRMED]` | Late 1995–1996+.<br/>Most `SCPH-1001/1002`, `3000/3500`, `5000`, `DTL-H1202` (`-43`), `DTL-H3001` (`-23` Yaroze) `[CORROBORATED]` | NTSC-J / U / PAL / Debug / Yaroze.<br/>`X101` + `X201` + `X302 4.000 MHz` `[CONFIRMED]` | `CXD8530CQ` (`-21+`) through `CXD8606Q/AQ` (`psdevwiki/CPU` mentions final production `PU-8`) `[CORROBORATED]` | `-21..-23`: **4× 28p** (`KM48V514BJ-6` / `424805AL`).<br/>`-41/-42`: **1× 70p** (`psdevwiki/Motherboards`) `[CONFIRMED]` | `CXD8561Q` (**208p**) + **1× 100p SGRAM** (`KM4132G271BQ-10`) `[CORROBORATED]` | `IC202` 44p `TDA8771H/AN` (JP/EU) or `MC141685FT` (US/Asia) + `IC501 CXA1645M` `[CONFIRMED]` | `IC308 CXD2925Q` (100p) + `IC402 AK4309VM` + `IC405 NJM2100E` + `IC310 TC51V4260DJ-70` (`3.5V`) `[CORROBORATED]` | **32p** 512Kx8 (`M534031C-25`, `SONY 2022` on `-23`) *(note `-21` still in transition before `-22`)* `[CONFIRMED]` | **52p** `MC68HC05G6` (`SC430911PB`, `16PB`, `17PB`, `18PB`, `20PB` D1, `26PB`/`27PB` Yaroze).<br/>ROM: `vC1 (a/b)`, `vD1`, `vC1 yaroze` `[CONFIRMED]` | `IC305 CXD1815Q` (`CXD1815BQ` Yaroze), `IC309 CXD2510Q` (80p), `IC702 CXA1782BR` (48p), `IC722 BA6397FP` (28p), `IC303 HM62W256LFP-7T`.<br/>Pots: `RV701, RV702, RV704` `[CONFIRMED]` | **Primary target (`PU-8 OC/SCEI`).** `xStation` & `PicoStation`: **Yes** (`IC309` lift `44,63,66,69`, wire `IO16`, 3R underneath + R/L osc. on top).<br/>`PSIO`: Yes `[CONFIRMED]` |
| **PU-9** | `0-369-414-02` `[CONFIRMED]` | Kiosk/Demo `NOT FOR SALE, SONY` (`DTL-H1201`) `[CONFIRMED]` | No retail BIOS (`[UNKNOWN]` detailed clocks) | `[UNKNOWN]` | `[UNKNOWN]` | `[UNKNOWN]` | `[UNKNOWN]` | `[UNKNOWN]` | `[UNKNOWN]` | **80p** `MC68HC705L16CFU` (ROM internal / sticker `"7/24, 2.'E"`) `[CONFIRMED]` | `[UNKNOWN]` (7-pin PSU confirmed) | `[UNKNOWN]` |
| **PU-16** | `1-665-191-11` + daughterboard `MP-45 1-665-192-11` `[CONFIRMED]` | 1996–1997.<br/>`SCPH-5903` (Asia VCD, white) `[CONFIRMED]` | `NTSC-J` / Asia.<br/>Main: `X101/X201/X302 4.000`; MP-45: `X103 45M`, `X104 12M`, `X105 28.636MHz` `[CONFIRMED]` | `CXD8530CQ` `[CONFIRMED]` (`psdevwiki/CPU`) | **4× 28p** (`[INFERRED]` base Late PU-8) | `CXD8561BQ` (`psdevwiki/GPU`) + 100p SGRAM `[INFERRED]` | `IC202 TDA8771H/AH` + `IC110` (MP-45) + `IC501 CXA1645M` + muxes `4053C`/`NJM2283` `[CONFIRMED]` | `IC308 CXD2925Q` + audio mux `4053C` `[CONFIRMED]` | **44p 1MB** `M538032E-02` (`MSM538032E`) `[CONFIRMED]` | **52p** `SC430924PB` (`C 4021`, `vC2 VCD` cmd `1Fh` Port F, `96-08-15`) `[CONFIRMED]` | `IC305 CXD1815Q`, `IC309 CXD2510Q`, `BA6397FP`, + `MP-45` (`CXD1852AQ` MPEG-1, `CXP10224-603R`).<br/>Pots: `RV701, RV702, RV704` `[CONFIRMED]` | `xStation`: Yes (`tzmwx`).<br/>`PicoStation`: **Anomaly reported on `tzmwx` (incompatible in practice with stock firmware)** `[CONFIRMED]` |
| **PU-18** | `1-664-537-11`, `-21`, `-31`, `-41`, `-52`, `-62`, `-72`, `-82` `[CONFIRMED]` | May 1997 – Apr 1998.<br/>`SCPH-5500/5501/5502/5503/5552`, a few early `700x/750x` `[CONFIRMED]` | NTSC-J / U / PAL.<br/>`X101 67.737` + `X201 53.xx`; **NO `X302`** (`IC304.14` gets `4.2336 MHz` from `IC701.68 FSOF`) `[CONFIRMED]` | `CXD8606Q` / `CXD8606AQ` (208p) `[CONFIRMED]` | **`-11,-21,-52,-62`: 4× 28p**.<br/>**`-31,-41,-72,-82`: 1× 70p** (`K4Q153212M-JC60` / `T7X16`) `[CONFIRMED]` | `CXD8561BQ` (208p) + 100p SGRAM (`KM4132G271BQ-10`) `[CORROBORATED]` | DAC integrated/external `[CORROBORATED]` + `CXA1645M` (`216:2922`, see `DOC_G`) | `IC308 CXD2925Q` (100p) + `IC310` 40p (`[INFERRED]`) | **32p** 512Kx8 (`SONY 2030`) `[CONFIRMED]` | **52p** `MC68HC05G6` (`SC430925PB` `1030`, `29PB` `3030`, `30PB` `2030`).<br/>ROM: `vC2 (a.jap / a)` (`96-09-12`, `97-01-10`) `[CONFIRMED]` | **`IC701 CXD2545Q`** (100p DSP+Servo), `IC305 CXD1815Q` (100p), `IC303 CXK5V8257BTM`, `IC703 CXA1791N` (20p RF), `BA6392FP` (28p).<br/>Single pot: **`RV703`** `[CONFIRMED]` | **Next target (`PU-18`).** `xStation` & `PicoStation`: **Yes** (`IC701` lift 8 pins `45,46,47,56,74,77,78,80` + 1R underneath `APLL`).<br/>`PSIO`: Yes `[CONFIRMED]` |
| **PU-20** | `1-668-413-12`, `-21`, `-22`, `-32`, `-42` `[CONFIRMED]` | Apr – Aug 1998.<br/>Most `SCPH-700x`, `SCPH-7503` `[CONFIRMED]` | NTSC / PAL.<br/>*Conflict `psx-spx`*: `X101+X201` vs one crystal + `IC204 CY2081 SL-500` `[CONFIRMED]` | `CXD8606BQ` (208p) `[CONFIRMED]` | `-12/-21`: 4× 28p.<br/>**`-22+`: 1× 70p** `[CONFIRMED]` | `CXD8561AQ` / `BQ` / `CQ` (208p) + SGRAM `[CONFIRMED]` | `IC502`: **`CXA2106R`** or **`BH7240AKV`** (48p DAC+Encoder) `[CONFIRMED]` | `IC308 CXD2925Q` (100p) `[CONFIRMED]` | **32p** 512Kx8 `[INFERRED]` | **52p** `MC68HC05G6` (`SC430934PB`, `SC430935PB`).<br/>ROM: `vC2 b` (`97-08-14`) `[CONFIRMED]` | **`IC720 CXD1817R`** (144p DSP+Servo+Decoder+SRAM), `CXA2550N` (20p RF), `BA5977FP` (28p). No components underneath.<br/>Single pot: **`RV703`** `[CONFIRMED]` | `PicoStation`/`xStation`: **Incompatible** (DSP↔decoder bus inside `CXD1817R`).<br/>`PSIO`: Yes `[CONFIRMED]` |
| **PU-22** | `1-671-858-11`, `-12`, `-21`, `-22`, `-32` `[CONFIRMED]` | Aug 1998 – May 1999.<br/>Late `SCPH-750x`, `9903`, early `900x` `[CONFIRMED]` | NTSC / PAL.<br/>One crystal `X201` (`17.734` PAL / `14.318` NTSC) + `IC204` (`CY2081`/`2294A`) `[CONFIRMED]` | `CXD8606BQ` (208p) `[CONFIRMED]` | **1× 70p** `[CORROBORATED]` | `CXD8561AQ` / `CQ` (208p) + 100p SGRAM `[CONFIRMED]` | `IC502 CXA2106R-T4` / `BH7240AKV` `[CORROBORATED]` | **`IC732 CXD2938Q`** (208p, DAC integrated, no AK4309) + `IC405 NJM2100E` + `IC310` `5.0V` `[CONFIRMED]` | **32p** 512Kx8 `[INFERRED]` | **52p** `MC68HC05G6` (`SC430938PB`, `39PB`, `40PB`).<br/>ROM: `vC3 a` (`98-06-10`) `[CONFIRMED]` | `IC732 CXD2938Q`, `IC723 CXA2575N-T4` (20p RF), `IC722 BA5977FP` / `AN8732SB`. **No potentiometers** `[CONFIRMED]` | `PicoStation`/`xStation`: **Incompatible**.<br/>`PSIO`: Yes (last with PIO `CN103`) `[CONFIRMED]` |
| **PU-23** | `1-674-987-11`, `-21`, `-31`, `-41`, `-51` `[CONFIRMED]` | May 1999 – Aug 2000.<br/>Late `SCPH-900x` (no `CN103` PIO; ctrl via `CN102`) `[CONFIRMED]` | NTSC / PAL.<br/>One crystal `X201` + `IC204` `[CONFIRMED]` | `CXD8606BQ` (208p) `[CONFIRMED]` | **1× 70p** `[CORROBORATED]` | `CXD8561CQ` (208p) + 100p SGRAM 1MB `[CONFIRMED]` | `IC502 CXA2106R-T4` / `BH7240AKV` `[CORROBORATED]` | `IC732 CXD2938Q` `[CONFIRMED]` + `IC310`: on `-41`, **TSOP-II** `NN514256ALTT-50` `[CONFIRMED]` | **32p** 512Kx8 `[INFERRED]` | **52p** `MC68HC05G6` (`SC430942PB`, `44PB`).<br/>ROM: `vC3 b` (`99-02-01`) `[CONFIRMED]` | `IC732 CXD2938Q`, `IC723 CXA2575N-T4`, `BA5977FP` / `AN8732SB`. No pots `[CONFIRMED]` | `PicoStation`/`xStation`: **Incompatible**.<br/>`PSIO`: Very difficult direct soldering.<br/>`ArcStation`: Yes `[CORROBORATED]` |
| **PM-41** | `1-679-335-11`, `-21`, `-31`, `-41`, `-51`, `-61` `[CONFIRMED]` | Jun 2000+.<br/>`SCPH-100/101/102/103` (PS one). Ext. supply `7.5V` `[CONFIRMED]` | NTSC / PAL.<br/>`X201` (`17.734`/`14.318`) + `IC204 CY2081 SL-509/500` or `2294A` `[CONFIRMED]` | `CXD8606BQ` / `CXD8606CQ` (208p) `[CONFIRMED]` | **1× 70p** (`K4Q153212M-JC60` / `T7X16`; `/OE=GND`) `[CONFIRMED]` | `-11..-51`: `CXD8561CQ` + `IC201 K4G163222A-PC70` (1MB only).<br/>`-61`: **`CXD9500Q`** (SGRAM on-chip) `[CONFIRMED]` | `IC502 CXA2106R-T4` (`-21` with incomplete RGB; `-51` OK) `[CONFIRMED]` | `IC732 CXD2938Q` (208p) + `IC405 NJM2174` (14p) + `IC310 M11B416256A-35J` (SOJ `5.0V`) `[CONFIRMED]` | **32p** `M534031E-47` / `M27V401D-41` (`Pin1=A19`) `[CONFIRMED]` | **52p** `MC68HC05G6PB` (`SC430943PB`, `G63C 185`).<br/>ROM: `vC3 b` (`99-02-01`) `[CONFIRMED]` | `IC732 CXD2938Q`, `IC723 CXA2575N-T4`, `IC722 BA5947FP` / `AN8732SB` (28p), `KSM-440BAM`. No pots `[CONFIRMED]` | `PicoStation`/`xStation`: **Incompatible**.<br/>`ArcStation`: Yes `[CORROBORATED]` |
| **PM-41 (2)** | `-71` (`P-161125S-31-71`), `-81`, `-82` (`1-679-335-82`) `[CONFIRMED]` | Through Dec 2004 (`"4D"`).<br/>`SCPH-100..103` late models `[CONFIRMED]` | NTSC / PAL.<br/>`X201` + `IC204` (`2294A`/etc.) `[CONFIRMED]` | `CXD8606CQ` / last silicon `[INFERRED]` | **1× 70p** (`-82` switches to PS2 IOP-RAM package) `[CONFIRMED]` | **`CXD9500Q`** (VRAM on-chip, no `IC201`) `[CONFIRMED]` | `IC502 CXA2106R-T4` `[INFERRED]` | **`IC732 CXD2941R`** (176p, **SPU-RAM on-chip**, no `IC310`) `[CONFIRMED]` | **32p** `M534031E-47` `[CONFIRMED]` | **52p** (`SC430947`, `48PB`, `49`, `52`).<br/>ROM: `vC3 c` (`A1-03-06`) `[CONFIRMED]` | `IC732 CXD2941R`, `IC723 CXA2575N-T4`, `IC722 BA5947FP` / `AN8732SB`. No pots `[CONFIRMED]` | `PicoStation`/`xStation`: **Incompatible**.<br/>`ArcStation`: Yes `[CORROBORATED]` |

### 3.2 Conflicting or ambiguous primary sources

Cross-checking `psx-spx` against `psdevwiki` revealed four discrepancies.

1. **`PU-18` Main RAM (4× 28 pins vs. 1× 70 pins)**
   - *Conflict* — `psx-spx` says in one section that `PU-18` introduced `single 32bit Main RAM`, but another table lists `IC106..IC109 (four 28pin chips, on PU-8, PU-18 boards)`.
   - *Resolution (`psdevwiki/Motherboards` `[CONFIRMED]`)* — Both are partly correct depending on the **subrevision**. In the `PU-18 (1-664-537-xx)` family, boards **`-11, -21, -52, -62`** retain **4 8-bit DRAM chips**. **`-31, -41, -72, -82`** use **1 32-bit DRAM chip (70 pins)**. On `LATE-PU-8`, **`-41/-42`** already use a single RAM chip.

2. **`PU-20` clock system (`X101` vs. one crystal + `IC204`)**
   - *Conflict* — The clock summary in `psx-spx` groups `PU-20` with `PU-7..PU-18` (`67.737 MHz` + `53.20/53.69 MHz`), but the section on `IC204` says `"PSone, and PSX/PU-20 and up"` with `"single oscillator, and CY2081 SL-500 divider"`.
   - *Partial resolution (`[CORROBORATED]` / `[UNKNOWN]`)* — Both `PU-20` and `PU-22` adopted an integrated encoder (`CXA2106R` / `BH7240AKV`). `PU-22+` uses `IC204` + a crystal of `17.734`/`14.318 MHz`. High-resolution photos of a `PU-20` (`1-668-413-xx`) are needed to determine whether `IC204` first appeared on `PU-20` or `PU-22` (see `DOC_G`).

3. **Misprint “206-pin GPU” vs. actual 208 pins in `psx-spx`**
   - *Resolution (`[CONFIRMED]`)* — The heading in `psx-spx` says `"New 206-pin GPU"`, but the table and summary list exactly **208 pins** (`CXD8561xQ` / `CXD9500Q`). The color note in `psx-spx` mentions `"GPU pin 154"`. The correct table places `FSC` on **pin 153** and `VDD` on **pin 154**.

4. **Key differences between `EARLY-PU-8` (`-11/-12/-13`) and `LATE-PU-8` (`-21/-22/-23/-41/-42`) for `PicoStation`**
   - Quick visual checks without removing shielding from every IC (`[CONFIRMED]` via `x-station` wiki + `PsNee` + `psdevwiki`)
     1. **Board marking** — `1-658-467-11/-12/-13` = **EARLY**, `1-658-467-21/-22/-23/-41/-42` = **LATE**.
     2. **GPU/VRAM (top)** — 2× VRAM 64p + `IC207` (`CXD2923AR`) + GPU 160p (`CXD8514Q`) = **EARLY**, 1× SGRAM 100p + RGB DAC 44p (`TDA8771H`/`MC141685FT`) + GPU 208p (`CXD8561Q`) = **LATE**.
     3. **Mechacon `IC304`** — Larger rectangular or square **80-pin** package (`MC68HC05L16`, `4246xx`) = **EARLY**, smaller square **52-pin** package (`MC68HC05G6`, `SC4309xx`) = **LATE**.
     4. **BIOS `IC102`** — 40 pins (`EARLY` and possibly transitional `-21`) vs. 32 pins (from `-22`).

---

## 4. Mechacon firmware versions (`IC304` — HC05 Mask ROM) `[CONFIRMED]`

With power on, query the version with **`19h, 20h`** (`INT3(yy, mm, dd, ver)`) and the region with **`19h, 22h`** (from `vC1+`).

| Sub-CPU / Package | Marking / Mask | CRC32 (dump) | `19h,20h` (`yy-mm-dd, ver`) | `19h,22h` String / Notes | Board / Model |
|---|---|---|---|---|---|
| Sony `CXP82300` (SPC700 80p) | Piggyback `27C256A-15` EPROM | — | `94-11-28, 01h` (debug) | `v01` debug | `DTL-H2000` (dev kit PCI) |
| `MC68HC05L16` (80p) | `Sony E35D, 424666 185, SSAD9441D` | `60BC954E` | `94-09-19, C0h` (`vC0 a`) | `INT5(11h,10h)` (JP only `"SCEI"`) | `SCPH-1000` JP (`PU-7 1-655-322-11`) |
| `MC68HC05L16` (80p) | `Sony E35D, 424660 185, SSAK9502A` | `F82A2A46` | `94-11-18, C0h` (`vC0 b`) | JP only `"SCEI"` | `SCPH-1000/3000` JP (`PU-7 -13/-15`) |
| `MC68HC705L16CFU` (80p) | `D62P SSAW9601A` | — | `(DTL)` | Region-free / CD-R | `DTL-H1000` (`PU-7 -14`), `PU-9` (`"7/24, 2.'E"`) |
| `MC68HC05L16` (80p) | `424686` (`SSBP9539B`) | `BB134697` | `95-05-16, C1h` (`vC1 a`) | `"for Europe"` (`SCEE`) | `SCPH-1002` PAL (`EARLY-PU-8 -11`) |
| `MC68HC05L16` (80p) | `424659` (`SSAC9539A`) | `426C05E7` | `95-07-24, C1h` (`vC1 b`) | `"for U/C"` (`SCEA`) | `SCPH-1001` US (`EARLY-PU-8 -11`) |
| `MC68HC05L16` (80p) | `424684` (`SSAM9542B`) | `84D46B2A` | `95-07-24, C1h` (`vC1 b`) | `"for Europe"` (`SCEE`) | `SCPH-1002` PAL (`EARLY-PU-8 -11`) |
| `MC68HC05G6` (52p) | `C 1021 SC430916PB` | `A730082B` | `95-07-24, C1h` (`vC1 b`) | `"for Japan"` (`SCEI`) | `SCPH-5000` JP (`LATE-PU-8 -42`) |
| `MC68HC05G6` (52p) | `C 3021 SC430917PB` | `96A79014` | `95-07-24, C1h` (`vC1 b`) | `"for Europe"` (`SCEE`) | `SCPH-1002` PAL (`LATE-PU-8 -22`) |
| `MC68HC05G6` (52p) | `C 2021 SC430918PB` | `1617EC6A` | `95-07-24, C1h` (`vC1 b`) | `"for U/C"` (`SCEA`) | `SCPH-1001` US (`LATE-PU-8 -23`) |
| `MC68HC05G6` (52p) | `D 2021 SC430920PB` | `7455BB05` | `95-07-24, D1h` (`vD1` debug) | `"for US/AEP"` (region-free + CD-R) | `DTL-H1202` (`LATE-PU-8 -43`), `DTL-H2500` |
| `MC68HC05G6` (52p) | `W2021 SC430926PB` / `W3021 27PB` | `DF333241` | `96-08-18, C1h` (`vC1` Yaroze) | `"for NETNA"` (`SCEI/E/A/W`) | `DTL-H3001/3002` Yaroze (`LATE-PU-8 -23`) |
| `MC68HC05G6` (52p) | `C 4021 SC430924PB` | `AB3E59EB` | `96-08-15, C2h` (`vC2 VCD`) | Cmd `1Fh` Port F (code ~`vC1`) | `SCPH-5903` VCD (`PU-16 -11` + `MP-45`) |
| `MC68HC05G6` (52p) | `C 1030 SC430925PB` | `A627277A` | `96-09-12, C2h` (`vC2 a.jap`) | `"for Japan"` (`SCEI`) | `SCPH-5500` JP (`PU-18 -11`) |
| `MC68HC05G6` (52p) | `C 3030 SC430929PB` / `2030 30PB` | `BA87A3E0` / `2A93140F` | `97-01-10, C2h` (`vC2 a`) | `"for Europe"` / `"for U/C"` | `SCPH-5502` / `5501` (`PU-18 -62`) |
| `MC68HC05G6` (52p) | `C 1040 SC430934PB` / `3040 35PB` | `F38341C4` / `33899F2A` | `97-08-14, C2h` (`vC2 b`) | JP / PAL | `SCPH-7000/7002` (`PU-20 -22/-32`) |
| `MC68HC05G6` (52p) | `C 1050 38PB` / `3050 39PB` / `2050 40PB` | `191772D1` / `9EAFB045` / `184D34B6` | `98-06-10, C3h` (`vC3 a`) | JP / PAL / US | `SCPH-7500/7502/7501` (`PU-22 -11/-32`) |
| `MC68HC05G6` (52p) | `C 1060 42PB` / `3060 43PB` / `2060 44PB` | `7F90B681` / `2669A1A7` / `BD117489` | `99-02-01, C3h` (`vC3 b`) | JP / PAL / US | `PU-23` (`-11`) & `PM-41` (`-51`) |
| `MC68HC05G6` (52p) | `C 3070 SC430948PB` (+ `47/49/52`) | `0E8AD915` | `A1-03-06, C3h` (`vC3 c`) | 06 Jun 2001 | `PM-41(2)` (`-71/-82`) |

*Note on `SCEx`. Although `GetID` and other commands on `PU-8`/`PU-18` depend on the Mechacon firmware above, the disc image does **not** determine the `SCEx` string PicoStation must send. Validation of `SCEx` is performed by the **console’s HC05** `[CONFIRMED]`. A Japanese `SCEI` console therefore needs `"SCEI"` from the modchip or PicoStation and a BIOS patch or bootloader to bypass the BIOS region lock for imported games `[CONFIRMED]`.*
