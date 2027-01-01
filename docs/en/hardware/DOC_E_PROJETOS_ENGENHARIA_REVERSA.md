[Português (BR)](../../hardware/DOC_E_PROJETOS_ENGENHARIA_REVERSA.md) · **English** · [Nederlands](../../nl/hardware/DOC_E_PROJETOS_ENGENHARIA_REVERSA.md)

# Document E — PS1 reverse engineering projects, modchips, ODEs and peripherals

> Technical comparison based on `psdevwiki.com/ps1/*`, `psx-spx.consoledev.net`, `consolemods.org/wiki/PS1:*`, `github.com/x-station`, `github.com/paulocode/picostation`, `github.com/megavolt85/picostation`, `github.com/tzmwx/PICOSTATION-PU8-PU18`, `github.com/kalymos/PsNee`, `github.com/postal2201/PSNee_V8`, `github.com/dangiu/PicoMemcard`, `github.com/darthcloud/BlueRetro`, `github.com/brad-lin/FreePSXBoot` and a local audit of `PicoStation-main`.

---

## 1. Modchip types (wobble bypass `SCEx` and BIOS patching) `[CORROBORATED]`

Traditional modchips keep the optical drive. They synthesize the digital authentication signal `"SCEA"`/`"SCEE"`/`"SCEI"` (250 bps) and/or *patch* the boot ROM bus at runtime.

| Project | Hardware | Compatible revisions | Signals / Key points | Stealth / Operation | Limitations / Notes |
|---|---|---|---|---|---|
| **Old Crow** (1997) | `Z8` / `PIC16C54/84` / `PIC12C508` (4 wires) | `PU-7..PM-41` *(partial on locked BIOS versions)* | `VCC`, `GND`, `DATA (SCEx)`, `GATE` (`PU-7/8`) | Continuous blind injection of `SCEx` without `DOOR`/`SQCK` | **No stealth**. Detected by games with modchip checks (`19h,04h/05h`). With original discs, ground `GATE` to avoid contention `[CONFIRMED]`. |
| **Mayumi v4** | `PIC12C508` / `509` / `12F629` | **`PU-18` onward** (**incompatible with `PU-7`/`PU-8`**) | `VCC`, `GND`, `DATA`, `XLAT`, **`CLK` (`4.23 MHz` MechaCon)**, `DOOR`/`WFCK` | Uses the HC05 clock (no RC oscillator drift) and monitors `XLAT` to silence `SCEx` after boot `[CONFIRMED]` | Needs two timing profiles for `PU-18/20`. Fails on `PU-7/8` because the clock of `X302` runs at `4.000 MHz` `[CONFIRMED]`. |
| **MM3** | `PIC12F629` / `12C508` | **`PU-7`..`PM-41`** (partial stealth on `PU-7/8`) | `VCC`, `GND`, `DATA`, `GATE`/`WFCK`, `DOOR`, `RESET` | Mayumi v4 port using the **internal PIC oscillator** (no HC05 clock wire, optional four-wire non-stealth mode) `[CONFIRMED]` | Baud rate less accurate than with an external clock. On `PU-7/8` stealth is not 100% immune to temperature changes `[CORROBORATED]`. |
| **OneChip** | `PIC12C508` / `12F629` | **PAL PSone (`SCPH-102`)** only | `DATA`, `WFCK`, **`BIOS D2/A18` (ROM patch)** | MM3 + *live BIOS patch* (forces a bit during boot ROM reads for JP/US games) `[CONFIRMED]` | No mode switch via Reset (PSone lacks the dedicated wire found on Fat models). Requires DFO/NTSC fix for color on PAL TVs `[CONFIRMED]`. |
| **PsNee (`v7`/`v8`)** | `ATtiny25/45/85` *(no BIOS patch)*, **`ATmega328/168/32U4`**, `CH32V003`, `RP2040` (`kalymos` / `postal2201`) | **`PU-7`..`PM-41(2)`** *(universal)* | `VCC`, `GND`, `DATA`, `GATE`/`WFCK`, **`SQCK` + `SUBQ`**, optional **`BIOS Ax/Dx` + `RESET`** (8–10 wires) | **100% stealth on `PU-7/PU-8`**. Decodes **SubQ in real time** via `SQCK`/`SQSO` and injects `SCEx` only in the boot area. **All I/O goes Hi-Z** between injections to prevent RF noise on `PM-41(2)` `[CONFIRMED]` | `ATmega328` requires `BOD = 2.7V` and **ISP** programming without a bootloader for strict BIOS patch timing (`H:DF, L:EE/FF` in `PSNee_V8`) `[CONFIRMED]`. |
| **Chipless (`psx-spx`)** | 0 ICs (2 diodes + PCB jumper) | Prototype / only `PU-22+` (`[CORROBORATED]`) | `SCEx` / `GND` / manual pull `[CORROBORATED]` | Historical reference to manual boot / pin bridging only | No stealth or automatic support for games with modchip detection. |

