[Português (BR)](../../hardware/DOC_G_LACUNAS_TECNICAS_BANCADA.md) · **English** · [Nederlands](../../nl/hardware/DOC_G_LACUNAS_TECNICAS_BANCADA.md)

# Document G — Open technical questions (`[UNKNOWN]` / `[INFERRED]`) & bench inspection guide (`PU-8 OC/SCEI` & `PU-18`)

> This document lists **all** points unconfirmed by primary documentation and outlines **multimeter measurements, oscilloscope/logic analyzer captures and macro photography** for checking the PS1 + PicoStation before powering the combination.

---

## 1. Overview of items marked `[UNKNOWN]` and `[INFERRED]`

| ID | Area / Revision | Unverified or conflicting information | Classification | Impact on PicoStation |
|---|---|---|---|---|
| **G-01** | `PU-8` (`IC309 CXD2510Q`) | `psx-spx` lists `IC309.33 = VDD 5V` and `23/73 = VDDa/VDD`. The data sheet specifies `VDD - AVDD` max `±0.3V`. Board measurements have yet to show whether `IC309.73` and I/O (`XLAT, CMD, SQCK, SENS, SCOR, SQSO`) run at `3.5V` (like `IC304 HC05`) or whether `5.0V` is coupled near `IC309`. | `[UNKNOWN]` / `[CORROBORATED]` | **Critical for RP2040 safety**. RP2040 limits are `3.80V` powered (`IOVDD+0.5V`) and `0.5V` unpowered. Measure DC voltage before connecting GPIO! |
| **G-02** | `PU-8 OC` (bench console) vs. `PU-18` | Check which oscillators were removed from `PU-8 OC` (`X101 67.737MHz`, `X302 4.000MHz`, or both) and where `GPIO 21` (`APLL`) enters. `src/` **does not generate** PWM on `GPIO 3` (`3.988/4.238 MHz`) as in `RC5`! | `[UNKNOWN]` on physical board | **Critical for boot**. If `X302` (`PU-8`) or `IC701.68` (`PU-18`) is disconnected/removed and the compiled firmware lacks `GPIO 3`, the `HC05` has no clock and cannot start. |
| **G-03** | `EARLY-PU-8`, `LATE-PU-8`, `PU-18` | References `Rnnn` and exact values of removed resistors. (a) top `1 resistor + 1 filter` near `X101` on `PU-7`/`PU-8`, (b) bottom `3 resistors` on `PU-7`/`PU-8`, (c) bottom `1 resistor` near `V67.737 KDS813` on `PU-18`, plus the passive network on `WFCK`/`APTL`. | `[UNKNOWN]` (values/PCB references), `[INFERRED]` that the 3 bottom resistors serve `DA15/DA16/LRCK` | Map with macro photos and a multimeter for 100% reproducible instructions, especially for direct wiring. |
| **G-04** | `PU-8` & `PU-18` | Test point numbering `CLnnn` on `PU-8` and `PU-18` (`psx-spx` only details `CLnnn` for `PU-23`/`PM-41`, plus `CL316 = IC304.21 TEST1`). Exact wire endpoints for `APLL`, `IO35` (`EARLY-PU-8`), `IO16` (`LATE-PU-8`) and `LIDSW` (`PU-7`). | `[UNKNOWN]` | High-resolution photos can match each QSB pad to the exact IC pin on `PU-8` and `PU-18`. |
| **G-05** | `PU-8` (`EARLY`/`LATE`) & `PU-18` | Exact injection point for `SCEX_DATA` (`GPIO 4`). `PU-18` lists `IC706 uPC5023GR-118` (`pin 1 DATA`, `pins 7/10 GATE`), but on `PU-8` (`IC702 CXA1782BR` / op-amp `082B`/`2903` vs `IC304`) only the PNGs from `PsNee` show the pads, without text labels for PCB references. | `[UNKNOWN]` (PU-8 PCB), `[CORROBORATED]` (`IC706` PU-18) | Check continuity from FFC pin `3` (`J2.3 = GPIO 4`) to the QSB and assess push-pull contention risk with `IC706.1`. |
| **G-06** | `EARLY-PU-8` vs `LATE-PU-8` | PCB side (top/bottom) carrying `IC702 CXA1782BR` and detailed pinout of `IC304 80p MC68HC05L16` (inferred from `PortX.BitY` without a Sony schematic for `PU-7`/`EARLY-PU-8`). | `[INFERRED]` (`IC304` 80p), `[UNKNOWN]` side of `IC702` | Only affects `EARLY-PU-8 (-11..-13)`. |
| **G-07** | Partial component data in `psx-spx` | Missing complete pinouts for `CXD2922Q/BQ` (100p), `CXD2516Q` (100p), `CXD1817R` (144p, only pin `49 SCOR`), `BA6398FP`/`BA6397FP`/`BA6392FP`/`BA5977FP`, `CXA2550N`, `NEC 424805AL-A60`, `CXA2075M`. Also missing are coefficients `K00..K4F` of `CXD2545Q` and video DAC subrevision on `PU-18` (`216:613` vs `216:2922`). | `[UNKNOWN]` | Recorded to avoid false claims. Does not block `PicoStation` on `PU-8`/`PU-18`. |
| **G-08** | `PU-20` (`1-668-413-xx`) | Internal conflict in `psx-spx` about clocks on `PU-20` (`X101+X201` vs one crystal + `IC204 CY2081 SL-500`). | `[UNKNOWN]` | `PU-20` is already incompatible with PicoStation (`CXD1817R`), but belongs in the matrix. |
| **G-09** | `PicoStation-main` (`docs/TEST-LOG.md`) | Physical console tests after phase 1 patches (`PU-8 OC/SCEI` with Japanese BIOS and `PU-18`) are pending. | Awaiting bench test | Check boot `NORMAL BOOT`, seeking near disc end (*Resident Evil*), multi-track games, `GetSCExInfo` modchip detection and disc changes (`DOOR`). |

