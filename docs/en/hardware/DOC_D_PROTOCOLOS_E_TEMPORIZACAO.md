[Português (BR)](../../hardware/DOC_D_PROTOCOLOS_E_TEMPORIZACAO.md) · **English** · [Nederlands](../../nl/hardware/DOC_D_PROTOCOLOS_E_TEMPORIZACAO.md)

# Document D — Logic, internal buses and hardware protocols (PS1 / PSone)

> Addresses, registers, cycle timings and frame formats come from `psx-spx.consoledev.net`, `psdevwiki.com/ps1/*`, the data sheets for `CXD2510Q`/`CXD2545Q`/`CXD1815Q` and direct inspection of the source code in `PicoStation-main`.

---

## 1. CPU (`MIPS R3000A` / `CW33300`), memory map, BIU and DMA `[CONFIRMED]`

### 1.1 Physical map, virtual address spaces, i-cache, scratchpad and write queue
- **Core** — MIPS R3051 (`CW33300`, 33.8688 MHz nominal, 33.9000 MHz with `GPIO_CLK = 67.800 MHz` on PicoStation), 32-bit, little-endian, pipeline with a one-instruction *load delay slot* and a one-instruction *branch delay slot* `[CONFIRMED]`.
- **Virtual segments**
  - `KUSEG` (`0x00000000..0x7FFFFFFF`): cacheable (`i-Cache` + `write-queue`), no TLB (direct 1:1 mapping to physical `[28:0]`).
  - `KSEG0` (`0x80000000..0x9FFFFFFF`): cacheable mirror of `0x00000000..0x1FFFFFFF`.
  - `KSEG1` (`0xA0000000..0xBFFFFFFF`): **uncached**, bypasses `i-Cache` and `write-queue` (required for I/O `0xBF80xxxx` or safe reads of memory modified by DMA).
- **Core-local memory and BIU (`FFFE0130h`)**
  - **`i-Cache` (4 KB)** — 256 lines × 4 words (`16 B`/line), `tag = phys_addr[31:12] | valid[3:0]`. Controlled by `BCC (0xFFFE0130)`: `[0] LOCK`, `[1] INV`, `[2] TAG` (flush together with `COP0_SR.IsC=1`), `[3] RAM` (enables scratchpad), `[9:8] IBLKSZ` (`0=2w, 1=4w`), `[11] IS1`, `[13] RDPRI`.
  - **Scratchpad (`0x1F800000..0x1F8003FF`, 1 KB)** — Reuses d-cache SRAM as fast RAM with zero wait states (available in `KUSEG`/`KSEG0`, absent from `KSEG1`). **Non-executable** (jumping there triggers a bus error) `[CONFIRMED]`.
  - **Four-word write queue** — CPU writes enter the queue, freeing the pipeline while the bus writes to RAM/I/O until all four slots fill.
- **Memory controller (`0x1F801000..1020`, `1F801060`) `[CONFIRMED]`**
  - `0x1F801060 DRAM_CTRL`: BIOS default **`0x0B80`** on `PU-7` / `EARLY-PU-8` (`4× 512Kx8`, pin `43 = /CAS`, pins `46..49 = /WE3..0`) and **`0x0B88`** (bit 3 = 1) from `LATE-PU-8` (remaps pin `43 = /WE` and `46..49 = /CAS3..0`). **Bit 7** adds a wait state on consecutive accesses and **can hang CD-ROM loading on PU-8 if misconfigured** `[CONFIRMED]`.
  - Timing for `SBUS`: `DEV0` PIO (`0x1F801008 = 0x0013243F`, base `0x1F000000`), `DEV1` (`0x1F80100C = 0x00003022`), `DEV2` BIOS 512KB (`0x1F801010 = 0x0013243F`, `0x1FC00000`), `DEV4` SPU (`0x1F801014 = 0x200931E1` write / `0x220931E1` read, 16-bit), **`DEV5` CD-ROM (`0x1F801018 = 0x00020843` / `0x00020943`, 8-bit, `bit 13 = 0` Auto-Inc OFF for 4 consecutive reads of the same byte `RDDATA` in DMA3)**, `DEV8` (`0x1F80101C = 0x00070777`, `0x1F802000`), `COM_DELAY` (`0x1F801020`: recovery/hold/floating/pre-strobe = `0x00031125` / `0x0000132C`).