---

## 2. PS1 ODE architectures (`xStation`, `PSIO`, `MODE`, `ArcStation`, `PicoStation`) `[CORROBORATED]`

The PS1 CD-ROM signal chain offers **three electrical interfaces** for interception and disc emulation.

```mermaid
flowchart LR
    A["1. Analog RF<br/>Laser Pick-up / RF-Amp<br/>(ArcStation: emulates RF EFM)"] --> B["2. Digital DSP <-> Decoder<br/>DA15, DA16, LRCK, C2PO, SQSO, SENS<br/>(xStation, MODE, PicoStation)"]
    B --> C["3. CPU bus SBUS<br/>/CS5, /IRQ2, D0..D7 via PIO<br/>(PSIO + Switch Board)"]
```

| ODE project | Architecture / MCU / FPGA | Interface | Supported models / boards | Keeps drive? | Soldering | Pros, cons and documented details |
|---|---|---|---|---|---|---|
| **xStation** (`@ramapcsx2`) | **ESP32 (WROOM-32)** + support logic | **2 (DSP ↔ Decoder)**: I²S + SubQ + SENS + `SCEx` | `PU-7`, `EARLY-PU-8`, `LATE-PU-8`, `PU-16` (`tzmwx`), **`PU-18`** | No | QSB + lift **4 pins** (`PU-7/8`) or **8 pins** (`PU-18`) + passive removal + wire `APLL`/`IO` | Uses original Sony `CXD1815Q` and `MC68HC05` for very high hardware fidelity (`DMA3`, actual HC05 timing), no DRM. Limited to boards with an exposed DSP bus `[CONFIRMED]`. |
| **PicoStation** (`paulocode` / `megavolt85` / our fork) | **Raspberry Pi Pico (`RP2040` / `RP2350` + PIO/PWM/DMA)** | **2 (DSP ↔ Decoder)** — same 20p QSB system as xStation | `EARLY-PU-8`, `LATE-PU-8`, **`PU-18`** *(incompatible in practice on `PU-16` according to `tzmwx`)* | No | As for xStation (`QSB + FFC 20p`) or fly-wire (`tzmwx`). `RC5` also uses `GPIO 3` for HC05 clock | Very low cost, open source (Apache 2.0 in `src/`, `RC5` has closed binaries in `releases/RC5/`). Compatibility improving. Requires **exFAT** (megavolt85). Watch the **offset `+0.092%` (`67.8 MHz`)** and **RP2040 voltage `3.3V`** `[CONFIRMED]`. |
| **MODE** (`Terraonion`) | FPGA / SoC | **2 (DSP ↔ Decoder)** | `PU-7`, `PU-8`, `PU-18` (same QSB family as xStation) | No | As for xStation | SATA HDD/SD support. Expensive, proprietary firmware with DRM and a history of CD-DA glitches on PS1 (`consolemods`) `[CONFIRMED]`. |
| **PSIO** (`Cybdyn`) | FPGA + ARM in PIO cartridge + Switch Board | **3 (`SBUS /CS5, /IRQ2`)** | **`PU-7`..`PU-22`** officially (`PU-23`/PSone with extensive soldering) | **Yes** (switch between real CD and SD) | Install Switch Board on `CN103` PIO + cut 3 traces (`/CS5`, `/IRQ2`, `SBEN`) | Independent of external `CXD1815Q` (emulates entire controller and HC05). Compatibility issues in hardware-sensitive games (e.g. `Vib Ribbon`), DRM firmware and occupies PIO port `[CONFIRMED]`. |
| **ArcStation** | FPGA / high-speed DAC | **1 (Pickup RF / analog EFM)** | **All (`PU-7` to `PM-41(2)`)** | No (replaces laser assembly, plug-and-play) | **No soldering** (plug into connector `CN701/CN702` + FFC) | Only solderless ODE compatible with `PU-20..PM-41(2)`. VMC on Fat, expensive and hard to find `[CORROBORATED]`. |

