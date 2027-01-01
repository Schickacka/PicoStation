[Português (BR)](../../hardware/DOC_C_MAPA_ELETRICO_PONTOS_SOLDA.md) · **English** · [Nederlands](../../nl/hardware/DOC_C_MAPA_ELETRICO_PONTOS_SOLDA.md)

# Document C — Pin-by-pin wiring, traces and solder points (`PU-8`, `PU-18` and comparison)

> This document cross-checks `psx-spx/pinouts`, the official `xStation` guides (`EARLY-PU-8`, `LATE-PU-8`, `PU-18`, `PU-7`), the `paulocode/picostation_pcb.kicad_sch` schematic (checked down to wire coordinates in the S-expressions), `boards/picostation_*.cmake`, `PsNee` (`PU-8`/`PU-18`), `psdevwiki` and `PicoStation-main`.

---

## 1. Physical isolation, lifted pins (`LIFT PIN`) & removed passive components `[CONFIRMED]`

For `PicoStation`/`xStation` to take over the buses without **push-pull contention** (two digital drivers simultaneously forcing `3.3V` against `0V`) and to isolate the clock/QSB, use the following isolation points.

| Revision | Target IC | Lifted pins (`LIFT PIN`) | Passives removed from PCB | Extra wires outside QSB footprint | Electrical reason |
|---|---|---|---|---|---|
| **`PU-7`** (`1-655-322-xx`) | `IC309 CXD2516Q` (100p) | **`11`, `14`, `18`, `72`** `[CONFIRMED]` | Top: **1 small resistor + 1 filter** near `X101 67MHz`. Bottom: **3 resistors** `[CONFIRMED]` | **`APLL`** (violet) + **`LIDSW`** (yellow) `[CONFIRMED]` | Isolate C2PO/SCOR/SQSO/SENS and I2S lines + clock `APLL` from DSP `CXD2516Q` `[CORROBORATED]` |
| **`EARLY-PU-8`** (`1-658-467-11/-12/-13`) | `IC309 CXD2510Q` (80p) | **`44` (`DA06-C2PO`), `63` (`SCOR`), `66` (`SQSO`), `69` (`SENS`)** `[CONFIRMED]` | Top (purple area `X101 67MHz`): **1 small resistor + 1 filter** `[CONFIRMED]`.<br/>Bottom: **3 SMD resistors** before fitting the QSB `[CONFIRMED]` *(references `Rnnn` `[UNKNOWN]`; lines `DA15/DA16/LRCK` `[INFERRED]`)* | **`APLL`** (violet) + **`IO35`** (yellow — `DOOR` / Shell Open `[CORROBORATED]`) `[CONFIRMED]`. Cut off the lower plastic post in the case `[CONFIRMED]` | Isolate the 4 direct pins without series resistors and open the 3 series resistor paths on the I2S bus (`32/34/35 → IC305.84/85/86`) and disconnect the oscillator coupling to `APLL` `[CORROBORATED]` |
| **`LATE-PU-8`** (`1-658-467-21..-42`) *(Primary target)* | `IC309 CXD2510Q` (80p) | **`44` (`DA06-C2PO`), `63` (`SCOR`), `66` (`SQSO`), `69` (`SENS`)** `[CONFIRMED]` | Top (purple area `X101 67MHz`): **1 small resistor + 1 filter** `[CONFIRMED]`.<br/>Bottom: **3 SMD resistors** before fitting the QSB `[CONFIRMED]` (`Rnnn` `[UNKNOWN]`; `DA15/DA16/LRCK` `[INFERRED]`) | **`IO16`** `[CONFIRMED]`. Cut off the lower plastic post in the case `[CONFIRMED]` | Same isolation as `EARLY-PU-8`. On the Late PU-8 QSB footprint, pad `APLL` connects via the PCB while `IO16` runs through a thin wire `[CORROBORATED]` |
| **`PU-18`** (`1-664-537-11..-82`) *(Next target)* | `IC701 CXD2545Q` (100p) | **`45` (`LRCK`), `46` (`DA16`), `47` (`DA15`), `56` (`C2PO`), `74` (`SCOR`), `77` (`SQSO`), `78` (`SQCK`), `80` (`SENS`)** `[CONFIRMED]` | Bottom (near **`OSC V67.737 KDS813`**): **1 small SMD resistor** (purple area) `[CONFIRMED]` (`Rnnn` `[UNKNOWN]`) | **`APLL`** connected to the pad **just above the removed resistor** `[CONFIRMED]`. Cut off the lower plastic post and scrape the solder mask from the vias on either side of the QSB `[CONFIRMED]` | `IC701.68` generates **`FSOF = 4.2336 MHz`** which feeds `IC304.14` (`OSC1`) — `IC701` must NOT be switched off! This is why all 8 pins are lifted (including `I2S` and input `78 SQCK`) `[CONFIRMED]` |