### 1.2 DMA controller (7 channels, `0x1F801080..10F4`) and arbitration `[CONFIRMED]`
- **Channels (`D#_MADR`, `D#_BCR`, `D#_CHCR`)**
  - `DMA0` MDECin (`1 clk/w`, `CHCR=0x01000201`); `DMA1` MDECout (`1 clk/w`, `0x01000200`).
  - `DMA2` GPU (`1 clk/w`): SyncMode 1 VRAM block (`BS <= 10h` on GPU v0, up to `8C0h` on GPU v2). SyncMode 2 **Linked-List** (`0x01000401`, 32-bit header `NPTR[23:0] | WordCount[31:24]`, end at `0xFFFFFF`).
  - **`DMA3` CD-ROM** (`0x1F8010Bx`): SyncMode 0 burst (`0x11000000`) or chopped (`0x11400100`). Actual speed **`24 clks/word`** in BIOS or **`40 clks/word`** in most games `[CONFIRMED]`.
  - `DMA4` SPU (`0x1F8010Cx`, `BS <= 10h`, `4 clks/w` theoretical, `0x01000201` write / `0x01000200` read).
  - `DMA5` PIO Expansion (`20 clks/w`), `DMA6` Clear Ordering Table / OTC (`1 clk/w`, `0x11000002`, decrement `-4`).
- **Priority and IRQs** — `DPCR (0x1F8010F0)` starts at `0x07654321` (lower digit = higher priority). `DICR (0x1F8010F4)` controls masks `[22:16]`, global enable `[23]`, W1C-flags `[30:24]` and **IRQ3** on transition `0->1` of `[31]`. DMA accesses RAM in **DRAM Hyper Page Mode** (~17 cycles per 16 words vs ~7 cycles/word on CPU).

### 1.3 Interrupts (`I_STAT`/`I_MASK`) and timers (`T0..T2`) `[CONFIRMED]`
- `0x1F801070 I_STAT` (acknowledge by writing `0` to the corresponding bit) / `0x1F801074 I_MASK`: `IRQ0 VBLANK`, `IRQ1 GPU`, **`IRQ2 CDROM`**, `IRQ3 DMA`, `IRQ4..6 TMR0..2`, **`IRQ7 Controller/MemCard`**, `IRQ8 SIO`, `IRQ9 SPU`, `IRQ10 Lightgun/PIO`. All IRQs are **edge-triggered** at the CPU controller. Software must acknowledge `I_STAT` before waiting for the next edge.
- Timers `0x1F801100..112F`: `T0` uses `SYSCLK` or `DOTCLK` (`IC103.160`), `T1` uses `SYSCLK` or `HBLANK` (`IC103.159`), `T2` uses `SYSCLK` or `SYSCLK/8`.

---

## 2. GPU, SPU and MDEC communication and internal data flow `[CONFIRMED]`

### 2.1 Interface CPU ↔ GPU ↔ VRAM
- Addresses `0x1F801810` (**GP0**: drawing commands, texture upload, VRAM↔CPU transfer, blitting, DMA2) and `0x1F801814` (**GP1 / GPUSTAT**: reset, FIFO, NTSC/PAL-video, DMA-direction, `GPUREAD` returns info/VRAM read results).
- **VRAM 1 MB** (`1024×512` halfwords) is **not directly visible** on the CPU data bus. The key differences are listed below.
  - `v0` (`CXD8514Q`, `PU-7` / `EARLY-PU-8`): dual-port VRAM, 5:5:5 truncation for Gouraud textures, `GP0(02h)` fails at `xpos[3:0]==0Fh`, `DMA2` limited to `BS <= 10h` (`FIFO=64 B = 16 words`).
  - `v2` (`CXD8561xQ`/`CXD9500Q`, `LATE-PU-8+`): standard 32-bit SGRAM, full dithering, `X/Y flip` (`GP0(E1h).12-13`), `DMA2` stable up to `8C0h`.

