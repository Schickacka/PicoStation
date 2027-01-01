[Português (BR)](../../hardware/DOC_F_ARQUITETURA_PICOSTATION.md) · **English** · [Nederlands](../../nl/hardware/DOC_F_ARQUITETURA_PICOSTATION.md)

# Document F — PicoStation hardware and firmware architecture and RP2040 electrical analysis

> Based on direct inspection of `src/*.cpp`, `src/*.c`, `include/*.h`, `pio/main.pio`, `CMakeLists.txt`, `boards/*.cmake`, `picostation_pico1.elf` / `.elf.map`, `HANDOFF.md`, `releases/RC5/PATCHES.md`, binary analysis and disassembly of `releases/RC5/flash/*.bin`, the schematic for `paulocode/picostation_pcb.kicad_sch` and the **official RP2040 data sheet (section 5.2.3)**.

---

## 1. Clock synthesis, PLL, PWM, PIO and memory on the RP2040 `[CONFIRMED]`

### 1.1 System PLL (`271.200 MHz`) and PWM clocks (`src/main.cpp`, `src/picostation.cpp`)
- **PLL configuration (`vcocalc` / `set_sys_clock_khz(271200, true)`)**
  - Internal regulator set to **`1.15 V`** (`VREG_VOLTAGE_1_15`) + delay of `100 ms`.
  - From the Pico crystal `12.000 MHz`: `REFDIV=1, FBDIV=113 → VCO = 1356.0 MHz`, `PD1=5, PD2=1 → clk_sys = clk_peri = 271.2000 MHz` `[CONFIRMED]`.
- **PWM outputs on `src/picostation.cpp:58-83, 389-419` (all exact integer divisors, no fractional PWM jitter)**

| Signal (`Pin`) | GPIO (`pico1`/`plus`) | `wrap` | `clkdiv` | `level` | `invert` | Generated frequency (PS1 nominal) | Static error | Function |
|---|---|---|---|---|---|---|---|---|
| **`CLK`** (`pwmMainClock`) | `21` / `21` | `1` (period 2) | `2` | `1` (50%) | `false` | **`67.800000 MHz`** (`67.7376 MHz`) | **`+0.09212%`** (`+921.2 ppm`) | Master (`APLL` / CD Decoder / CPU if `X101` removed) |
| **`DA15` (`BCLK`) 1x** | `15` / `15` | `31` (period 32) | `4` | `16` (50%) | **`true`** | **`2,118,750 Hz`** (`2,116,800 Hz`) | `+0.0921%` | I²S bit clock (`48 × LRCK`) |
| **`DA15` (`BCLK`) 2x** | `15` / `15` | `31` (period 32) | `2` | `16` (50%) | **`true`** | **`4,237,500 Hz`** (`4,233,600 Hz`) | `+0.0921%` | I²S bit clock at `DSPB=1` (`2x`) |
| **`LRCK` 1x** | `17` / `17` | `1535` (period 1536) | `4` | `768` (50%) | `false` | **`44,140.625 Hz`** (`44,100 Hz`) | `+0.0921%` | Word Select (`75.069 sectors/s`, `13,321.06 µs/sector`) |
| **`LRCK` 2x** | `17` / `17` | `1535` (period 1536) | `2` | `768` (50%) | `false` | **`88,281.25 Hz`** (`88,200 Hz`) | `+0.0921%` | Word Select (`150.138 sectors/s`, `6,660.53 µs/sector`) |
| **`GPIO 3` *(RC5 only)*** | `3` (absent in `src/`) | `67` (`PU8`) / `63` (`PU18`) | `1` | `34` / `32` | `false` | `3.9882 MHz` (`PU8`) / `4.2375 MHz` (`PU18`) | `-0.294%` / `+0.092%` | **Clock `OSC1` of `MC68HC05`** (`X302` / `CXD2545Q.68`) |
| **`Si5351` DFO (`I2C0`)** | `12,13` / `8,9` | — | — | — | `8 mA` | `53.203425 MHz` (CLK1) / `53.693175 MHz` (CLK2) | Own crystal | PAL/NTSC GPU clock (prevents color loss from offset `+921 ppm`) |

> **Switching 1x↔2x** — `updatePlaybackSpeed()` (`src/picostation.cpp:411-416`) briefly clears `pwm_set_mask_enabled(0)` when reconfiguring `DA15`/`LRCK`. All slices stop on the same cycle for tens of nanoseconds, then restart in sync `[CONFIRMED]`.

### 1.2 Four state machines on `pio0` (`30/32` instructions) + `spi1` at 30 MHz `[CONFIRMED]`
*Correction. The project uses **4 state machines** on `pio0`, **not 5**. The SD card uses the hardware peripheral **`spi1`** instead of PIO.*