---

## 2. Bench procedure before connecting and powering the system

> **GOLDEN RULE FOR `PU-8`** — The 7-pin supply keeps **`+3.5V EVER` (`3.54 V`) on `CN602.5` live as long as the power cord is plugged in** `[CONFIRMED]`. **Unplug the power cord** before soldering, checking continuity or connecting USB to the Pico!

### Phase A — Unpowered inspection (multimeter continuity `Beep` and resistance `Ω`, power cord unplugged)
1. **Identify the exact revision.** Read `1-658-467-XX` (`PU-8`: `-11..-13` = Early 80p HC05 + 2×VRAM, `-21..-42` = Late 52p HC05 + SGRAM) or `1-664-537-XX` (`PU-18`: `-11,-21,-52,-62` 4×RAM vs `-31,-41,-72,-82` 1×RAM). Check whether `X101` and `X302` (`4.000 MHz` on `PU-8`) are present or removed.
2. **Check lifted pin isolation (`OL` / open circuit to pad and neighbors).**
   - `PU-8` (`IC309 CXD2510Q`): pins **`44, 63, 66, 69`** — resistance `> MΩ` between each lifted pin and its pad, no shorts between neighboring pins. Also confirm open circuits where the **3 bottom resistors** (`DA15, DA16, LRCK`) and the **top resistor + filter** (`X101/APLL`) were removed.
   - `PU-18` (`IC701 CXD2545Q`): pins **`45, 46, 47, 56, 74, 77, 78, 80`** isolated from pads. Verify whether pin **`68 (FSOF)`** is soldered (native clock with `src/`/`xStation`) or lifted (only for `RC5 GPIO 3`!).
3. **End-to-end continuity (`< 2 Ω` to 20-pin FFC connector `J2` / Pico).**
   - Check all 20 FFC pins (`DOC_C` section 2). In particular, verify `J2.1/11/18 = GND`. Check that `J2.2` is not shorted to `GND` and `J2.17 = RESET` is not shorted to `3.5V`. Trace `J2.3 = SCEX` to the destination IC (op-amp/HC05 on `PU-8`, `IC706.1` on `PU-18`), and trace `J2.12 = APLL` to `IC103.4` / `IC305.80` / pad `X101`.
4. **Test diode `D1 (1N5819)` on `picostation_pcb`.** In diode mode measure from output `U1 (7805 pin 3)` to `J3.39 (VSYS)`. It should conduct (~`0.2–0.35 V`) only from `7805 -> VSYS` and block (`OL`) from `VSYS -> 7805`. **Never connect USB with the console powered before checking `D1`.**