### 2.2 Interface CPU / CD-ROM ↔ SPU ↔ Analog audio
- Mapped at `0x1F801C00..1DFF` (16-bit bus `SBUS`). Supports **24 ADPCM voices (16 B BRR blocks)** at `44.1 kHz` and digital **Schroeder** reverb at `22.05 kHz`.
- **SPU-RAM (512 KB)** — `0x00000..0x003FF` capture buffer `CD Audio L`, `0x00400..0x007FF` captures `CD Audio R`, `0x00800..0x00FFF` voices 1 and 3, `0x01000+` samples and reverb buffer `[CONFIRMED]`.
- Digital CD audio arrives over the I²S bus from `CXD1815Q` (`BCKO`, `LRCO`, `DATO` → `IC308 CXD2925Q` pins `91..93 BCIA/LRIA/DTIA`, or internally on `CXD2938Q`/`CXD2941R`). CPU writes to the SPU must be **16-bit and even-aligned** (odd 8-bit writes are ignored, 32-bit writes are unstable).

---

## 3. CD-ROM subsystem CPU ↔ `CXD1815Q` ↔ `HC05` ↔ DSP (`CXD2510Q`/`CXD2545Q`) `[CONFIRMED]`

### 3.1 Host registers (`0x1F801800..1803`, 4 banks) and observed anomalies
- `0x1F801800` (`HSTS` read / `INDEX[1:0]` write): `[7] BUSYSTS`, `[6] DRQSTS` (data FIFO ready), `[5] RSLRRDY` (response FIFO ready), `[4] PRMWRDY`, `[3] PRMEMPT`, `[2] ADPBUSY`.
- Bank 0: `1801W=COMMAND`, `1802W=PARAMETER` (**actual 16-byte FIFO**), `1803W=HCHPCTL` (`[7] BFRD` enables reading `RDDATA`, `[6] BFWR`, `[5] SMEN`), `1801R=RESULT` (16B), `1802R=RDDATA` (8/16b, last block repeats the final byte/padding when read past `0x800`/`0x924`), `1803R=HINTMSK`.
- Bank 1: `1802W=HINTMSK`, `1803W=HCLRCTL` (`[2:0] CLRINT`, `[4:3] CLRBF`, `[6] CLRPRM`, `[7] CHPRST`), `1803R=HINTSTS` (`INT1`=sector ready, `INT2`=done, `INT3`=immediate ack, `INT4`=data end/pause, `INT5`=error).
- **Critical quirks for ODE emulation**
  1. **Glitch in `HINTSTS` (older boards such as `LATE-PU-8`)** — Bits `0..2` are asynchronous to the CPU clock. Reads may show false transitions `0→1→3` (~0.1%) or `0→4→5` (~1%). Games and BIOS must read twice when polling `[CONFIRMED]`.
  2. **Buffer-SRAM (`IC303`, 32 KB = 8 sector slots)** — The host sees only **2 complete slots (+1 incoming)** (`INT1`) because the HC05 uses simple flags without a FIFO. Without draining via `BFRD`, it skips to the last sector and overwrites at sector 9/17 without an overrun flag `[CONFIRMED]`.
  3. **Invalid commands (`1Dh`, `1Fh`, `5xh`)** return `INT5` without clearing the `PARAMETER` FIFO (`CLRPRM` required).