1. **`pio0 SM 0` (`i2s_data`, 3 instr.)** — `in = DA15 (15)`, `out = DA16 (16)`, **`input_sync_bypass` enabled on `DA15`** (required at 4.24 MHz to avoid the synchronizer’s 2-cycle delay), `shift_right=false` (MSB-first), `autopull=true (24 bits)`, TX FIFO joined (`8 words`).
2. **`pio0 SM 1` (`mechacon`, 7 instr.)** — `in = CMD_DATA (26)`, `jmp_pin = CMD_CK (27)`, RX FIFO joined (`8 words`), `shift_right=true` (**LSB-first**), triggers **`IRQ 0`** (`PIO0_IRQ_0`) every 8 bits (`rxf >> 24`). Requires `GPIO_CMD_CK == GPIO_CMD_DATA + 1`.
3. **`pio0 SM 2` (`soct`, 8 instr.)** — `out = SQSO (19)`, `in = SQCK (1)`. Loading `0xFFFFFFF` outputs **`x = 16` (17 bits `1`)** in sync with `SQCK`. `push block` notifies Core 0.
4. **`pio0 SM 3` (`subq`, 12 instr.)** — `out/set = SQSO (19)`, `in = SQCK (1)`. Pulls 3 dwords (`96 bits`), initially sets `SQSO=1`, shifts **LSB-first** on the edge of `SQCK`, then forces `SQSO=0` and loops indefinitely (`hang`) until the next sector.
5. **DMA + SRAM cache (`src/i2s.cpp`)** — 1 DMA channel (`DREQ_PIO0_TX0`, `1176 × 32-bit = 4704 B/sector`) fed by a circular cache of **`32 sectors` (`pioSamples[32][1176] = 150,528 B`)**. Core 1 loads sectors from SD (`spi1 @ 30 MHz`, `12 mA`, `SLEW_FAST`), computes ECC/EDC + `scramble_data()` and waits for the edge `LRCK 1→0→1` before arming each sector `[CONFIRMED]`.

### 1.3 Core responsibilities and actual memory usage (`picostation_pico1.elf`) `[CONFIRMED]`
- **Core 0** — GPIO IRQs (`RESET` open-drain 300ms + short/long reset, `DOOR` debounce 50ms, `XLAT` falling edge), `PIO0_IRQ_0` (`mechacon`), `moveSled` (tick `29 µs`), `send_subq` via alarm (`<= 3333 µs`), `resetXBUSY` via alarm (`15 ms`), `LMTSW`, switching 1x/2x PWM and draining `SOCT`.
- **Core 1** — SD/FatFs reads via `spi1`, sector generation, menu (`DirectoryListing`), DMA I²S-loop (`6.66 ms/sector` maximum margin at 2x!) and **`ModChip::sendLicenseString`** (250 bps non-blocking).
- **Verified usage (`arm-none-eabi-size` / `.elf.map` on `tools/build-src/picostation_pico1.elf`)**
  - Flash: **`320,908 B`** (`~313.4 KB`).
  - Main SRAM (`256 KB` at `0x20000000`): **`213,596 B` (`81.48%`)** — `.ram_vector_table = 192 B`, `.data = 42,436 B` (**`41,008 B` / 126 functions `__time_critical_func` copied to SRAM** to avoid XIP cache stalls during DMA/IRQ), `.bss = 170,964 B` (including `150,528 B` from `pioSamples`) and `.heap = 2,048 B`. Free space **`48,548 B` (~47.4 KB)** plus the dedicated 4 KB `scratch_x`/`scratch_y` (stacks for cores 1 and 0).

---

## 2. Explaining the two bytes `PU-8` vs `PU-18` and the `_OC` variants of RC5 `[CONFIRMED]`

Disassembly and analysis of the memory maps of the official binaries in `releases/RC5/flash/` explain the bytes reported in `releases/RC5/PATCHES.md`.

