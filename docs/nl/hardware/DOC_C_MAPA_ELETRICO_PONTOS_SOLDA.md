[Português (BR)](../../hardware/DOC_C_MAPA_ELETRICO_PONTOS_SOLDA.md) · [English](../../en/hardware/DOC_C_MAPA_ELETRICO_PONTOS_SOLDA.md) · **Nederlands**

# Document C — Bedrading per pin, printsporen en soldeerpunten (`PU-8`, `PU-18` en vergelijking)

> Dit document vergelijkt `psx-spx/pinouts`, de officiële `xStation` handleidingen (`EARLY-PU-8`, `LATE-PU-8`, `PU-18`, `PU-7`), het `paulocode/picostation_pcb.kicad_sch` schema (gecontroleerd tot op de draadcoördinaten in de S-expressies), `boards/picostation_*.cmake`, `PsNee` (`PU-8`/`PU-18`), `psdevwiki` en `PicoStation-main`.

---

## 1. Fysieke scheiding, losgemaakte pinnen (`LIFT PIN`) & verwijderde passieve onderdelen `[BEVESTIGD]`

Om `PicoStation`/`xStation` de bussen te laten overnemen zonder **conflicterende push-pulluitgangen** (twee digitale drivers die tegelijk `3.3V` en `0V` afdwingen) en de klok/QSB te isoleren, zijn de volgende ingrepen nodig.

| Revisie | IC | Losgemaakte pinnen (`LIFT PIN`) | Verwijderde passieve onderdelen | Extra draden buiten de QSB-footprint | Elektrische reden |
|---|---|---|---|---|---|
| **`PU-7`** (`1-655-322-xx`) | `IC309 CXD2516Q` (100p) | **`11`, `14`, `18`, `72`** `[BEVESTIGD]` | Boven: **1 kleine weerstand + 1 filter** bij `X101 67MHz`. Onder: **3 weerstanden** `[BEVESTIGD]` | **`APLL`** (paars) + **`LIDSW`** (geel) `[BEVESTIGD]` | Isoleer C2PO/SCOR/SQSO/SENS en I2S-lijnen + klok `APLL` van DSP `CXD2516Q` `[ONDERBOUWD]` |
| **`EARLY-PU-8`** (`1-658-467-11/-12/-13`) | `IC309 CXD2510Q` (80p) | **`44` (`DA06-C2PO`), `63` (`SCOR`), `66` (`SQSO`), `69` (`SENS`)** `[BEVESTIGD]` | Boven (paars gebied `X101 67MHz`): **1 kleine weerstand + 1 filter** `[BEVESTIGD]`.<br/>Onder: **3 SMD-weerstanden** vóór plaatsing van de QSB `[BEVESTIGD]` *(aanduidingen `Rnnn` `[ONBEKEND]`; lijnen `DA15/DA16/LRCK` `[AFGELEID]`)* | **`APLL`** (paars) + **`IO35`** (geel — `DOOR` / Shell Open `[ONDERBOUWD]`) `[BEVESTIGD]`. Knip het onderste kunststof pennetje in de behuizing weg `[BEVESTIGD]` | Isoleer de 4 directe pinnen zonder serieweerstand en onderbreek de 3 serieweerstanden van de I2S-bus (`32/34/35 → IC305.84/85/86`) en ontkoppel de oscillator van `APLL` `[ONDERBOUWD]` |
| **`LATE-PU-8`** (`1-658-467-21..-42`) *(Primair doel)* | `IC309 CXD2510Q` (80p) | **`44` (`DA06-C2PO`), `63` (`SCOR`), `66` (`SQSO`), `69` (`SENS`)** `[BEVESTIGD]` | Boven (paars gebied `X101 67MHz`): **1 kleine weerstand + 1 filter** `[BEVESTIGD]`.<br/>Onder: **3 SMD-weerstanden** vóór plaatsing van de QSB `[BEVESTIGD]` (`Rnnn` `[ONBEKEND]`; `DA15/DA16/LRCK` `[AFGELEID]`) | **`IO16`** `[BEVESTIGD]`. Knip het onderste kunststof pennetje in de behuizing weg `[BEVESTIGD]` | Zelfde scheiding als bij `EARLY-PU-8`. Bij de Late PU-8-QSB loopt de verbinding van pad `APLL` via de print en die van `IO16` via een dunne draad `[ONDERBOUWD]` |
| **`PU-18`** (`1-664-537-11..-82`) *(Volgend doel)* | `IC701 CXD2545Q` (100p) | **`45` (`LRCK`), `46` (`DA16`), `47` (`DA15`), `56` (`C2PO`), `74` (`SCOR`), `77` (`SQSO`), `78` (`SQCK`), `80` (`SENS`)** `[BEVESTIGD]` | Onder (bij **`OSC V67.737 KDS813`**): **1 kleine SMD-weerstand** (paars gebied) `[BEVESTIGD]` (`Rnnn` `[ONBEKEND]`) | **`APLL`** aangesloten op de pad **direct boven de verwijderde weerstand** `[BEVESTIGD]`. Knip het onderste kunststof pennetje weg en krab het soldeermasker van de via’s links en rechts van de QSB `[BEVESTIGD]` | `IC701.68` levert **`FSOF = 4.2336 MHz`** voor `IC304.14` (`OSC1`) — `IC701` mag NIET worden uitgeschakeld! Maak daarom alle 8 pinnen los (ook `I2S` en ingang `78 SQCK`) `[BEVESTIGD]` |