### 3.2 CD-ROM commands (`01h..1Fh`, `19h,xxh`, Unlock `50h..57h`) & timing in 33 MHz cycles
- **Main commands** — `01h Nop`, `02h Setloc(m,s,f BCD)`, `03h Play`, `04h/05h Forward/Backward`, `06h ReadN`, `07h MotorOn`, `08h Stop`, `09h Pause`, `0Ah Init`, `0Bh/0Ch Mute/Demute`, `0Dh Setfilter`, `0Eh Setmode` (`[7] Speed 2x`, `[6] XA-ADPCM`, `[5] 2340B sector`, `[4] Ignore`, `[3] XA Filter`, `[2] Report`, `[1] AutoPause`, `[0] CDDA`), `0Fh Getparam`, `10h GetlocL`, `11h GetlocP`, `12h Setsession`, `13h GetTN`, `14h GetTD`, `15h/16h SeekL/SeekP`, `19h Test`, `1Ah GetID`, `1Bh ReadS`, `1Ch Reset`, `1Dh GetQ` (`vC1+`), `1Eh ReadTOC` (`vC1+`), `1Fh VideoCD` (`PU-16`).
- **Key subcommands `19h,xxh`** — `04h/05h` reset/read SCEx counters (used for modchip detection), `20h` HC05 date/version, `21h` status of `POS0/DOOR`, `22h..25h` region/chipset strings. `50h` sends a raw `CX(...)` command to the DSP with optional parameters. `51h` (`vC2+ PU-18`) runs `CX(39xx)` with readback. `60h` reads HC05 RAM/I/O (`0x000..0x03F` I/O, `0x040..0x23F` RAM). `71h..76h` reads registers/SRAM of `CXD1815Q`.
- **Unlock Backdoor (`50h..56h`)** — Accepts strings `"Licensed by" "Sony" "Computer" "Entertainment" <region>` only on non-Japanese `vC1+` (USA/EUR). Always returns `INT5(11h,40h)`. **`58h..5Fh` crash the HC05**.
- **Measured timings (cycles at 33.8688 MHz, PSone PAL)** — `Nop` avg `0x0C4E1` (stopped `0x05CF4`), `Init` avg `0x13CCE`, `GetID` second response `0x04A00`, `Pause` 1x `0x21181C` / 2x `0x10BD93` / paused `0x01DF2`. **`Read INT1` 1x** = `451,584` cycles (`0x70800`, 75 Hz = `13,333.3 µs`). **`Read INT1` 2x** = `225,792` cycles (150 Hz = `6,666.7 µs`).

---

## 4. Internal protocol HC05 ↔ DSP/Servo (`DATA`, `CLOK`, `XLAT`, `SENS`, `SCOR`, `SQCK`, `SQSO`)

### 4.1 Boot and read sequence between CPU, HC05 and PicoStation

```mermaid
sequenceDiagram
    participant CPU as CPU IC103 / CXD1815Q
    participant HC05 as Mechacon IC304 (HC05)
    participant ODE as PicoStation (Emulates DSP + SubQ + Drive)

    Note over ODE: Core 0 holds /RES=0 for 300ms, waits 30ms for CMD_CK=1
    HC05->>ODE: CMD_CK/DATA LSB-first (e.g. $8x ModeSpec, $9x DCLV/2x, $Ex CLV)
    HC05->>ODE: XLAT falling edge (latch command, high nibble selects SENS mux)
    ODE-->>HC05: SENS pin updated (XBUSY/FOK/GFS/COUT)
    Note over HC05,ODE: AutoSeq Focus On ($47) -> PicoStation waits 15ms -> XBUSY reset, FOK=1
    HC05->>ODE: Seek Sled / Track Jump ($2x/$Bx/$Cx/$7xxxx)
    ODE-->>HC05: SENS ($CX) toggles COUT every 256 tracks (B01000)
    Note over ODE: During wobble (0 < sector < 4500), PicoStation sends SCEx 250 bps 8N2 via GPIO4
    loop Each sector (75 Hz 1x / 150 Hz 2x)
        ODE-->>CPU: PWM DA15 (2.11875/4.2375 MHz) + LRCK (44.14/88.28 kHz)
        ODE-->>CPU: DMA -> PIO0 SM0 -> DA16 (2352 B/sector 24b right-justified), C2PO=GND
        ODE-->>HC05: SCOR=1 pulse on GPIO18 (SQSO rises at start)
        HC05->>ODE: 96 SQCK pulses (GPIO1)
        ODE-->>HC05: 96 bits SubQ LSB-first on SQSO (10B + CRC16)
        HC05->>CPU: DEC_WR/CS to CXD1815Q -> DMA3/IRQ2 (INT1)
    end
```