### History of PicoStation branches (`[CONFIRMED]` via local repositories and GitHub)
1. **`paulocode/picostation` (2022–2024, archived C code)** — Proof of concept in pure C with one fixed image `UNIROM.bin/.cue`. Unstable with multiple tracks, initially unreliable `SCEx` (later patch by `OldBoredEE`), dependent on `picostation_pcb` (`LM78M05` + `1N5819`).
2. **`megavolt85/picostation` (2025+, C++, stability and exFAT)** — C++ rewrite with the CUE parser from `PCSX-Redux`, SD-SPI-driver `carlk3` at `30 MHz`, menu loader (`DirectoryListing`), **32-sector SRAM cache**, critical functions in SRAM (`__time_critical_func`) and closed `RC5` binaries (`PU8`, `PU18`, `PU8_OC`, `PU18_OC`, variants `_SCEA`/`_SCEE`/`_SCEI` and `_fast`). As documented in `DOC_F`, `RC5` introduced PWM on `GPIO 3` (HC05 clock `3.988 MHz`/`4.238 MHz`), `UART1` on `GPIO 4` (258.6 bps 8N1→patch 8N2) and dynamic OC mode (`6.46 MHz`/`7.53 MHz`), but also a zone bug (`sectorMax=333000 -> cur_zone=14`).
3. **`tzmwx/PICOSTATION-PU8-PU18`** — Documents **direct wiring (*fly-wire*) without a QSB** for `PU-8` and `PU-18`. Recommends connecting `DOOR` to simulate a closed lid during testing and reports failure on `PU-16 SCPH-5903`.
4. **Audited local fork (`PicoStation-main`)** — Combines the C++ base with critical patches in `HANDOFF.md` and `docs/source-changes.patch`. Optional SubQ CRC-16 CCITT (`PICOSTATION_SUBQ_CRC`), precise bit-banging of `SCEx` at **250.0 bps 8N2** inverted, hysteresis `17` and seek state/zone fixes in `drive_mechanics.cpp`/`cmd.cpp` (details in `DOC_F`).

---

## 3. Other relevant reverse engineering projects (`[CONFIRMED]` / `[CORROBORATED]`)

- **Open-source memory cards and exploits (`PicoMemcard`, `MemCard Pro`, `FreePSXBoot`, `tonyhax`, `UniROM`)**
  - **`PicoMemcard` / `PicoMemcard+` (`dangiu`)** — RP2040 with PIO on SPI bus `SIO0` (`~250 kHz`, pins `1,2,4,5,6,7,9`, omitting `3=+7.5V` and `8=/IRQ10`). **Critical warning** — Never connect the Pico to USB while connected to PS1 without isolation or a diode. This can destroy the PS1 bus at `3.5V` or the regulator! Stores 128 KB blocks in internal flash or on microSD (`PicoMemcard+`) and allows virtual card switching.
  - **`MemCard Pro` / protocol `GameID` (`0x81`, subcommand `0x20`/`0x21`)** — ODEs (`xStation`, `PSIO`, future PicoStation extensions) send the **Game ID (e.g. `SLUS_00123`)** over bus `SIO0` using the proprietary command **`0x21`** for automatic virtual card selection. The `FreePSXBoot` protocol relies on a slot/filesystem index validation flaw in the BIOS memory card handler (missing register/stack bounds checks) to run arbitrary code from the memory card slot without a modchip `[CORROBORATED]`.
  - **`tonyhax` / `tonyhax international`** — Savegame exploits + *Secret Unlock* (`50h..56h` on non-Japanese BIOS/HC05 `vC1+`) + *CD swap* to bypass protection without extra hardware.
- **Controller adapters (`BlueRetro` — `darthcloud`, `BlueMemCard` — `ChrispyNugget`)**
  - **ESP32** (`SPI/GPIO` with low latency emulating protocol `SIO0` LSB-first `0x01`/`0x42`/`0x43`, DualShock `5A73h`, mouse `5A12h`, Multitap `5A80h`) for up to 4 simultaneous Bluetooth controllers. `BlueMemCard` combines `BlueRetro` + `PicoMemcard` in one internal PCB module/cartridge.
- **Digital HDMI capture and S/PDIF audio (`PS1Digital` / `RetroGEM`, `Pep Audio 1.2`)**
  - **`PS1Digital` (`black-dog.tech` / `RetroGEM`)** — Specifically for **`PU-18` and `PU-20`** (`CXD8561xQ` 208p). Directly taps all 24 digital RGB bits (`DAC.R0..7, G0..7, B0..7`, pins `160..189`), `PCK` (`199`), `/HSYNC` (`159`), `/VSYNC` (`158`), I²S-audio + **integrated `PSNee` and `IGR` (In-Game Reset)** on a flex PCB soldered over the GPU/DAC `[CONFIRMED]`.
  - **`S/PDIF Mod` (`Pep Audio 1.2` / `TheRetroChannel PIO Adapter`)** — Captures `DATA`, `BCK (BCLK)`, `LRCK`, `MCLK` (from SPU/DAC `IC402` or pins `32/33/66/67` of parallel port `CN103` on `PU-7..PU-20`) and converts it to optical TOSLINK (`TX178A`) powered at `+5V` `[CONFIRMED]`.
- **CPU overclock mod (`ConsoleMods`)** — Replaces the `67.7376 MHz` clock (`CPU = 33.8688 MHz`) at input **`IC103.4` (`CRYSTALP`, lifted pin)** with a 4-pin oscillator such as `80 MHz` (`CPU = 40 MHz`, keep the clocks separate or watch the audio/CD clock divider `÷0x600` when removing `X101`!) `[CONFIRMED]`.