1. **Exact two-byte difference between `picostation_PU8.bin` and `picostation_PU18.bin` (`0x3CB04..0x3CB23`)**
   - These belong to the `PWMSettings` struct for **`GPIO 3`** (implemented in closed-source RC5 but **absent from snapshot `src/`**, where `GPIO 3` is free on `pico1` or assigned to `EXP_BUTTON0` on `plus_pico1`).
     - **`PU-8` (`0x3CB18 = 0x43 [67]`, `0x3CB22 = 0x22 [34]`)** — $271.2\text{ MHz} / 68 = \mathbf{3.988235\text{ MHz}}$ (duty 50%), replacing crystal `X302 = 4.000 MHz` feeding the **`MC68HC05` (`IC304`)** (`-0.294%`).
     - **`PU-18` (`0x3CB18 = 0x3F [63]`, `0x3CB22 = 0x20 [32]`)** — $271.2\text{ MHz} / 64 = \mathbf{4.237500\text{ MHz}}$ (duty 50%), replacing signal `FSOF = 4.2336 MHz` from lifted pin **`IC701.68`** (`+0.0921%`) feeding `IC304.14` (`OSC1`).
   - **CRITICAL warning when compiling `src/`** — **`src/` does NOT set up PWM on `GPIO 3`**. If the motherboard (`PU-8` or `PU-18`) is wired for `RC5` (with `X302` removed on `PU-8` or `IC701.68` lifted on `PU-18`), **the Mechacon `IC304` will lose its clock when you flash a UF2 built from `src/`!** For classic `xStation` or standard `src/` installations, keep `X302` and `IC701.68` intact unless support for `GPIO 3` is added to `src/`.

2. **Decoding routine `_OC` (`PU8_OC.bin` / `PU18_OC.bin`, `0x35CF8..0x35D94`)**
   - This routine **dynamically overclocks the Mechacon `IC304` and proportionally adjusts `UART1` for `SCEx`** to speed up HC05 responses and seeks at runtime.
     - **`PU8_OC`:** normal → `wrap=65` (`4.109 MHz`), `uart1=257 bps` (limited by PL011 to `258.64 bps`), `c_MaxTrackMoveTime=29`. OC mode → `wrap=41` (**`271.2/42 = 6.4571 MHz` = `+61.4%`** on HC05!), `level=21`, **`uart1=404 bps`** (`0xCA << 1`, proportional to `6.457/4.000 × 250 = 403.6 bps`, without saturating `IBRD`!), `c_MaxTrackMoveTime=15`.
     - **`PU18_OC`:** normal → `wrap=63` (`4.2375 MHz`), `uart1=250 bps` (`258.64 bps`), `c_MaxTrackMoveTime=29`. OC mode → `wrap=35` (**`271.2/36 = 7.5333 MHz` = `+77.9%`** on HC05!), `level=18`, **`uart1=444 bps`** (`0xDE << 1`, proportional to `7.533/4.234 × 250 = 444.9 bps`), `c_MaxTrackMoveTime=15`.
   - *Comparison with `HANDOFF.md`.* `HANDOFF.md` described the bench setup as `"PU-8, overclock (oscilador removido) e BIOS japonesa (SCEI)"` (PU-8, overclocked, oscillator removed, Japanese SCEI BIOS). This likely referred to CPU overclocking and removal of `X101`/`X302`. Disassembly confirms that the RC5 `*_OC` binaries specifically overclock the **Mechacon clock on `GPIO 3`** and scale `UART1` + `c_MaxTrackMoveTime=15` `[CONFIRMED]`.

---

## 3. Electrical review of RP2040 (`3.3 V`) vs. PS1 buses (`3.48–3.54 V`, `5.0 V`, `7.92 V`) `[CORROBORATED]`

### 3.1 Logic level compatibility and absolute limits (RP2040 data sheet, section 5.2.3)
- `IOVDD` nominal `3.30 V` (absolute maximum **`3.63 V`**). `VSYS` (via `RT6150`) accepts `1.8 V..5.5 V`.
- **`V_PIN` absolute maximum on digital pins** — **`IOVDD + 0.5 V`** (**`3.80 V`** when `IOVDD = 3.30 V`, **only `0.50 V` when `IOVDD = 0 V`!**).
- **Warning** — RP2040 GPIO pads **do NOT tolerate 5 V**. Internal ESD diodes conduct directly to `IOVDD` above `IOVDD + 0.5 V` (`FT` protects only against small currents or up to `3.63 V` under limited power-off conditions).
- Thresholds at `3.3 V`: `VIH >= 2.0 V`, `VIL <= 0.8 V`, `VOH >= 2.62 V`, `VOL <= 0.5 V` ↔ PS1 CMOS at `3.5 V` (`VIH ~ 2.45 V`, `VIL ~ 1.05 V`) leaves a comfortable logic margin (~`0.85 V` high, open circuit).

### 3.2 Electrical risks on the bench (`PU-8` & `PU-18`)
1. **`+3.5V EVER` on `PU-8` (`CN602.5 = 3.54 V` always live) & *back-powering* [`HIGH RISK`]**
   - While the power cord of the `PU-8` is plugged in, even with Power off, `CN602.5` stays at `3.54 V`. At startup a transient occurs between the PS1’s `+3.5V` and the Pico’s `7805 → 1N5819 → RT6150 (3.3V)`.
   - Connecting **USB to the Pico** without diode **`D1 (1N5819)`** or with a partially powered `PS1` can feed PS1 rails through GPIO pins (`RESET`, `DOOR`, `XLAT`, `SQCK`)! **Always unplug the power cord before working on or connecting USB to the `PU-8`.**