### 4.2 Synchronous serial commands (`DATA`, `CLOK`, `XLAT`, `$0x..$Ex`) `[CORROBORATED]`
- Sent **LSB-first**, up to **24 bits** per word (or 8b/16b shifted toward the MSB `[23:20]` in the DSP shift register). The final 4 bits immediately select the `SENS` multiplexer before `XLAT` falls.
- **Command families `$0x..$Ex`**
  - `$0x`: Focus control, `$1x`: Tracking/Brake/Sled kick, `$2x`: Tracking/Sled mode (`[19:18] Tracking`, `[17:16] Sled 0=Off,1=On,2=F-Fast,3=R-Fast`).
  - **`$3x` (key difference `PU-8` vs `PU-18`)** — On `PU-8` (`CXA1782BR`), `$30..$3F` sets Balance/Gain `0..7`. On `PU-18` (`CXD2545Q`), `$34` writes Coeff RAM `K00..K4F`, `$35..$38` run Auto-Focus/Tracking Gain & Offset (`AGF/AGT`), `$39xx` reads registers/ADC via `SENS` (`19h,51h`).
  - `$4x`: Auto Sequence (`$40` Cancel, `$44/$45` Fine Search, `$47` Focus-On, `$48/$49` 1-Trk Jump, `$4A/$4B` 10-Trk Jump, `$4C/$4D` 2N-Trk Jump, `$4E/$4F` 1N Move on `CXD2545Q`);
  - `$5x`/`$6x`: Blind/Brake/SledKick timers, `$7xxxx`: 16-bit Track Jump Count (`N` tracks).
  - `$8x`: Mode Spec (`[19] CDROM`, `[18:17] DOUT Mute`, `[15] VCOSEL`, `[14] ASHS`, **`[13] SOCT`**);
  - `$9x`: Function Spec (`[19] DCLV`, **`[18] DSPB` 0=1x / 1=2x**, `[17] ASEQ`, `[16] DPLL`);
  - `$Ax`: Digital DSP audio, `$Bxxxx`: Traverse Monitor (`B01000` → pulse on `COUT` every 256 tracks), `$Cx`: Spindle coefficient, `$Dx/$Ex`: Spindle/CLV (`E0 Stop`, `E6 CLVA`, `E8 Kick`, `EA Brake`, `EC CLVH`, `EE CLVS`, `EF CLVP`).

### 4.3 `SENS` — Sony hardware vs. firmware `PicoStation` (`include/cmd.h`) `[CORROBORATED]`

| Nibble | Hardware `CXD2510Q`/`CXD2545Q` (`ASEQ=0/1`) | Initial value `cmd.h` | Behavior of `src/cmd.cpp` and deviations |
|---|---|---|---|
| `$0X`–`$2X` | `FZC`, `AS`, `TZC` | `1, 1, 1` | Fixed at `1` (HC05 mainly checks with physical servo) |
| `$3X` | `SSTP / AGOK / XAVEBSY ($38) / RegRead ($39xx)` | `1` | Fixed at `1` (`$39xx` of `CXD2545Q` not emulated) |
| **`$4X`** | **`XBUSY` (`0` = busy in AutoSeq, `1` = free)** | **`1`** | **Inverted in `src/`!** `FOCUS_ON` sets `1` for 15 ms then `0` (`resetXBUSY()`). Works if the HC05 waits for a transition or `CLV`, but differs from the Sony data sheet `[CONFIRMED]`. |
| `$5X` | `FOK` (`1` = Focus OK) | `0` | Rises to `1` on `ASEQ FOCUS_ON` (`cmd.cpp:107`) |
| `$6X`–`$9X` | `SEIN` (`$6X`) / `0` (`ASEQ=1`) | `1, 1, 1, 1` | Fixed at `1` |
| `$AX` | `GFS` (`1` = Good Frame Sync) | `0` | `1` at `CLVS/H/P/A`, `0` in `CLV STOP` (enables `SCOR`/SubQ) |
| `$BX` | `COMP` (Traverse counter == target) | `0` | Fixed at `0` |
| `$CX` | `COUT` (Toggles every `N` tracks in `$Bxxxx`) | `0` | Toggles in `moveSled()` every 256 tracks (`drive_mechanics.cpp`) |
| `$EX` | `/OV64` (`0` = EFM > 64T) | `0` | Fixed at `0` |