> **Critical bench note for `PU-8` overclocking (`oscillator removed` in `HANDOFF.md`)**
> Official step 5 for `xStation` on `EARLY/LATE-PU-8` already requires removing the resistor and filter next to `X101`. On overclocked consoles `X101` was removed and the CPU received its own oscillator, e.g. `80 MHz` on lifted pin `IC103.4`, or `PicoStation GPIO 21` injects `67.800 MHz` into `APLL`. **The target console already has a directly modified clock circuit.** For the effect on `PU8_OC` vs. `PU18_OC` and the 2 calibration bytes, see `DOC_F`. For the board test procedure see `DOC_G`.

---

## 2. Interface board schematic `picostation_pcb` & 20-pin FFC connector `[CONFIRMED]`

Derived directly from the wire geometry and labels in [`picostation_pcb.kicad_sch`](https://github.com/paulocode/picostation_pcb/blob/main/picostation_pcb.kicad_sch) combined with `boards/picostation_pico1.cmake`.

- **Regulation and protection (`U1`, `D1`, `C1`, `C2`, `R1`, `D2`)**
  - Input `J2.2` (`+7.5V..+7.92V` protected by PS1 board fuse `CCP2E20` = `800 mA`) → capacitor `C1 (10 µF)` → `U1 (LM78M05 TO-252)` → `+5.0V` → capacitor `C2 (10 µF)` + indicator LED (`R1 2.2 kΩ` in `.kicad_sch` / BOM lists `R2 4.7 kΩ` → `D2 LED` → `GND`) + **Schottky diode `D1 (1N5819)`** (anode at `U1.VO`, cathode at `J3.39 VSYS`) `[CONFIRMED]`.
  - **Purpose of `1N5819`** — The forward drop of `~0.35–0.45 V` brings `VSYS` to `~4.55–4.65 V` (within the `1.8V–5.5V` range of the Pico’s buck-boost regulator `RT6150`) and **prevents current flowing back (`backfeed`) from the PC’s USB `VBUS +5V` to the PlayStation’s +7.5V supply rail** during USB programming/debugging with the FFC connected `[CORROBORATED]`.
- **SD connector (`J1`)** — `1:+3V3 (J3.36)`, `2:GP9 (SD_CS)`, `3:GP11 (SD_MOSI)`, `4:GP10 (SD_SCK)`, `5:GP8 (SD_MISO)`, `6:GND` `[CONFIRMED]`.
- **20-pin FFC connector (`J2`: `TE_2-84952-0`, pitch `1.0 mm`, bottom contact, reversed 20p 200mm FFC with blue side up on QSB, compatible with xStation QSB) `[CONFIRMED]`**

| Pin `J2` (`FFC`) | KiCad-net (`picostation_pcb`) | GPIO `pico1` | PS1 / PicoStation signal | Equivalent `xStation` (ESP32 / 20p cable) | Direction (ODE) | Level |
|---|---|---|---|---|---|---|
| **`1`** | `GND` | `GND` | Reference ground | `GND` | Power/Ref | `0 V` |
| **`2`** | `J2_Pin2` → `U1.VI` (`78M05`) | `VSYS` (via `78M05`+`1N5819`) | `+7.5V / ~7.9V` (via `PS601`/`PSxxx`) | `8V / LDO IN` | Power IN | `+7.69–7.92 V` |
| **`3`** | `pico_GP4` | `GPIO 4` | **`SCEX_DATA`** (`SCEA`/`SCEE`/`SCEI` 250 bps) | `PSNee / GP27` | OUT | `3.3V / Hi-Z` |
| **`4`** | `pico_GP16` | `GPIO 16` | **`DA16`** (`SDTA48` → `IC305.85`) | `DATA_OUT / GP26` | OUT (PIO0 SM0) | `3.3V CMOS` |
| **`5`** | `pico_GP19` | `GPIO 19` | **`SQSO`** (`SUBQ` → `IC304.24`) | `Subq / GP25` | OUT (PIO0 SM2/3) | `3.3V CMOS` |
| **`6`** | `pico_GP27A1` | `GPIO 27` | **`CMD_CK`** (`CLOK` from `IC304.45`) | `CLOK / GP33` | IN (PIO0 SM1 `jmp_pin`) | `3.5V CMOS` |
| **`7`** | `pico_GP26A0` | `GPIO 26` | **`CMD_DATA`** (`DATA` from `IC304.43`) | `Data / GP32` | IN (PIO0 SM1 `in_pins`) | `3.5V CMOS` |
| **`8`** | `pico_GP6` | `GPIO 6` (`plus: 20`) | **`DOOR`** (`SHELL_OPEN` → `IC304.19`) | `LID Switch / GP35` | IN (IRQ 50ms deb.) | `3.5V CMOS` |
| **`9`** | `pico_GP0` | `GPIO 0` | **`XLAT`** (from `IC304.44`) | `XLAT / GP34` | IN (IRQ fall) | `3.5V CMOS` |
| **`10`** | *(Not connected on `J2/J4`)* | — | Unused (`NC`) | `N/C / GP39` | — | — |
| **`11`** | `GND` | `GND` | Reference ground | `GND` | Power/Ref | `0 V` |
| **`12`** | `pico_GP21` | `GPIO 21` | **`CLK`** (`67.800 MHz` PWM) | `APLL_CLK_OUT / GP16` | OUT (PWM) | `3.3V` |
| **`13`** | `pico_GP1` | `GPIO 1` | **`SQCK`** (from `IC304.26`) | `SQCK / GP36` | IN (PIO0 SM2/3) | `3.5V CMOS` |
| **`14`** | `pico_GP15` | `GPIO 15` | **`DA15`** (`SCLK48` → `IC305.86`) | `BCK_OUT / GP4` | OUT (PWM) + IN PIO | `3.3V CMOS` |
| **`15`** | `pico_GP17` | `GPIO 17` | **`LRCK`** (→ `IC305.84`) | `WS_OUT / GP5` | OUT (PWM) + IN Poll | `3.3V CMOS` |
| **`16`** | `pico_GP14` | `GPIO 14` | **`SENS`** (→ `IC304.23`) | `SENS / GP19` | OUT | `3.3V CMOS` |
| **`17`** | `pico_GP7` | `GPIO 7` (`plus: 22`) | **`RESET`** (`/RES`) | `RST / GP21` | BIDIR (Open-Drain) | `3.5V CMOS` |
| **`18`** | `GND` | `GND` | Reference ground | `GND` | Power/Ref | `0 V` |
| **`19`** | `pico_GP18` | `GPIO 18` | **`SCOR`** (→ `IC304.31`) | `SC* / GP22` | OUT | `3.3V CMOS` |
| **`20`** | `pico_GP2` | `GPIO 2` | **`LMTSW`** (`/POS0` → `IC304.18`) | `Limit Switch / GP23` | OUT | `3.3V CMOS` |

*On `picostation_pcb.kicad_sch`, pins `DA06-C2PO` and `WFCK` **do not run through the FFC to the Pico**. They connect to `GND` on the QSB/motherboard side. `J2` and `J4` are wired 1:1 in parallel for a 20-pin debug breakout `[CONFIRMED]`.*

---

## 3. Wiring by net, source pin, destination, passives, grounding and contention

> **Convention for `IC304` 80p (`EARLY-PU-8` / `PU-7`)** — Pin matching by port (`PA0..7`, `PB0..7`, `PC0..7`, `PD1..7`) between `MC68HC05L16` (80p) and `MC68HC05G6` (52p) is marked `[INFERRED]` based on direct Motorola port equivalence `[CONFIRMED]` in `steps/216`.

| Net | `GPIO pico1` / `plus` | `FFC J2` | Stock source (`PU-8` / `PU-18` / `PM-41`) | Stock / ODE destination | `IC304` `80p` (`EARLY-PU-8`) `[INF]` | `IC304` `52p` (`LATE-PU-8`/`PU-18`) `[CONF]` | Documented passives in path | Lift / Isolation (`PU-8` vs `PU-18`) | Behavior / Contention risk |
|---|---|---|---|---|---|---|---|---|---|
| **`XLAT`** | `0` / `0` | `J2.9` | `IC304` (`PortD.2`) | `PU-8`: `IC309.72` + `IC702.20` (`XLT`)<br/>`PU-18`: `IC701.87`<br/>`PM-41`: `732.75` / `.94` | `49` (`BP2/PD2`) | `44` (`XLAT`) | **`22 Ω`** in series (`216:836,1422`) `[CORROBORATED]` | No lift `[CONFIRMED]` | IN (falling edge triggers `MechCommand::processLatchedCommand()`). **Conflicts with `PICO_DEFAULT_UART_TX_PIN=0` when UART debugging is active.** `[CONFIRMED]` |
| **`CMD_DATA`** | `26` / `26` | `J2.7` | `IC304` (`PortD.1`) | `PU-8`: `IC309.71` + `IC702.21`<br/>`PU-18`: `IC701.86`<br/>`PM-41`: `732.74` / `.93` | `50` (`BP1/PD1`) | `43` (`DATA`) | **`22 Ω`** in series (`216:836,1421`) `[CORROBORATED]` | No lift `[CONFIRMED]` | IN (PIO0 SM1 `in_pins` base, requires `GPIO_CMD_CK == GPIO_CMD_DATA + 1`). `[CONFIRMED]` |
| **`CMD_CK`** | `27` / `27` | `J2.6` | `IC304` (`PortD.3`) | `PU-8`: `IC309.74` + `IC702.19`<br/>`PU-18`: `IC701.88`<br/>`PM-41`: `732.76` / `.95` | `48` (`BP3/PD3`) | `45` (`CLOK`) | **`22 Ω`** in series (`216:836,1423`) `[CORROBORATED]` | No lift `[CONFIRMED]` | IN (PIO0 SM1 `jmp_pin`, checked for idle HIGH `30ms` at boot). `[CONFIRMED]` |
| **`SENS`** | `14` / `14` | `J2.16` | `PU-8`: `IC309.69`<br/>`PU-18`: `IC701.80`<br/>`PM-41`: `732.82` / `.92` | `IC304` (`PortB.7`) | `38` (`PB7/KWI7`) | `23` (`SENSE`) | None documented `[UNKNOWN]` | **`PU-8`: LIFT `IC309.69`**<br/>**`PU-18`: LIFT `IC701.80`** `[CONFIRMED]` | OUT (mux 1-bit `m_sensData[]`). **CRITICAL contention unless lifted.** `[CONFIRMED]` |
| **`SCOR`** | `18` / `18` | `J2.19` | `PU-8`: `IC309.63`<br/>`PU-18`: `IC701.74`<br/>`PU-20`: `IC720.49` | `IC304` (`PortC.7` IRQ1) | `46` (`PC7/IRQ1`) | `31` (`SCOR`) | None documented `[UNKNOWN]` | **`PU-8`: LIFT `IC309.63`**<br/>**`PU-18`: LIFT `IC701.74`** `[CONFIRMED]` | OUT (active-HIGH pulse `75/150 Hz` when `GFS=1`). **CRITICAL contention unless lifted.** `[CONFIRMED]` |
| **`SQSO`** | `19` / `19` | `J2.5` | `PU-8`: `IC309.66`<br/>`PU-18`: `IC701.77`<br/>`PM-41`: `732.81` / `.91` | `IC304` (`PortC.0` SDI) | `39` (`PC0/SDI`) | `24` (`SUBQ`) | None documented `[UNKNOWN]` | **`PU-8`: LIFT `IC309.66`**<br/>**`PU-18`: LIFT `IC701.77`** `[CONFIRMED]` | OUT (PIO0 SM3 `subq` 96b / SM2 `soct` 17b). **CRITICAL contention unless lifted.** `[CONFIRMED]` |
| **`SQCK`** | `1` / `1` | `J2.13` | `IC304` (`PortC.2` SCK) | `PU-8`: `IC309.67`<br/>`PU-18`: `IC701.78` | `41` (`PC2/SCK`) | `26` (`SQCK`) | None documented `[UNKNOWN]` | **`PU-8`: No lift**<br/>**`PU-18`: LIFT `IC701.78`** `[CONFIRMED]` | IN (synchronous clock from HC05). **Conflicts with `PICO_DEFAULT_UART_RX_PIN=1` when UART debugging is active.** `[CONFIRMED]` |
| **`DA15`** (`BCLK`) | `15` / `15` | `J2.14` | `PU-8`: `IC309.35`<br/>`PU-18`: `IC701.47` | `IC305.86` (`BCLK`) | — | — | `LATE/EARLY PU-8`: series resistor removed underneath (`[INFERRED]` 1 of 3R) | **`PU-8`: Remove series resistor (`3R` underneath)**<br/>**`PU-18`: LIFT `IC701.47`** `[CONFIRMED]` | OUT PWM (`2.11875/4.2375 MHz`) + IN PIO0 SM0 sync (`DA16`). **CRITICAL contention without isolation.** `[CONFIRMED]` |
| **`DA16`** (`DATA`) | `16` / `16` | `J2.4` | `PU-8`: `IC309.34`<br/>`PU-18`: `IC701.46` | `IC305.85` (`DATA`) | — | — | `EARLY/LATE PU-8`: 1 of 3R removed underneath `[INFERRED]` | **`PU-8`: Remove series resistor (`3R` underneath)**<br/>**`PU-18`: LIFT `IC701.46`** `[CONFIRMED]` | OUT PIO0 SM0 (DMA 1176 dwords = 2352 B/sector). **CRITICAL contention without isolation.** `[CONFIRMED]` |
| **`LRCK`** | `17` / `17` | `J2.15` | `PU-8`: `IC309.32`<br/>`PU-18`: `IC701.45` | `IC305.84` (`LRCK`) | — | — | `EARLY/LATE PU-8`: 1 of 3R removed underneath `[INFERRED]` | **`PU-8`: Remove series resistor (`3R` underneath)**<br/>**`PU-18`: LIFT `IC701.45`** `[CONFIRMED]` | OUT PWM (`44.14/88.28 kHz`) + polling to arm DMA. **CRITICAL contention without isolation.** `[CONFIRMED]` |
| **`DA06-C2PO`** | `GND` | QSB→GND | `PU-8`: `IC309.44`<br/>`PU-18`: `IC701.56` | `IC305.87` (`C2PO`) | — | — | Grounded on QSB (`values.h` L45) `[CONFIRMED]` | **`PU-8`: LIFT `IC309.44`**<br/>**`PU-18`: LIFT `IC701.56`** `[CONFIRMED]` | Held at `0V` (no C2 errors). **Direct short to GND unless lifted.** `[CONFIRMED]` |
| **`WFCK`** | `GND` | QSB→GND | `PU-8`: `IC309.62`<br/>`PU-18`: `IC701.73` | — | — | — | `values.h` (`always GND`); `PM-41`: `SPU.5` sync modchip `[CONFIRMED]` | No lift (`xStation`) `[CONFIRMED]` | Passive network for `WFCK` on `PU-8`/`PU-18` without schematic: `[UNKNOWN]` (`DOC_G`). |
| **`LMTSW`** | `2` / `2` | `J2.20` | Sled switch (`CN702.12`) | `IC304` (`PortB.2`) | `33` (`PB2/KWI2`) | `18` (`LMTSW`) | Board pull-up `[INFERRED]` (`[UNKNOWN]` value) | Physical drive **disconnected** | OUT (`0` if `sector <= 3000`, `1` if `> 3000`). Short if the optical drive remains connected with the switch closed to GND! `[CONFIRMED]` |
| **`DOOR`** | `6` / `20` | `J2.8` | Lid switch (`SHELL_OPEN`) | `IC304` (`PortB.3`) | `34` (`PB3/KWI3`) | `19` (`DOOR`) | Pull-up/RC `[UNKNOWN]` | No lift; **disconnect/solder in parallel** (`IO35`/`IO16`) | IN (`HIGH = open`, `LOW = closed`). **Caution** `tzmwx` advises testing with the lid closed to prevent a boot hang. `[CONFIRMED]` |
| **`/RES`** | `7` / `22` | `J2.17` | `CN602.7` (`PU-8`), `CN602.5` (`PU-18`), `IC002/003` (`PM-41`) | `IC103.76` & `IC203` (`330 Ω`); `IC304`, `IC308.38`, `IC722.20` (`5.6 kΩ`); `IC305.89`, `IC309.70`, `IC701.81`, `IC702.22`, `CN103.2` `[CONFIRMED]` | `20` (`/RESET`) | `13` (`/RES`) | **`330 Ω`** (CPU/GPU) and **`5.6 kΩ`** (HC05/SPU/Driver) `[CONFIRMED]` | No lift `[CONFIRMED]` | BIDIR **Emulated open drain**: holds `LOW 300ms` at boot, then switches to `GPIO_IN` (IRQ `50-999ms` / `>=1000ms`). **NEVER driven HIGH.** `[CONFIRMED]` |
| **`SCEX_DATA`** | `4` / `4` | `J2.3` | Wobble RF / Modchip | `PM-41`: `IC732.42 CEI` (via cap←`41 CEO` and R/D↔`IC723.10 VC`).<br/>`PU-8`/`PU-18`: exact injection pin (`DATA`/`GATE`/`SCIN`) `[UNKNOWN]` in text (only PNGs in `PsNee`) | `[UNKNOWN]` | `17` (`PB1`: `CG` on 5500 `[CORROBORATED]`? N/C on PM-41) | On `PM-41`: cap + resistor/diode `[CONFIRMED]` | No lift `[CONFIRMED]` | OUT 250 bps 8N2 inverted (`"SCEA"/"SCEE"/"SCEI"`). **Check continuity at the QSB point against the diagram in `PsNee` (`DOC_G`).** `[CORROBORATED]` |
| **`CLK` (`APLL`)** | `21` / `21` | `J2.12` | `X101 67.737MHz` (`IC103.4 CRYSTALP`, `IC309.51 APTL`, `IC305.80..83` `[CORROBORATED]`) | Exact destination of net `APLL` on PCB `PU-8` (`EARLY`/`LATE`) vs `PU-18` (above the resistor removed next to `X101`) `[UNKNOWN]` in text without schematic | — | — | **`PU-8`**: 1 R + 1 filter removed on top. **`PU-18`**: 1 small R removed underneath `[CONFIRMED]` | Remove passives near `X101` `[CONFIRMED]` | OUT PWM `67.800 MHz` (`271.2/4`). **On PU-8 OC (oscillator removed), bench-check where the CPU and CD clocks enter (`DOC_G`).** |
| **`Si5351 I2C0`** | `SDA:12`/`8`, `SCL:13`/`9` *(pico2: `31`!)* | — | Board expansion `PicoStation` | `Si5351A` addr `0x60` → `CLK1=53.203425M`, `CLK2=53.693175M` (`8mA`) → replacement for `X201` (DFO PAL/NTSC) `[CONFIRMED]` | — | — | I²C pull-ups on DFO board `[INFERRED]` | Optional / board `plus` | **`initHW()` calls I2C0 even with `GPIO=31` in `picostation_pico2`!** `[CONFIRMED]` |

---

## 4. Supply rails and fuses on `PU-8` and `PU-18` `[CONFIRMED]`

- **Supply rail `+3.5V` (`~3.48 V` on `PU-8`/`PU-9`; `~3.53 V` on `PU-18`/`PU-23`):**
  - Input via `CN602.3` (orange wire) + `CN602.5` (`STAND-BY 3.54V` always active on `PU-8`/`PU-9`).
  - Protected by `PS604` (`CCP2E50`, `2.3 A`) for main logic (`IC103`, `IC203`, `IC304`, `IC305`, `IC303`, `IC309.23/73`, `IC701.21/40/41/90`, `IC102`) and `PS605` (`CCP2E15`, `600 mA`) for controller/memory card ports `[CORROBORATED]`.
- **Supply rail `+5.0V`:**
  - **Not supplied directly by `CN602`** on Fat models (`PU-8`, `PU-18`). Generated on the motherboard from `+7.5V` (protected by `PS603 CCP2E20`, `800 mA`). Feeds **Multi-Out pin 3**, `IC405` (via coil `L401`), `IC501`/`IC502` and **critically `IC309.33` (`CXD2510Q VDD 5V` on `PU-8`)** `[CONFIRMED]`, as well as `IC308.79` (`CXD2925Q 5V`) `[CONFIRMED]` and `IC310` (`SPU-RAM`) on `PU-22`/`PM-41`.
- **Supply rail `+7.5V..+8.0V` (`~7.69 V` on `PU-8`/`PU-9`; `~7.92 V` on `PU-18`/`PU-23`):**
  - Input via `CN602.1` (brown wire). Protection by `PS601` (`CCP2E20`, `800 mA`, marked `"20"`) for the BTL driver (`BA6397FP` pins `21,22`, `BA5947FP` pins `10,19,28`) and **`J2.2` (`FFC pin 2`) on the xStation/PicoStation QSB** `[CORROBORATED]`, and by `PS602` (`CCP2E20`, `800 mA`) for DualShock motors + PIO `CN103.18/52` `[CONFIRMED]`.

---

## 5. Classic modchip connections (`PSNee v7/v8`, `MM3`, `OneChip`, `Old Crow`) vs. ODE `[CONFIRMED]`

- **Classic modchips** do not intercept `DA15/DA16/LRCK/C2PO` or require lifted pins. They connect only to `VCC 3.5V`, `GND`, `DATA` (`SCEx` to `CEI`/`RF`/tracking error amplifier), `GATE` (only on `PU-7`/`PU-8`, held `LOW` to mute the original wobble on licensed discs. On `PU-22+`/`PM-41` this is replaced by **`WFCK` / `SYNC`** at `7.35/14.7 kHz`), `SQCK` + `SUBQ` (on `PSNee` / `PicoStation` for 100% stealth on `PU-7`/`PU-8`. On `PSNee v7/v8` all GPIOs remain **Hi-Z/float** when idle to prevent pickup noise on `PM-41(2)` `[CONFIRMED]`), and the **`BIOS Ax / Dx` + `RESET`** lines on `SCPH-xxx0` (`NTSC-J`) and `SCPH-102` (`PAL PSone`) for live patching of the region lock in `BIOS ROM` (`40p` or `32p`) `[CORROBORATED]`.
- **With `PicoStation`** no physical disc spins. The firmware reads `currentSector`/`GFS`/`SOCT` internally on the RP2040 and only needs **`GPIO 4` (`SCEX_DATA`)**. No `GATE`, `WFCK` or analog capture is needed.

---

## 6. External and internal motherboard connectors (`[CONFIRMED]`)

### 6.1 Controller ports (`SIO0`) & Memory Card (9 pins, MemCard omits pin `8` and shield)
`1: DAT/MISO (CPU.84)`, `2: CMD/MOSI (CPU.83)`, `3: +7.5V (rumble; NC MemCard)`, `4: GND`, `5: +3.5V`, `6: /CS1 (CPU.80) or /CS2 (CPU.77)`, `7: SCK (CPU.81)`, `8: /IRQ10 (CPU.89, Ctrl only)`, `9: /ACK (CPU.82)`.
- **`PU-23` daughterboard `CN102` (10p)** — `1:/IRQ10, 2:/ACK(/IRQ7), 3:/JOY2, 4:7.5V(7.92V), 5:/JOY1, 6:DAT, 7:GND, 8:CMD, 9:3.5V, 10:CLK`.

### 6.2 `CN103` parallel port / expansion (`PIO`, 68p, `PU-7..PU-22`)
- `1,16,19,34,35,50,53,68: GND` (PSIO: `5` repurposed `SBEN`, `39` repurposed `/CS2`) | `17,51: +3.5V` | `18,52: +7.5V`
- `2:/RESET (CPU.76)` | `3:DREQ5 (86)` | `4:/CS0 (98)` | `30:/RD (101)` | `31:NC (/IRQ2 PSIO)` | `32:SYSCK (33.868M)` | `33:BCLK` | `36:DACK5 (85)` | `37:/IRQ10 (89)` | `38:/WR1 (99)` | `64:/WR0 (100)` | `65:NC (/CS5 PSIO)` | `66:LRCK` | `67:SDIN (DATO)`
- Even pins / underside `6..13` = `D0,D2..D14`, `40..47` = `D1,D3..D15` (`CPU.107..124`), `14..15,20..29` = `A0,A2..A22`, `48..49,54..63` = `A1,A3..A23` (`CPU.125..152`).

### 6.3 Serial port (`SIO1`, 8p + shield, all Fat models, 6 pads on `PM-41`)
Interface `0V / 3.5V` **inverted by transistors `Q105`/`Q106` and protected by `FB112..FB116` + `22 Ω` + `1 kΩ`/`470 Ω` pull-ups + diodes** (e.g. `PU-23`): `1: RXD (CPU.75)`, `2: +3.5V (via L102)`, `3: DSR (Q106→CPU.73)`, `4: TXD (CPU.74)`, `5: CTS (Q106→CPU.71)`, `6: DTR (CPU.72→Q105)`, `7: GND (+Shield)`, `8: RTS (CPU.70→Q105)`.

### 6.4 `AV Multi-Out` (12p + shield), `CN602` (PSU) and `CN701`/`CN702` (optical drive)
- **`AV Multi-Out`:** `1:G`, `2:R`, `3:+5.0V (only external 5V output!)`, `4:B`, `5:Supply GND`, `6:S-Video C (220µF+75Ω)`, `7:Composite (220µF+75Ω)`, `8:S-Video Y (cap+75Ω)`, `9:Audio L (100Ω)`, `10:Audio L GND`, `11:Audio R (100Ω)`, `12:Audio R GND`, `Shield:Video GND`.
- **`CN602` (`PU-8`/`PU-9` 7p):** `1:Marrom +7.5V(7.69V), 2:Verm GND, 3:Lar +3.5V(3.48V), 4:Amar GND, 5:Brc STAND-BY(3.54V ON), 6:Azul GND, 7:Mag /RES`.
- **`CN602` (`PU-18`/`PU-23` 5p):** `1:Marrom +7.5V(7.92V), 2:Verm GND, 3:Lar +3.5V(3.53V), 4:Amar GND, 5:Brc /RES`.
- **`CN701` (Motor 4p, `PU-8/18/23/PM-41`):** `1:SL-, 2:SL+, 3:SP+, 4:SP-`.
- **`CN702` (Pick-up 16p, `PU-23`/`PM-41`):** `1:LD(Q701), 2:VCC, 3:VC(CL710), 4:F-(33K), 5:NC(CL776), 6:PD2(33K*), 7:PD1(33K*), 8:E-(33K), 9:M1(PD), 10:VR(91Ω->GND), 11:GND, 12:LS(/POS0), 13..16: Bobinas Focus/Tracking (±)`.
- **`CLnnn` verified (`PU-23`/`PM-41`):** `CL316 (IC304.21)`, `CL616 (+7.5V before switch PM-41)`, `CL617 (GND PM-41)`, `CL704 (IC723.13 RF0)`, `CL706 (GND)`, `CL708 (IC723.15 FE)`, `CL709 (IC723.16 TE)`, `CL710 (IC723.10 VC)`, `CL711 (IC723.15 via 1K)`, `CL776 (CN702.5)`. Numbering `CLnnn` for `PU-8`/`PU-18` not documented in the files → `[UNKNOWN]` (`DOC_G`).