2. **Pin `33` of `CXD2510Q` (`VDD 5V` on `PU-8`) [`HIGH RISK` if shorted or not lifted]**
   - `psx-spx` explicitly documents `IC309.33 = VDD 5V` on `PU-8` (`CXD2510Q`). With an improperly isolated signal or a TTL/CMOS oscillator at `5 V` near `X101`/`APLL`, applying `5.0 V` to an RP2040 pin destroys GPIO/IOVDD. Use a multimeter to check maximum DC voltage at `XLAT`, `CMD_DATA`, `CMD_CK`, `SQCK`, `DOOR`, `RESET` and point `APLL` (`DOC_G`).
3. **`SCEX_DATA` (`GPIO 4`) push-pull vs. original comparator (`IC702`/`IC703`/`IC706 uPC5023GR-118`) [`MEDIUM RISK`]**
   - **Status (2026-12-10)** — Per board via `CMakeLists.txt`. PU-18 **forced open-drain/Hi-Z** (gate IC706, inverted words in `src/modchip.cpp` `encodeScexChar`, program `scex_tx_od` with internal pull-up) and PU-8 **forced push-pull** (op-amp IC702, verified on 100% of boots). The previous global push-pull description is obsolete. Validating open drain on PU-18 (10 cold boots) is still required to confirm the safe default on hardware. Topology reference: `PSNee`/`Old Crow` (open-collector with pull-up/series resistor `>= 470 Ω..1 kΩ`).
4. **Signal integrity with loose wiring (`67.8 MHz CLK`, `30 MHz SD_SCK`)**
   - Long wires (> 10–15 cm) without a ground return plane cause inductive *ringing* (`> 3.8 V` on the Pico or a `CRC` read error on SD at `30 MHz`). Recommended series damping resistors (`22–47 Ω` on `CLK`/`DA15`/`DA16`/`LRCK`/`SD_SCK`, and `100–470 Ω` on the PS1’s `3.5 V` inputs).

---

## 4. Phase 1 fixes and plan for `PicoStation-main` `[CONFIRMED]`

- **Phase 1 fixes reviewed and compiled with 0 warnings (`HANDOFF.md` / `docs/source-changes.patch`)**
  1. Zone calculation after clamping (`cur_zone = 15` correct at `c_sectorMax = 333000`, fixes a one-step reverse seek error in games like *Resident Evil*).
  2. Flag `-DPICOSTATION_SUBQ_CRC=ON` (actual CRC-16/CCITT for the 12 SubQ bytes instead of `0xBEEF`, parameters `poly=0x1021/init=0/xorout=0xFFFF` checked against IEC 60908, psx-spx and vectors on 2026-12-10. Remains OFF pending hardware A/B testing, see DOC_D §4.4 and PS1_NOTAS D4).
  3. Precise bit-banging of `SCEx` at **`250.0 bps` `8N2` inverted** (`-DPICOSTATION_SCEX_REGION=2` for `SCEI`, hysteresis `17`), eliminating the `+3.456%` UART1 error in RC5.
  4. UART0 collision protection in `CMakeLists.txt` (`PICO_DEFAULT_UART_TX/RX = 0/1` conflicts with `XLAT=0`/`SQCK=1` if `DEBUG_LOGGING_ENABLED=1`).
- **Recommended technical plan for this workspace**
  1. **Immediate (before testing on `PU-8 OC/SCEI`)** — Measure voltages as in `DOC_G`. Check for `X302` or whether `GPIO 3` PWM at `4.000 MHz` from RC5 needs porting to `src/`. Check `APLL`/`X101` and `IC309` for 3.5V vs 5V. Add optional open drain for `SCEX_DATA`. Update `initHW()` in `picostation.cpp` to check `!= NOT_USED (31)` before initializing `I2C0`.
  2. **Medium term (port and stability `PU-18`)** — Check polarity of `XBUSY` (`$4X` inverted in `cmd.h`). Handle any `$39xx` accessed by `vC2` during diagnostics. Test `Si5351` DFO for PAL games on `SCPH-5500 SCEI`. If long cables cause CRC errors, consider reducing `SD_BAUD_RATE` from `30 MHz` to `20–24 MHz` and adding a series resistor.
  3. **Long term** — Implement support for `GameID` (`0x81 / 0x21`) in `SIO0` for integration with `MemCard Pro`/`PicoMemcard+`.