### 4.4 Buses `SCOR`/`SQCK`/`SQSO`/`SOCT` and `I2S` (`DA15`/`DA16`/`LRCK`) `[CONFIRMED]`
- **`SubQ` (physical frame of 98 bits = 2 sync + 80 + 16, “96 bits” in the data sheets means after sync)** — 10 bytes of control/TOC/MSF (`ctrladdr, tno, point/index, min, sec, frame, zero, pmin/amin, psec/asec, pframe/aframe`) + **2 inverted big-endian CRC-16 bytes** (Q10=MSB, Q11=LSB). Verified parameters (see `docs/controller-chips/*.docx`, audit 2026-12-10): polynomial `0x1021` (IEC 60908 §17.5), `init=0x0000`, `RefIn/RefOut=false` (MSB-first, no reflection), `XorOut=0xFFFF`. The Sony data sheets (`CXD2510Q` §2-2 p.26, `CXD2545Q` §2-2 p.43) confirm the behavior (internal validation, `CRCF`, SQSO order) but **do not specify** the internal CRC register settings. The polynomial comes from IEC 60908 and init/XOR from the psx-spx Sub-Q routine (`adjust_crc_16_ccitt`, len `0x0A`, final bytes `XOR FF/FF`). Vectors checked against our LUT (`disc_image.cpp:410-421`): 10×`0x00` → `0xFFFF`, `00 01 02 03 04 05 06 07 08 09` → `0xDC87`. On 2026-12-10 the **256-entry LUT in v1.2** of the .docx files was compared entry by entry with our `crc16_lut`. **256/256 identical, same formula** `(crc<<8) ^ lut[((crc>>8)^byte)&0xFF]`. This provides a regression check. Our table already matches the reference and needs no import. The 12-byte syndrome is constant at **`0x1D0F`** without reversing the inversion. Undoing the inversion of the two received bytes gives remainder `0x0000` (as IEC requires. Version 1.1 of the .docx corrects §7.1 of v1.0 here). Primary sources checked on 2026-12-10 in the PDFs archived in `docs/controller-chips/` (`CXD2510Q.pdf` §2-2 p.26, `CXD2545Q.pdf` §2-2 p.43 via OCR, IEC 60908 p.39 verbatim: *"A 16-bit CRC on CONTROL, ADR and DATA-Q, MSB is first out. On the disc the parity bits are inverted. The syndrome shall be compared with 0. Polynominal: P(X) = X16 + X12 + X5 + 1"*). In `src/` the default is to send `0xBEEF` (official PM behavior) unless `-DPICOSTATION_SUBQ_CRC=ON` is set. The `RC5` binary always computes the real CRC `[CONFIRMED]`. Rate `75 Hz` at 1x, `150 Hz` at 2x.
  - **Actual SQSO (CXD2510Q/CXD2545Q) ≠ disc** — The DSP validates all 96 bits internally and outputs only the **80 information bits** on SQSO in the original byte order, LSB-first within each byte. The 16 CRC bits are **not** sent on SQSO. Signal `CRCF=1` appears as a high level on `SQSO` immediately after `SCOR` (the HC05 then supplies 80 clocks on `SQCK`). On CRC failure (bad read or LibCrypt), `SQSO` stays low and the previous register value is retained. **Documented difference.** PicoStation state machine `subq` pushes all 96 bits `Q0..Q11` (including CRC bytes). The HC05 takes the 80 information bits and the final 16 are discarded when clearing the FIFO for the next frame (`src/subq.cpp:52-65`). This works with PM but differs at bit level from CXD output. QFP pins (primary data sheets): `CXD2510Q` SQSO=66/SQCK=67, `CXD2545Q` SQSO=77/SQCK=78. SQCK high/low intervals range from 750 ns to 120 µs. An internal 270–400 µs one-shot prevents reloading during reads.
  - **LEVELMETER/PEAK** — SQSO carries `80 bits SubQ + 16 bits peak` (15 bits LSB-first + L/R flag) in the CRC slot. This is branch `crc = peak15` of `disc_image.cpp:401-407` and is intentional.
  - **LibCrypt observations (entire local Redump package parsed on 2026-12-10)** — 233 files `.sbi`, all type 1 records (10 B payload), **7,350 sectors in total**. 227 discs with 32, 5 with 16 (MediEvil family, Europe/France/Germany/Italy/Spain) and 1 with 6 (Net Yaroze (Europe) (Demo)). Minutes **3 (3,678) and 9 (3,672) only**. No invalid BCD, duplicates or EOF/magic anomalies under the exact rules of `loadSbi()` (valid BCD, `ss<60`, `ff<75`). This validates the parser assumptions and limit of 64 (`PS1_NOTAS` D6) against the entire available catalog.
  - **No CRC validation in Sony software (BIOS decompilation, 2026-12-10)** — A search for `crc` in `src/shell/libcd`, `src/kernel`, `src/rom` and `include/` of `psx-bios-decomp-v0.9.2` returned **zero matches**. The CXD performs all validation internally (flag `CRCF` via SQSO level). No console MIPS code recomputes the SubQ CRC. This supports D4. Enabling `PICOSTATION_SUBQ_CRC` can only affect the HC05 (80 bits plus signaling), never a CPU validator. The residual risk is localized and the A/B test remains decisive.