### Phase B — DC voltage checks (Pico DISCONNECTED from board, FFC removed)
1. Power only the PS1 board (Pico disconnected) and measure to the nearest 0.01 V relative to `GND`.
   - `CN602`: Pin 1 (`+7.69V` PU-8 / `+7.92V` PU-18), Pin 3 (`+3.48V` PU-8 / `+3.53V` PU-18), `AV Multi-Out Pin 3` (`+5.00V`).
   - **Critical (`G-01`)** — At idle, measure DC voltage **on the pads** of `XLAT`, `CMD_DATA`, `CMD_CK`, `SQCK`, `DOOR`, `RESET`, `SCEX` (QSB-pad connected to `J2.3`) and **`IC309.73` (`PU-8`)**. If any line exceeds **`3.60 V`** (e.g. pull-up to `5.0 V`), **do NOT connect directly to RP2040**. Add a resistive divider or level shifter `74LVC`!
   - Measure the drop at regulator output `U1 (7805)` and `VSYS` on `picostation_pcb` without load (`~4.6 V` at `VSYS`, `3.30 V` at `3V3`).

### Phase C — Oscilloscope / logic analyzer captures (`Saleae` / `sigrok`)
1. **Clocks (`X101`/`APLL`/`OSC1 HC05`)**
   - Measure exact frequency and Vpp at pin `14` (`OSC1`, 52p) / pin `21` (80p) of **`IC304 MC68HC05`** (`4.000 MHz` on stock PU-8 vs `4.2336 MHz` on stock PU-18 vs `GPIO 3 RC5`) and at **`IC103.4 CRYSTALP`** (`67.7376 MHz`, `67.800 MHz` Pico, or overclock mod frequency!) + `IC103.201 SYSCK0`.
2. **Mechacon ↔ PicoStation protocol**
   - Capture 8 channels simultaneously (`>= 10 MS/s`): `XLAT (GP0)`, `CMD_CK (GP27)`, `CMD_DATA (GP26)`, `SENS (GP14)`, `SCOR (GP18)`, `SQCK (GP1)`, `SQSO (GP19)`, `RESET (GP7)`.
   - Check (a) `RESET` LOW pulse of `300 ms` at startup, (b) `XLAT` falling after each 8/16/24-bit group of `CMD_CK`/`CMD_DATA`, (c) HC05 polls `SENS($4X XBUSY)` and receives a transition after `ASEQ FOCUS_ON ($47)`, (d) `SCOR` pulses at `75 Hz` (`13.32 ms`) / `150 Hz` (`6.66 ms`) followed by `96` clocks `SQCK` + `12` bytes `SubQ`, (e) on `SCEX (GP4)` frames at `250.0 bps` (`4.000 ms/bit`, `8N2` inverted `"SCEI"`) only with `GFS=1` in the lead-in.
3. **I²S bus and SD card**
   - `DA15` (`2.11875/4.2375 MHz`) and `LRCK` (`44.14/88.28 kHz`) with **exact ratio 48:1**. Check for *overshoot/ringing* `< 3.8 V` on the wires.

---

## 3. Recommended macro photos (`PU-8` and `PU-18`)

For future revisions, resolve the points marked `[UNKNOWN]` with these photos.
1. Well-lit **overview of both sides** showing silkscreen `1-658-467-XX` / `1-664-537-XX` and fuse markings `PS601..605`.
2. Close-ups of **`IC309` (`CXD2510Q`, `PU-8`)** and **`IC701` (`CXD2545Q`, `PU-18`)** clearly showing lifted pins from the side to confirm no bridges to pads.
3. Close-up of the **oscillator area (`X101`, `X201`, `X302`) + overclock mod** (both sides) showing exactly which crystal/resistor/filter was removed and where the overclock wire or `APLL` is soldered.
4. Close-up of the **underside (`QSB` or fly-wires)** showing scraped pads, the locations of the 3 removed resistors (`PU-8`) / 1 removed resistor (`PU-18`) and surrounding silkscreen (`Rnnn`, `CLnnn`).
5. Close-up of **`IC304` (`MC68HC05`)** and **`IC102` (BIOS `40p`/`32p`)** to record the exact mask code (`4246xx` / `SC4309xx` / `SONY 20xx`) and the `SCEx` amplifier/comparator (`IC702` / `IC706 uPC5023GR-118`).