> **Belangrijke meetopmerking bij `PU-8` overklokken (`oscillator verwijderd` in `HANDOFF.md`)**
> Officiële stap 5 van `xStation` voor `EARLY/LATE-PU-8` vereist al verwijdering van de weerstand en het filter naast `X101`. Bij overgeklokte consoles is `X101` verwijderd en kreeg de CPU een eigen oscillator, bijvoorbeeld `80 MHz` op losgemaakte pin `IC103.4`, of `PicoStation GPIO 21` levert `67.800 MHz` aan `APLL`. **Het klokcircuit van de doelconsole is dus al rechtstreeks aangepast.** Zie voor de gevolgen voor `PU8_OC` vs. `PU18_OC` en de 2 kalibratiebytes `DOC_F`. Zie voor de controle op de print `DOC_G`.

---

## 2. Schema van de interfaceprint `picostation_pcb` & 20-polige FFC-connector `[BEVESTIGD]`

Rechtstreeks afgeleid uit de ligging van de draden en de labels in [`picostation_pcb.kicad_sch`](https://github.com/paulocode/picostation_pcb/blob/main/picostation_pcb.kicad_sch) in combinatie met `boards/picostation_pico1.cmake`.

- **Spanningsregeling en beveiliging (`U1`, `D1`, `C1`, `C2`, `R1`, `D2`)**
  - Ingang `J2.2` (`+7.5V..+7.92V` beveiligd door PS1-printzekering `CCP2E20` = `800 mA`) → condensator `C1 (10 µF)` → `U1 (LM78M05 TO-252)` → `+5.0V` → condensator `C2 (10 µF)` + indicatieled (`R1 2.2 kΩ` in `.kicad_sch` / stuklijst vermeldt `R2 4.7 kΩ` → `D2 LED` → `GND`) + **Schottkydiode `D1 (1N5819)`** (anode aan `U1.VO`, kathode aan `J3.39 VSYS`) `[BEVESTIGD]`.
  - **Functie van `1N5819`** — De doorlaatspanning van `~0.35–0.45 V` brengt `VSYS` op `~4.55–4.65 V` (binnen het `1.8V–5.5V` bereik van de buck-boostregelaar van de Pico `RT6150`) en **voorkomt terugvoeding (`backfeed`) van de USB-aansluiting van de pc `VBUS +5V` naar de +7.5V-voedingslijn van de PlayStation** tijdens programmeren of debuggen via USB met aangesloten FFC `[ONDERBOUWD]`.
- **SD-connector (`J1`)** — `1:+3V3 (J3.36)`, `2:GP9 (SD_CS)`, `3:GP11 (SD_MOSI)`, `4:GP10 (SD_SCK)`, `5:GP8 (SD_MISO)`, `6:GND` `[BEVESTIGD]`.
- **20-polige FFC-connector (`J2`: `TE_2-84952-0`, steek `1.0 mm`, ondercontact, omgekeerde FFC van 20p en 200mm met de blauwe kant boven op de QSB, compatibel met de xStation-QSB) `[BEVESTIGD]`**

| Pin `J2` (`FFC`) | KiCad-net (`picostation_pcb`) | GPIO `pico1` | PS1 / PicoStation signaal | Equivalent `xStation` (ESP32 / 20p-kabel) | Richting (ODE) | Niveau |
|---|---|---|---|---|---|---|
| **`1`** | `GND` | `GND` | Referentiemassa | `GND` | Power/Ref | `0 V` |
| **`2`** | `J2_Pin2` → `U1.VI` (`78M05`) | `VSYS` (via `78M05`+`1N5819`) | `+7.5V / ~7.9V` (via `PS601`/`PSxxx`) | `8V / LDO IN` | Power IN | `+7.69–7.92 V` |
| **`3`** | `pico_GP4` | `GPIO 4` | **`SCEX_DATA`** (`SCEA`/`SCEE`/`SCEI` 250 bps) | `PSNee / GP27` | OUT | `3.3V / Hi-Z` |
| **`4`** | `pico_GP16` | `GPIO 16` | **`DA16`** (`SDTA48` → `IC305.85`) | `DATA_OUT / GP26` | OUT (PIO0 SM0) | `3.3V CMOS` |
| **`5`** | `pico_GP19` | `GPIO 19` | **`SQSO`** (`SUBQ` → `IC304.24`) | `Subq / GP25` | OUT (PIO0 SM2/3) | `3.3V CMOS` |
| **`6`** | `pico_GP27A1` | `GPIO 27` | **`CMD_CK`** (`CLOK` van `IC304.45`) | `CLOK / GP33` | IN (PIO0 SM1 `jmp_pin`) | `3.5V CMOS` |
| **`7`** | `pico_GP26A0` | `GPIO 26` | **`CMD_DATA`** (`DATA` van `IC304.43`) | `Data / GP32` | IN (PIO0 SM1 `in_pins`) | `3.5V CMOS` |
| **`8`** | `pico_GP6` | `GPIO 6` (`plus: 20`) | **`DOOR`** (`SHELL_OPEN` → `IC304.19`) | `LID Switch / GP35` | IN (IRQ 50ms deb.) | `3.5V CMOS` |
| **`9`** | `pico_GP0` | `GPIO 0` | **`XLAT`** (van `IC304.44`) | `XLAT / GP34` | IN (IRQ fall) | `3.5V CMOS` |
| **`10`** | *(Niet aangesloten op `J2/J4`)* | — | Ongebruikt (`NC`) | `N/C / GP39` | — | — |
| **`11`** | `GND` | `GND` | Referentiemassa | `GND` | Power/Ref | `0 V` |
| **`12`** | `pico_GP21` | `GPIO 21` | **`CLK`** (`67.800 MHz` PWM) | `APLL_CLK_OUT / GP16` | OUT (PWM) | `3.3V` |
| **`13`** | `pico_GP1` | `GPIO 1` | **`SQCK`** (van `IC304.26`) | `SQCK / GP36` | IN (PIO0 SM2/3) | `3.5V CMOS` |
| **`14`** | `pico_GP15` | `GPIO 15` | **`DA15`** (`SCLK48` → `IC305.86`) | `BCK_OUT / GP4` | OUT (PWM) + IN PIO | `3.3V CMOS` |
| **`15`** | `pico_GP17` | `GPIO 17` | **`LRCK`** (→ `IC305.84`) | `WS_OUT / GP5` | OUT (PWM) + IN Poll | `3.3V CMOS` |
| **`16`** | `pico_GP14` | `GPIO 14` | **`SENS`** (→ `IC304.23`) | `SENS / GP19` | OUT | `3.3V CMOS` |
| **`17`** | `pico_GP7` | `GPIO 7` (`plus: 22`) | **`RESET`** (`/RES`) | `RST / GP21` | BIDIR (Open-Drain) | `3.5V CMOS` |
| **`18`** | `GND` | `GND` | Referentiemassa | `GND` | Power/Ref | `0 V` |
| **`19`** | `pico_GP18` | `GPIO 18` | **`SCOR`** (→ `IC304.31`) | `SC* / GP22` | OUT | `3.3V CMOS` |
| **`20`** | `pico_GP2` | `GPIO 2` | **`LMTSW`** (`/POS0` → `IC304.18`) | `Limit Switch / GP23` | OUT | `3.3V CMOS` |

*Bij `picostation_pcb.kicad_sch`, lopen pinnen `DA06-C2PO` en `WFCK` **niet via de FFC naar de Pico**. Ze liggen aan `GND` aan de kant van de QSB en het moederbord. `J2` en `J4` zijn 1:1 parallel aangesloten als 20-polige debugaansluiting `[BEVESTIGD]`.*

---

## 3. Verbindingen per net, bronpin, bestemming, passieve onderdelen, massa en conflicten

> **Conventie voor `IC304` 80p (`EARLY-PU-8` / `PU-7`)** — De pintoewijzing per poort (`PA0..7`, `PB0..7`, `PC0..7`, `PD1..7`) tussen `MC68HC05L16` (80p) en `MC68HC05G6` (52p) is gemarkeerd als `[AFGELEID]` op grond van de overeenkomst tussen de Motorola-poorten `[BEVESTIGD]` in `steps/216`.

| Net | `GPIO pico1` / `plus` | `FFC J2` | Oorspronkelijke bron (`PU-8` / `PU-18` / `PM-41`) | Bestemming origineel / ODE | `IC304` `80p` (`EARLY-PU-8`) `[INF]` | `IC304` `52p` (`LATE-PU-8`/`PU-18`) `[CONF]` | Bekende passieve onderdelen in het pad | Losmaken / Isolatie (`PU-8` vs `PU-18`) | Gedrag / Kans op conflict |
|---|---|---|---|---|---|---|---|---|---|
| **`XLAT`** | `0` / `0` | `J2.9` | `IC304` (`PortD.2`) | `PU-8`: `IC309.72` + `IC702.20` (`XLT`)<br/>`PU-18`: `IC701.87`<br/>`PM-41`: `732.75` / `.94` | `49` (`BP2/PD2`) | `44` (`XLAT`) | **`22 Ω`** in serie (`216:836,1422`) `[ONDERBOUWD]` | Niet losmaken `[BEVESTIGD]` | IN (neergaande flank activeert `MechCommand::processLatchedCommand()`). **Conflict met `PICO_DEFAULT_UART_TX_PIN=0` bij actieve UART-debugging.** `[BEVESTIGD]` |
| **`CMD_DATA`** | `26` / `26` | `J2.7` | `IC304` (`PortD.1`) | `PU-8`: `IC309.71` + `IC702.21`<br/>`PU-18`: `IC701.86`<br/>`PM-41`: `732.74` / `.93` | `50` (`BP1/PD1`) | `43` (`DATA`) | **`22 Ω`** in serie (`216:836,1421`) `[ONDERBOUWD]` | Niet losmaken `[BEVESTIGD]` | IN (PIO0 SM1 `in_pins` basis, vereist `GPIO_CMD_CK == GPIO_CMD_DATA + 1`). `[BEVESTIGD]` |
| **`CMD_CK`** | `27` / `27` | `J2.6` | `IC304` (`PortD.3`) | `PU-8`: `IC309.74` + `IC702.19`<br/>`PU-18`: `IC701.88`<br/>`PM-41`: `732.76` / `.95` | `48` (`BP3/PD3`) | `45` (`CLOK`) | **`22 Ω`** in serie (`216:836,1423`) `[ONDERBOUWD]` | Niet losmaken `[BEVESTIGD]` | IN (PIO0 SM1 `jmp_pin`, controle op rustniveau HIGH `30ms` bij het opstarten). `[BEVESTIGD]` |
| **`SENS`** | `14` / `14` | `J2.16` | `PU-8`: `IC309.69`<br/>`PU-18`: `IC701.80`<br/>`PM-41`: `732.82` / `.92` | `IC304` (`PortB.7`) | `38` (`PB7/KWI7`) | `23` (`SENSE`) | Geen gedocumenteerd `[ONBEKEND]` | **`PU-8`: LOSMAKEN `IC309.69`**<br/>**`PU-18`: LOSMAKEN `IC701.80`** `[BEVESTIGD]` | OUT (mux 1-bit `m_sensData[]`). **KRITIEK conflict als de pin vast blijft.** `[BEVESTIGD]` |
| **`SCOR`** | `18` / `18` | `J2.19` | `PU-8`: `IC309.63`<br/>`PU-18`: `IC701.74`<br/>`PU-20`: `IC720.49` | `IC304` (`PortC.7` IRQ1) | `46` (`PC7/IRQ1`) | `31` (`SCOR`) | Geen gedocumenteerd `[ONBEKEND]` | **`PU-8`: LOSMAKEN `IC309.63`**<br/>**`PU-18`: LOSMAKEN `IC701.74`** `[BEVESTIGD]` | OUT (actief-HOGE puls `75/150 Hz` als `GFS=1`). **KRITIEK conflict als de pin vast blijft.** `[BEVESTIGD]` |
| **`SQSO`** | `19` / `19` | `J2.5` | `PU-8`: `IC309.66`<br/>`PU-18`: `IC701.77`<br/>`PM-41`: `732.81` / `.91` | `IC304` (`PortC.0` SDI) | `39` (`PC0/SDI`) | `24` (`SUBQ`) | Geen gedocumenteerd `[ONBEKEND]` | **`PU-8`: LOSMAKEN `IC309.66`**<br/>**`PU-18`: LOSMAKEN `IC701.77`** `[BEVESTIGD]` | OUT (PIO0 SM3 `subq` 96b / SM2 `soct` 17b). **KRITIEK conflict als de pin vast blijft.** `[BEVESTIGD]` |
| **`SQCK`** | `1` / `1` | `J2.13` | `IC304` (`PortC.2` SCK) | `PU-8`: `IC309.67`<br/>`PU-18`: `IC701.78` | `41` (`PC2/SCK`) | `26` (`SQCK`) | Geen gedocumenteerd `[ONBEKEND]` | **`PU-8`: Niet losmaken**<br/>**`PU-18`: LOSMAKEN `IC701.78`** `[BEVESTIGD]` | IN (synchrone klok van HC05). **Conflict met `PICO_DEFAULT_UART_RX_PIN=1` bij actieve UART-debugging.** `[BEVESTIGD]` |
| **`DA15`** (`BCLK`) | `15` / `15` | `J2.14` | `PU-8`: `IC309.35`<br/>`PU-18`: `IC701.47` | `IC305.86` (`BCLK`) | — | — | `LATE/EARLY PU-8`: serieweerstand onderop verwijderd (`[AFGELEID]` 1 van 3R) | **`PU-8`: Verwijder serieweerstand (`3R` onderop)**<br/>**`PU-18`: LOSMAKEN `IC701.47`** `[BEVESTIGD]` | OUT PWM (`2.11875/4.2375 MHz`) + IN PIO0 SM0 sync (`DA16`). **KRITIEK conflict zonder isolatie.** `[BEVESTIGD]` |
| **`DA16`** (`DATA`) | `16` / `16` | `J2.4` | `PU-8`: `IC309.34`<br/>`PU-18`: `IC701.46` | `IC305.85` (`DATA`) | — | — | `EARLY/LATE PU-8`: 1 van 3R onderop verwijderd `[AFGELEID]` | **`PU-8`: Verwijder serieweerstand (`3R` onderop)**<br/>**`PU-18`: LOSMAKEN `IC701.46`** `[BEVESTIGD]` | OUT PIO0 SM0 (DMA 1176 dwords = 2352 B/sector). **KRITIEK conflict zonder isolatie.** `[BEVESTIGD]` |
| **`LRCK`** | `17` / `17` | `J2.15` | `PU-8`: `IC309.32`<br/>`PU-18`: `IC701.45` | `IC305.84` (`LRCK`) | — | — | `EARLY/LATE PU-8`: 1 van 3R onderop verwijderd `[AFGELEID]` | **`PU-8`: Verwijder serieweerstand (`3R` onderop)**<br/>**`PU-18`: LOSMAKEN `IC701.45`** `[BEVESTIGD]` | OUT PWM (`44.14/88.28 kHz`) + polling om DMA klaar te zetten. **KRITIEK conflict zonder isolatie.** `[BEVESTIGD]` |
| **`DA06-C2PO`** | `GND` | QSB→GND | `PU-8`: `IC309.44`<br/>`PU-18`: `IC701.56` | `IC305.87` (`C2PO`) | — | — | Aan massa op QSB (`values.h` L45) `[BEVESTIGD]` | **`PU-8`: LOSMAKEN `IC309.44`**<br/>**`PU-18`: LOSMAKEN `IC701.56`** `[BEVESTIGD]` | Blijft op `0V` (geen C2-fouten). **Directe kortsluiting naar GND als de pin vast blijft.** `[BEVESTIGD]` |
| **`WFCK`** | `GND` | QSB→GND | `PU-8`: `IC309.62`<br/>`PU-18`: `IC701.73` | — | — | — | `values.h` (`always GND`); `PM-41`: `SPU.5` sync modchip `[BEVESTIGD]` | Niet losmaken (`xStation`) `[BEVESTIGD]` | Passief netwerk van `WFCK` op `PU-8`/`PU-18` zonder schema: `[ONBEKEND]` (`DOC_G`). |
| **`LMTSW`** | `2` / `2` | `J2.20` | Sleeschakelaar (`CN702.12`) | `IC304` (`PortB.2`) | `33` (`PB2/KWI2`) | `18` (`LMTSW`) | Pull-up op print `[AFGELEID]` (`[ONBEKEND]` waarde) | Fysiek loopwerk **losgekoppeld** | OUT (`0` als `sector <= 3000`, `1` als `> 3000`). Kortsluiting als het optische loopwerk aangesloten blijft met de schakelaar gesloten naar GND! `[BEVESTIGD]` |
| **`DOOR`** | `6` / `20` | `J2.8` | Klepschakelaar (`SHELL_OPEN`) | `IC304` (`PortB.3`) | `34` (`PB3/KWI3`) | `19` (`DOOR`) | Pull-up/RC `[ONBEKEND]` | Niet losmaken; **loskoppelen/parallel solderen** (`IO35`/`IO16`) | IN (`HIGH = open`, `LOW = dicht`). **Let op** `tzmwx` adviseert te testen met gesloten klep om vastlopen bij het opstarten te voorkomen. `[BEVESTIGD]` |
| **`/RES`** | `7` / `22` | `J2.17` | `CN602.7` (`PU-8`), `CN602.5` (`PU-18`), `IC002/003` (`PM-41`) | `IC103.76` & `IC203` (`330 Ω`); `IC304`, `IC308.38`, `IC722.20` (`5.6 kΩ`); `IC305.89`, `IC309.70`, `IC701.81`, `IC702.22`, `CN103.2` `[BEVESTIGD]` | `20` (`/RESET`) | `13` (`/RES`) | **`330 Ω`** (CPU/GPU) en **`5.6 kΩ`** (HC05/SPU/Driver) `[BEVESTIGD]` | Niet losmaken `[BEVESTIGD]` | BIDIR **Gesimuleerde open drain**: houdt `LOW 300ms` vast bij opstarten en schakelt dan naar `GPIO_IN` (IRQ `50-999ms` / `>=1000ms`). **NOOIT actief HIGH aansturen.** `[BEVESTIGD]` |
| **`SCEX_DATA`** | `4` / `4` | `J2.3` | Wobble RF / Modchip | `PM-41`: `IC732.42 CEI` (via cap←`41 CEO` en R/D↔`IC723.10 VC`).<br/>`PU-8`/`PU-18`: exacte injectiepin (`DATA`/`GATE`/`SCIN`) `[ONBEKEND]` in tekst (alleen PNG’s in `PsNee`) | `[ONBEKEND]` | `17` (`PB1`: `CG` op 5500 `[ONDERBOUWD]`? N/C op PM-41) | Op `PM-41`: cap + weerstand/diode `[BEVESTIGD]` | Niet losmaken `[BEVESTIGD]` | OUT 250 bps 8N2 geïnverteerd (`"SCEA"/"SCEE"/"SCEI"`). **Controleer de verbinding op het QSB-punt aan de hand van het schema van `PsNee` (`DOC_G`).** `[ONDERBOUWD]` |
| **`CLK` (`APLL`)** | `21` / `21` | `J2.12` | `X101 67.737MHz` (`IC103.4 CRYSTALP`, `IC309.51 APTL`, `IC305.80..83` `[ONDERBOUWD]`) | Exacte bestemming van net `APLL` op print `PU-8` (`EARLY`/`LATE`) vs `PU-18` (boven de verwijderde weerstand naast `X101`) `[ONBEKEND]` in de tekst zonder schema | — | — | **`PU-8`**: 1 R + 1 filter bovenop verwijderd. **`PU-18`**: 1 kleine R onderop verwijderd `[BEVESTIGD]` | Verwijder passieve onderdelen bij `X101` `[BEVESTIGD]` | OUT PWM `67.800 MHz` (`271.2/4`). **Controleer bij PU-8 OC (oscillator verwijderd) op de werkbank waar de CPU- en cd-klokken binnenkomen (`DOC_G`).** |
| **`Si5351 I2C0`** | `SDA:12`/`8`, `SCL:13`/`9` *(pico2: `31`!)* | — | Printuitbreiding `PicoStation` | `Si5351A` addr `0x60` → `CLK1=53.203425M`, `CLK2=53.693175M` (`8mA`) → vervanging voor `X201` (DFO PAL/NTSC) `[BEVESTIGD]` | — | — | I²C pull-ups op DFO-print `[AFGELEID]` | Optioneel / print `plus` | **`initHW()` roept I2C0 aan, zelfs met `GPIO=31` in `picostation_pico2`!** `[BEVESTIGD]` |

---

## 4. Voedingslijnen en zekeringen op `PU-8` en `PU-18` `[BEVESTIGD]`

- **Voedingslijn `+3.5V` (`~3.48 V` op `PU-8`/`PU-9`; `~3.53 V` op `PU-18`/`PU-23`):**
  - Ingang via `CN602.3` (oranje draad) + `CN602.5` (`STAND-BY 3.54V` altijd actief op `PU-8`/`PU-9`).
  - Beveiligd door `PS604` (`CCP2E50`, `2.3 A`) voor hoofdlogica (`IC103`, `IC203`, `IC304`, `IC305`, `IC303`, `IC309.23/73`, `IC701.21/40/41/90`, `IC102`) en `PS605` (`CCP2E15`, `600 mA`) voor controller- en memorycardpoorten `[ONDERBOUWD]`.
- **Voedingslijn `+5.0V`:**
  - **Niet rechtstreeks uit `CN602`** bij de Fat (`PU-8`, `PU-18`). Op het moederbord opgewekt uit `+7.5V` (beveiligd door `PS603 CCP2E20`, `800 mA`). Voedt **Multi-Out pin 3**, `IC405` (via spoel `L401`), `IC501`/`IC502` en **let vooral op `IC309.33` (`CXD2510Q VDD 5V` op `PU-8`)** `[BEVESTIGD]`, evenals `IC308.79` (`CXD2925Q 5V`) `[BEVESTIGD]` en `IC310` (`SPU-RAM`) op `PU-22`/`PM-41`.
- **Voedingslijn `+7.5V..+8.0V` (`~7.69 V` op `PU-8`/`PU-9`; `~7.92 V` op `PU-18`/`PU-23`):**
  - Ingang via `CN602.1` (bruine draad). Beveiliging door `PS601` (`CCP2E20`, `800 mA`, opdruk `"20"`) voor de BTL-driver (`BA6397FP` pinnen `21,22`, `BA5947FP` pinnen `10,19,28`) en **`J2.2` (`FFC-pin 2`) van de xStation/PicoStation-QSB** `[ONDERBOUWD]`, en door `PS602` (`CCP2E20`, `800 mA`) voor DualShock-motoren + PIO `CN103.18/52` `[BEVESTIGD]`.

---

## 5. Aansluitpunten van klassieke modchips (`PSNee v7/v8`, `MM3`, `OneChip`, `Old Crow`) vs. ODE `[BEVESTIGD]`

- **Klassieke modchips** onderscheppen `DA15/DA16/LRCK/C2PO` niet en vereisen geen losgemaakte pinnen. Hun aansluitingen zijn `VCC 3.5V`, `GND`, `DATA` (`SCEx` naar `CEI`/`RF`/spoorfoutversterker), `GATE` (alleen op `PU-7`/`PU-8`, blijft `LOW` om de originele wobble op gelicentieerde discs te onderdrukken. Op `PU-22+`/`PM-41` is dit vervangen door **`WFCK` / `SYNC`** van `7.35/14.7 kHz`), `SQCK` + `SUBQ` (bij `PSNee` / `PicoStation` voor 100% stealth op `PU-7`/`PU-8`. Bij `PSNee v7/v8` blijven alle GPIO’s **Hi-Z/float** in rust om ruis in de leeskop te voorkomen op `PM-41(2)` `[BEVESTIGD]`), en de **`BIOS Ax / Dx` + `RESET`** lijnen op `SCPH-xxx0` (`NTSC-J`) en `SCPH-102` (`PAL PSone`) voor het tijdens gebruik patchen van de regioblokkering in `BIOS ROM` (`40p` of `32p`) `[ONDERBOUWD]`.
- **Bij `PicoStation`** draait er geen fysieke disc. De firmware leest `currentSector`/`GFS`/`SOCT` intern op de RP2040 en heeft alleen **`GPIO 4` (`SCEX_DATA`)** nodig. Er is geen `GATE`, `WFCK` of analoge signaalmeting nodig.

---

## 6. Externe en interne aansluitingen op het moederbord (`[BEVESTIGD]`)

### 6.1 Controllerpoorten (`SIO0`) & Memory Card (9 pinnen, bij de memorycard ontbreken pin `8` en afscherming)
`1: DAT/MISO (CPU.84)`, `2: CMD/MOSI (CPU.83)`, `3: +7.5V (rumble; NC MemCard)`, `4: GND`, `5: +3.5V`, `6: /CS1 (CPU.80) of /CS2 (CPU.77)`, `7: SCK (CPU.81)`, `8: /IRQ10 (CPU.89, alleen Ctrl)`, `9: /ACK (CPU.82)`.
- **`PU-23` dochterbord `CN102` (10p)** — `1:/IRQ10, 2:/ACK(/IRQ7), 3:/JOY2, 4:7.5V(7.92V), 5:/JOY1, 6:DAT, 7:GND, 8:CMD, 9:3.5V, 10:CLK`.

### 6.2 `CN103` parallelle poort / uitbreiding (`PIO`, 68p, `PU-7..PU-22`)
- `1,16,19,34,35,50,53,68: GND` (PSIO: `5` hergebruikt `SBEN`, `39` hergebruikt `/CS2`) | `17,51: +3.5V` | `18,52: +7.5V`
- `2:/RESET (CPU.76)` | `3:DREQ5 (86)` | `4:/CS0 (98)` | `30:/RD (101)` | `31:NC (/IRQ2 PSIO)` | `32:SYSCK (33.868M)` | `33:BCLK` | `36:DACK5 (85)` | `37:/IRQ10 (89)` | `38:/WR1 (99)` | `64:/WR0 (100)` | `65:NC (/CS5 PSIO)` | `66:LRCK` | `67:SDIN (DATO)`
- Even pinnen / onderkant `6..13` = `D0,D2..D14`, `40..47` = `D1,D3..D15` (`CPU.107..124`), `14..15,20..29` = `A0,A2..A22`, `48..49,54..63` = `A1,A3..A23` (`CPU.125..152`).

### 6.3 Seriële poort (`SIO1`, 8p + afscherming, alle Fat-modellen, 6 pads op `PM-41`)
Interface `0V / 3.5V` **geïnverteerd door transistors `Q105`/`Q106` en beveiligd met `FB112..FB116` + `22 Ω` + `1 kΩ`/`470 Ω` pull-ups + diodes** (bijv. `PU-23`): `1: RXD (CPU.75)`, `2: +3.5V (via L102)`, `3: DSR (Q106→CPU.73)`, `4: TXD (CPU.74)`, `5: CTS (Q106→CPU.71)`, `6: DTR (CPU.72→Q105)`, `7: GND (+Shield)`, `8: RTS (CPU.70→Q105)`.

### 6.4 `AV Multi-Out` (12p + afscherming), `CN602` (PSU) en `CN701`/`CN702` (optisch loopwerk)
- **`AV Multi-Out`:** `1:G`, `2:R`, `3:+5.0V (enige externe 5V-uitgang!)`, `4:B`, `5:Supply GND`, `6:S-Video C (220µF+75Ω)`, `7:Composite (220µF+75Ω)`, `8:S-Video Y (cap+75Ω)`, `9:Audio L (100Ω)`, `10:Audio L GND`, `11:Audio R (100Ω)`, `12:Audio R GND`, `Shield:Video GND`.
- **`CN602` (`PU-8`/`PU-9` 7p):** `1:Marrom +7.5V(7.69V), 2:Verm GND, 3:Lar +3.5V(3.48V), 4:Amar GND, 5:Brc STAND-BY(3.54V ON), 6:Azul GND, 7:Mag /RES`.
- **`CN602` (`PU-18`/`PU-23` 5p):** `1:Marrom +7.5V(7.92V), 2:Verm GND, 3:Lar +3.5V(3.53V), 4:Amar GND, 5:Brc /RES`.
- **`CN701` (Motor 4p, `PU-8/18/23/PM-41`):** `1:SL-, 2:SL+, 3:SP+, 4:SP-`.
- **`CN702` (Pick-up 16p, `PU-23`/`PM-41`):** `1:LD(Q701), 2:VCC, 3:VC(CL710), 4:F-(33K), 5:NC(CL776), 6:PD2(33K*), 7:PD1(33K*), 8:E-(33K), 9:M1(PD), 10:VR(91Ω->GND), 11:GND, 12:LS(/POS0), 13..16: Bobinas Focus/Tracking (±)`.
- **`CLnnn` geverifieerd (`PU-23`/`PM-41`):** `CL316 (IC304.21)`, `CL616 (+7.5V vóór schakelaar PM-41)`, `CL617 (GND PM-41)`, `CL704 (IC723.13 RF0)`, `CL706 (GND)`, `CL708 (IC723.15 FE)`, `CL709 (IC723.16 TE)`, `CL710 (IC723.10 VC)`, `CL711 (IC723.15 via 1K)`, `CL776 (CN702.5)`. Nummering `CLnnn` voor `PU-8`/`PU-18` ontbreekt in de bestanden → `[ONBEKEND]` (`DOC_G`).