- **`SOCT` (`$8x` bit 13)** — Real hardware sends internal status bits (`PER0..7, C1F, C2F, FOK, GFS, LOCK`). PicoStation sends 17 bits `1` (`0xFFFFFFF` truncated by `x=16`) and uses the transition pattern (`10 -> 255 -> 10`) as a heuristic for `skip_bootsector` (`include/cmd.h`) `[CONFIRMED]`.
- **`I2S` (`DA15`, `DA16`, `LRCK`)** — Configured by `CXD1815Q` (`DRVIF=0x00`). **`48 BCLKs` per stereo frame (`24 BCLKs`/L/R channel), MSB-first, L channel with `LRCK=0`**. PicoStation: `LRCK` `wrap=1535`, `DA15` `wrap=31` (ratio `48:1`). `scramble_data()` packs each 16-bit sample as `(word16 << 8)` (bits `[31:24]=0` + 16 payload bits `[23:8]` — **Sony 24-bit right-justified format**) in 1176 dwords (`2352 bytes`/sector) per DMA-frame `[CONFIRMED]`.

---

## 5. `SCEx` protection, modchip detection and external interfaces (`SIO0`, `SIO1`, `PIO`, `AV`) `[CONFIRMED]`

### 5.1 `SCEx` and modchip detection
- **Wobble / `SCEx`** — 250 bps nominal (`4000 µs/bit`), **inverted 8N2 frame** (idle/stop = `0V`, start = `+3.3/3.5V`, inverted data bits LSB-first), 44 bits = `176 ms`/string (`"SCEA"`, `"SCEE"`, `"SCEI"`). Only in the first sectors (`0 < sector < 4500`, wobble area) `[CONFIRMED]`.
- **Modchip detection (Spyro 3, Dino Crisis, Um Jammer Lammy, etc.)**
  1. Issue `Setloc` outside the boot area (`01:01:01` = sector `4426`), `Setmode(CDDA)` + `Mute` + `Play`.
  2. Run `19h,04h` (`ResetSCExInfo`) → long pause → `19h,05h` (`GetSCExInfo`).
  3. If the count is != 0 (non-stealth modchip injecting outside the lead-in), the game locks `[CONFIRMED]`. This is why PicoStation only injects when `0 < sector < 4500` + `GFS=1` + hysteresis `c_modchipHysteresis = 17` (`~227 ms`).
- **BIOS boot and shell (SCPH-5501 and related decompilations, reviewed 2026-12-10)** — **Three separate checks**. (1) The ROM kernel runs the shell **before** reading `SYSTEM.CNF` (`boot_system`: `run_shell()` → return → parse CNF → `Load`/`Exec`). (2) The shell detects licensed discs via **GetID (Mechacon `0x1A`)**. `cdp_check_disc_status` waits for drive status (6 frames, v1.x 600), then for the GetID result with a timeout of `0x2D0` = **720 frames (~12 s)**. Licensed if no error and `!(result[1] & 0x80)`. The region bytes `result[4..7]` (“SCEA/SCEE/SCEI” read by the HC05 from wobble) are only used for the “not PS” screen text (`notps.c`). (3) `disc_check_license` reads the license text in **sector 4** and compares **0x3278 bytes from sector 5** with the intro logo data in RAM (`disc_license_ref` **is** the logo TMD). Always strict in v1.0/v1.x, **absent in v2.0**, later controlled by `shell_strict_license_check` (PSone: strict except for US “A” ROMs. DTL-H1100 replaces the comparison with NOPs in ROM). The modchip detection counter (`19h,04h/05h`) is **not read** during shell/kernel boot. Games read it through libCD at runtime. The SCEx boot window lasts **seconds** (GetID wait). This supports burst plus hysteresis and points to an electrical bit/first-string issue behind intermittent hangs rather than a short window.

### 5.2 Protocol `SIO0` (Controllers and memory cards — `0x1F801040..4F`)
- Synchronous SPI `~250 kHz` (`BR = 0x0088`, base clock `33.8688 MHz`), **LSB-first**, **`CPOL=1, CPHA=1`** (data changes on the falling edge of `SCK`, sampled on the rising edge).
- **Handshake `/ACK` (`DSR`)** — Open-drain with console pull-up. Device pulses `LOW >= 2 µs` (`2..100 µs` after each byte except the last). A known PS1 glitch requires checking `STAT.7=0` before clearing `STAT.9` `[CONFIRMED]`.
- **Addresses** — `0x01` Joypad (`0x42` read, IDs `5A41h` digital, `5A73h` DualShock analog, `5A12h` mouse, `5A23h` neGcon, `5A63h` GunCon with IRQ10, `5A80h` Multitap), `0x81` Memory Card (128 KB = 16 blocks × 64 frames × 128 B, `0x52` Read, `0x57` Write, `0x53` GetID, XOR-checksum, extra delay of ~31,000 cycles on original Sony cards, basis for `FreePSXBoot` and `GameID` in `MemCard Pro`/`PicoMemcard`) `[CONFIRMED]`.
- **`SIO1` (`0x1F801050..5F`)** — Asynchronous 3.5V UART with logic inverted by transistors `Q105`/`Q106` on the PCB (Link Cable `SCPH-1040`).
- **`CN103 PIO` (`0x1F000000` DEV0)** — Parallel 8/16-bit ROM expansion bus (512 KB header + `"Licensed by Sony..."` + `0x1F000080` post-boot hook), used by Action Replay/GameShark, UniROM flash cart, Caetla and **`PSIO`** (via repurposed pins `31=/IRQ2`, `65=/CS5`, `5=SBEN`) `[CONFIRMED]`.
