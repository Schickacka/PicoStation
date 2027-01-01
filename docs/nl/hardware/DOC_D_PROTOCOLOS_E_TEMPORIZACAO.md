[Português (BR)](../../hardware/DOC_D_PROTOCOLOS_E_TEMPORIZACAO.md) · [English](../../en/hardware/DOC_D_PROTOCOLOS_E_TEMPORIZACAO.md) · **Nederlands**

# Document D — Logische opbouw, interne bussen en hardwareprotocollen (PS1 / PSone)

> Adressen, registers, cyclustijden en frame-indelingen komen uit `psx-spx.consoledev.net`, `psdevwiki.com/ps1/*`, de datasheets van `CXD2510Q`/`CXD2545Q`/`CXD1815Q` en inspectie van de broncode van `PicoStation-main`.

---

## 1. CPU (`MIPS R3000A` / `CW33300`), geheugenindeling, BIU en DMA `[BEVESTIGD]`

### 1.1 Fysieke indeling, virtuele adresruimten, i-cache, scratchpad en schrijfwachtrij
- **Kern** — MIPS R3051 (`CW33300`, 33.8688 MHz nominaal, 33.9000 MHz met `GPIO_CLK = 67.800 MHz` op PicoStation), 32-bit, little-endian, pijplijn met een *load delay slot* en een *branch delay slot* van elk één instructie `[BEVESTIGD]`.
- **Virtuele segmenten**
  - `KUSEG` (`0x00000000..0x7FFFFFFF`): met cache (`i-Cache` + `write-queue`), zonder TLB (directe 1:1-koppeling met fysiek adres `[28:0]`).
  - `KSEG0` (`0x80000000..0x9FFFFFFF`): spiegel met cache van `0x00000000..0x1FFFFFFF`.
  - `KSEG1` (`0xA0000000..0xBFFFFFFF`): **zonder cache**, omzeilt `i-Cache` en `write-queue` (vereist voor I/O `0xBF80xxxx` of om door DMA gewijzigd geheugen veilig te lezen).
- **Geheugen van de kern en BIU (`FFFE0130h`)**
  - **`i-Cache` (4 KB)** — 256 regels × 4 words (`16 B`/regel), `tag = phys_addr[31:12] | valid[3:0]`. Besturing via `BCC (0xFFFE0130)`: `[0] LOCK`, `[1] INV`, `[2] TAG` (flush samen met `COP0_SR.IsC=1`), `[3] RAM` (activeert scratchpad), `[9:8] IBLKSZ` (`0=2w, 1=4w`), `[11] IS1`, `[13] RDPRI`.
  - **Scratchpad (`0x1F800000..0x1F8003FF`, 1 KB)** — Gebruikt de SRAM van de d-cache als snel RAM zonder wachtcycli (beschikbaar in `KUSEG`/`KSEG0`, afwezig in `KSEG1`). **Niet uitvoerbaar** (een sprong naar dit adres veroorzaakt een busfout) `[BEVESTIGD]`.
  - **Schrijfwachtrij van vier words** — De CPU zet schrijfacties in de wachtrij. De pijplijn kan doorwerken terwijl de bus naar RAM of I/O schrijft, totdat alle vier plaatsen bezet zijn.
- **Geheugencontroller (`0x1F801000..1020`, `1F801060`) `[BEVESTIGD]`**
  - `0x1F801060 DRAM_CTRL`: BIOS-standaardwaarde **`0x0B80`** op `PU-7` / `EARLY-PU-8` (`4× 512Kx8`, pin `43 = /CAS`, pinnen `46..49 = /WE3..0`) en **`0x0B88`** (bit 3 = 1) vanaf `LATE-PU-8` (wijzigt pin `43 = /WE` en `46..49 = /CAS3..0`). **Bit 7** voegt bij opeenvolgende toegangen een wachtcyclus toe en **laat bij een verkeerde instelling het laden van cd-rom op PU-8 vastlopen** `[BEVESTIGD]`.
  - Timing van `SBUS`: `DEV0` PIO (`0x1F801008 = 0x0013243F`, basis `0x1F000000`), `DEV1` (`0x1F80100C = 0x00003022`), `DEV2` BIOS 512KB (`0x1F801010 = 0x0013243F`, `0x1FC00000`), `DEV4` SPU (`0x1F801014 = 0x200931E1` schrijven / `0x220931E1` lezen, 16-bit), **`DEV5` CD-ROM (`0x1F801018 = 0x00020843` / `0x00020943`, 8-bit, `bit 13 = 0` Auto-Inc OFF voor 4 opeenvolgende leesacties op dezelfde byte `RDDATA` in DMA3)**, `DEV8` (`0x1F80101C = 0x00070777`, `0x1F802000`), `COM_DELAY` (`0x1F801020`: recovery/hold/floating/pre-strobe = `0x00031125` / `0x0000132C`).

### 1.2 DMA-controller (7 kanalen, `0x1F801080..10F4`) en arbitrage `[BEVESTIGD]`
- **Kanalen (`D#_MADR`, `D#_BCR`, `D#_CHCR`)**
  - `DMA0` MDECin (`1 clk/w`, `CHCR=0x01000201`); `DMA1` MDECout (`1 clk/w`, `0x01000200`).
  - `DMA2` GPU (`1 clk/w`): SyncMode 1 VRAM blok (`BS <= 10h` op GPU v0, tot `8C0h` op GPU v2). SyncMode 2 **Linked-List** (`0x01000401`, 32-bit header `NPTR[23:0] | WordCount[31:24]`, einde bij `0xFFFFFF`).
  - **`DMA3` CD-ROM** (`0x1F8010Bx`): SyncMode 0 burst (`0x11000000`) of chopped (`0x11400100`). Werkelijke snelheid **`24 clks/word`** in het BIOS of **`40 clks/word`** in de meeste spellen `[BEVESTIGD]`.
  - `DMA4` SPU (`0x1F8010Cx`, `BS <= 10h`, `4 clks/w` theoretisch, `0x01000201` schrijven / `0x01000200` lezen).
  - `DMA5` PIO Expansion (`20 clks/w`), `DMA6` Clear Ordering Table / OTC (`1 clk/w`, `0x11000002`, decrement `-4`).
- **Prioriteit en IRQ’s** — `DPCR (0x1F8010F0)` begint op `0x07654321` (lager cijfer = hogere prioriteit). `DICR (0x1F8010F4)` regelt maskers `[22:16]`, global enable `[23]`, W1C-flags `[30:24]` en **IRQ3** bij overgang `0->1` van `[31]`. DMA benadert RAM in **DRAM Hyper Page Mode** (~17 cycli per 16 words vs ~7 cycli/word op de CPU).

### 1.3 Interrupts (`I_STAT`/`I_MASK`) en timers (`T0..T2`) `[BEVESTIGD]`
- `0x1F801070 I_STAT` (bevestig door `0` naar het bijbehorende bit te schrijven) / `0x1F801074 I_MASK`: `IRQ0 VBLANK`, `IRQ1 GPU`, **`IRQ2 CDROM`**, `IRQ3 DMA`, `IRQ4..6 TMR0..2`, **`IRQ7 Controller/MemCard`**, `IRQ8 SIO`, `IRQ9 SPU`, `IRQ10 Lightgun/PIO`. Alle IRQ’s op de CPU-controller zijn **flankgestuurd**. Software moet `I_STAT` bevestigen voordat ze op de volgende flank wacht.
- Timers `0x1F801100..112F`: `T0` gebruikt `SYSCLK` of `DOTCLK` (`IC103.160`), `T1` gebruikt `SYSCLK` of `HBLANK` (`IC103.159`), `T2` gebruikt `SYSCLK` of `SYSCLK/8`.

---

## 2. GPU, SPU en MDEC, communicatie en interne gegevensstroom `[BEVESTIGD]`

### 2.1 Interface CPU ↔ GPU ↔ VRAM
- Adressen `0x1F801810` (**GP0**: tekencommando’s, texturen laden, VRAM↔CPU overdracht, blitting, DMA2) en `0x1F801814` (**GP1 / GPUSTAT**: reset, FIFO, NTSC/PAL-video, DMA-richting, `GPUREAD` geeft informatie of gelezen VRAM-data terug).
- **VRAM 1 MB** (`1024×512` halfwords) is **niet direct zichtbaar** op de databus van de CPU. De hardware verschilt op de volgende punten.
  - `v0` (`CXD8514Q`, `PU-7` / `EARLY-PU-8`): dual-port VRAM, Gouraud-texturen afgekapt tot 5:5:5, `GP0(02h)` faalt bij `xpos[3:0]==0Fh`, `DMA2` beperkt tot `BS <= 10h` (`FIFO=64 B = 16 words`).
  - `v2` (`CXD8561xQ`/`CXD9500Q`, `LATE-PU-8+`): standaard 32-bits SGRAM, volledige dithering, `X/Y flip` (`GP0(E1h).12-13`), `DMA2` stabiel tot `8C0h`.

### 2.2 Interface CPU / CD-ROM ↔ SPU ↔ Analoge audio
- Adresbereik `0x1F801C00..1DFF` (16-bit bus `SBUS`). Ondersteunt **24 ADPCM-stemmen (BRR-blokken van 16 B)** op `44.1 kHz` en digitale **Schroeder**-galm op `22.05 kHz`.
- **SPU-RAM (512 KB)** — `0x00000..0x003FF` opnamebuffer `CD Audio L`, `0x00400..0x007FF` opname van `CD Audio R`, `0x00800..0x00FFF` stemmen 1 en 3, `0x01000+` samples en galmbuffer `[BEVESTIGD]`.
- Digitale cd-audio komt binnen via de I²S-bus van `CXD1815Q` (`BCKO`, `LRCO`, `DATO` → `IC308 CXD2925Q` pinnen `91..93 BCIA/LRIA/DTIA`, of intern bij `CXD2938Q`/`CXD2941R`). De CPU moet naar de SPU schrijven met **16 bits op even adressen**. De SPU negeert 8-bits schrijfacties op oneven adressen. Met 32 bits is de werking instabiel.

---

## 3. Cd-romsubsysteem CPU ↔ `CXD1815Q` ↔ `HC05` ↔ DSP (`CXD2510Q`/`CXD2545Q`) `[BEVESTIGD]`

### 3.1 Hostregisters (`0x1F801800..1803`, 4 banken) en waargenomen afwijkingen
- `0x1F801800` (`HSTS` lezen / `INDEX[1:0]` schrijven): `[7] BUSYSTS`, `[6] DRQSTS` (data-FIFO gereed), `[5] RSLRRDY` (antwoord-FIFO gereed), `[4] PRMWRDY`, `[3] PRMEMPT`, `[2] ADPBUSY`.
- Bank 0: `1801W=COMMAND`, `1802W=PARAMETER` (**werkelijke FIFO van 16 bytes**), `1803W=HCHPCTL` (`[7] BFRD` geeft toegang tot `RDDATA`, `[6] BFWR`, `[5] SMEN`), `1801R=RESULT` (16B), `1802R=RDDATA` (8/16b, laatste blok herhaalt de laatste byte of opvulling bij doorlezen na `0x800`/`0x924`), `1803R=HINTMSK`.
- Bank 1: `1802W=HINTMSK`, `1803W=HCLRCTL` (`[2:0] CLRINT`, `[4:3] CLRBF`, `[6] CLRPRM`, `[7] CHPRST`), `1803R=HINTSTS` (`INT1`=sector gereed, `INT2`=voltooid, `INT3`=directe bevestiging, `INT4`=einde data/pauze, `INT5`=fout).
- **Belangrijke afwijkingen bij ODE-emulatie**
  1. **Glitch in `HINTSTS` (oudere borden zoals `LATE-PU-8`)** — De bits `0..2` lopen niet synchroon met de CPU-klok. Bij uitlezen kunnen schijnovergangen optreden naar `0→1→3` (~0.1%) of `0→4→5` (~1%). Spellen en BIOS moeten bij polling twee keer lezen `[BEVESTIGD]`.
  2. **Buffer-SRAM (`IC303`, 32 KB = 8 sectorplaatsen)** — De host ziet slechts **2 volledige sectoren (+1 in ontvangst)** (`INT1`) omdat de HC05 losse vlagbits gebruikt zonder FIFO. Zonder uitlezen via `BFRD`, springt de buffer naar de laatste sector en overschrijft hij bij sector 9/17 gegevens zonder overrunvlag `[BEVESTIGD]`.
  3. **Ongeldige commando’s (`1Dh`, `1Fh`, `5xh`)** geven `INT5` terug zonder het legen van de `PARAMETER` FIFO (`CLRPRM` vereist).

### 3.2 Cd-romcommando’s (`01h..1Fh`, `19h,xxh`, Unlock `50h..57h`) & timing in cycli van 33 MHz
- **Hoofdcommando’s** — `01h Nop`, `02h Setloc(m,s,f BCD)`, `03h Play`, `04h/05h Forward/Backward`, `06h ReadN`, `07h MotorOn`, `08h Stop`, `09h Pause`, `0Ah Init`, `0Bh/0Ch Mute/Demute`, `0Dh Setfilter`, `0Eh Setmode` (`[7] Speed 2x`, `[6] XA-ADPCM`, `[5] 2340B sector`, `[4] Ignore`, `[3] XA Filter`, `[2] Report`, `[1] AutoPause`, `[0] CDDA`), `0Fh Getparam`, `10h GetlocL`, `11h GetlocP`, `12h Setsession`, `13h GetTN`, `14h GetTD`, `15h/16h SeekL/SeekP`, `19h Test`, `1Ah GetID`, `1Bh ReadS`, `1Ch Reset`, `1Dh GetQ` (`vC1+`), `1Eh ReadTOC` (`vC1+`), `1Fh VideoCD` (`PU-16`).
- **Belangrijke subcommando’s `19h,xxh`** — `04h/05h` resetten/lezen SCEx-tellers (voor modchipdetectie), `20h` datum/versie HC05, `21h` status van `POS0/DOOR`, `22h..25h` regio- en chipsetteksten. `50h` stuurt een onbewerkt `CX(...)` commando met optionele parameters naar de DSP. `51h` (`vC2+ PU-18`) voert `CX(39xx)` uit met teruglezing. `60h` leest RAM/I/O van de HC05 (`0x000..0x03F` I/O, `0x040..0x23F` RAM). `71h..76h` leest de registers/SRAM van `CXD1815Q`.
- **Unlock Backdoor (`50h..56h`)** — Accepteert de tekenreeksen `"Licensed by" "Sony" "Computer" "Entertainment" <regio>` alleen op niet-Japanse `vC1+` (USA/EUR). Geeft altijd `INT5(11h,40h)` terug. **`58h..5Fh` laten de HC05 vastlopen**.
- **Gemeten tijden (cycli bij 33.8688 MHz, PSone PAL)** — `Nop` gem. `0x0C4E1` (gestopt `0x05CF4`), `Init` gem. `0x13CCE`, `GetID` tweede antwoord `0x04A00`, `Pause` 1x `0x21181C` / 2x `0x10BD93` / gepauzeerd `0x01DF2`. **`Read INT1` 1x** = `451,584` cycli (`0x70800`, 75 Hz = `13,333.3 µs`). **`Read INT1` 2x** = `225,792` cycli (150 Hz = `6,666.7 µs`).

---

## 4. Intern protocol HC05 ↔ DSP/Servo (`DATA`, `CLOK`, `XLAT`, `SENS`, `SCOR`, `SQCK`, `SQSO`)

### 4.1 Opstart- en leesvolgorde tussen CPU, HC05 en PicoStation

```mermaid
sequenceDiagram
    participant CPU as CPU IC103 / CXD1815Q
    participant HC05 as Mechacon IC304 (HC05)
    participant ODE as PicoStation (Emuleert DSP + SubQ + Drive)

    Note over ODE: Core 0 houdt /RES=0 gedurende 300ms, wacht 30ms op CMD_CK=1
    HC05->>ODE: CMD_CK/DATA LSB-first (bijv. $8x ModeSpec, $9x DCLV/2x, $Ex CLV)
    HC05->>ODE: Dalende flank XLAT (commando vastleggen, hoge nibble kiest SENS-mux)
    ODE-->>HC05: SENS pin bijgewerkt (XBUSY/FOK/GFS/COUT)
    Note over HC05,ODE: AutoSeq Focus On ($47) -> PicoStation wacht 15ms -> XBUSY reset, FOK=1
    HC05->>ODE: Seek Sled / Track Jump ($2x/$Bx/$Cx/$7xxxx)
    ODE-->>HC05: SENS ($CX) wisselt COUT om de 256 sporen (B01000)
    Note over ODE: Tijdens wobble (0 < sector < 4500), PicoStation verstuurt SCEx 250 bps 8N2 via GPIO4
    loop Elke sector (75 Hz 1x / 150 Hz 2x)
        ODE-->>CPU: PWM DA15 (2.11875/4.2375 MHz) + LRCK (44.14/88.28 kHz)
        ODE-->>CPU: DMA -> PIO0 SM0 -> DA16 (2352 B/sector 24b right-justified), C2PO=GND
        ODE-->>HC05: SCOR=1-puls op GPIO18 (SQSO stijgt bij aanvang)
        HC05->>ODE: 96 SQCK-pulsen (GPIO1)
        ODE-->>HC05: 96 bits SubQ LSB-first op SQSO (10B + CRC16)
        HC05->>CPU: DEC_WR/CS naar CXD1815Q -> DMA3/IRQ2 (INT1)
    end
```

### 4.2 Synchrone seriële commando’s (`DATA`, `CLOK`, `XLAT`, `$0x..$Ex`) `[ONDERBOUWD]`
- Verzending **LSB-first**, maximaal **24 bits** per woord (of 8b/16b verschoven naar de MSB `[23:20]` in het schuifregister van de DSP). De laatste 4 bits selecteren direct de `SENS` multiplexer, nog voordat `XLAT` laag wordt.
- **Commandogroepen `$0x..$Ex`**
  - `$0x`: Scherpstelling, `$1x`: Tracking/Brake/Sled kick, `$2x`: Tracking/Sled mode (`[19:18] Tracking`, `[17:16] Sled 0=Off,1=On,2=F-Fast,3=R-Fast`).
  - **`$3x` (belangrijk verschil `PU-8` vs `PU-18`)** — Op `PU-8` (`CXA1782BR`), `$30..$3F` regelt Balance/Gain `0..7`. Op `PU-18` (`CXD2545Q`), `$34` schrijft naar Coeff RAM `K00..K4F`, `$35..$38` regelen Auto-Focus/Tracking Gain & Offset (`AGF/AGT`), `$39xx` leest registers/ADC via `SENS` (`19h,51h`).
  - `$4x`: Auto Sequence (`$40` Cancel, `$44/$45` Fine Search, `$47` Focus-On, `$48/$49` 1-Trk Jump, `$4A/$4B` 10-Trk Jump, `$4C/$4D` 2N-Trk Jump, `$4E/$4F` 1N Move op `CXD2545Q`);
  - `$5x`/`$6x`: Blind/Brake/SledKick timers, `$7xxxx`: 16-bit Track Jump Count (`N` sporen).
  - `$8x`: Mode Spec (`[19] CDROM`, `[18:17] DOUT Mute`, `[15] VCOSEL`, `[14] ASHS`, **`[13] SOCT`**);
  - `$9x`: Function Spec (`[19] DCLV`, **`[18] DSPB` 0=1x / 1=2x**, `[17] ASEQ`, `[16] DPLL`);
  - `$Ax`: Digitale DSP-audio, `$Bxxxx`: Traverse Monitor (`B01000` → puls op `COUT` om de 256 sporen), `$Cx`: Spilcoëfficiënt, `$Dx/$Ex`: Spindle/CLV (`E0 Stop`, `E6 CLVA`, `E8 Kick`, `EA Brake`, `EC CLVH`, `EE CLVS`, `EF CLVP`).

### 4.3 `SENS` — Sony-hardware tegenover firmware `PicoStation` (`include/cmd.h`) `[ONDERBOUWD]`

| Nibble | Hardware `CXD2510Q`/`CXD2545Q` (`ASEQ=0/1`) | Beginwaarde `cmd.h` | Gedrag van `src/cmd.cpp` en afwijkingen |
|---|---|---|---|
| `$0X`–`$2X` | `FZC`, `AS`, `TZC` | `1, 1, 1` | Vast op `1` (HC05 controleert dit vooral bij een fysieke servo) |
| `$3X` | `SSTP / AGOK / XAVEBSY ($38) / RegRead ($39xx)` | `1` | Vast op `1` (`$39xx` van `CXD2545Q` niet geëmuleerd) |
| **`$4X`** | **`XBUSY` (`0` = bezig in AutoSeq, `1` = vrij)** | **`1`** | **Omgekeerd in `src/`!** `FOCUS_ON` zet de waarde op `1` gedurende 15 ms en daarna op `0` (`resetXBUSY()`). Werkt als de HC05 wacht op een overgang of `CLV`, maar wijkt af van de Sony-datasheet `[BEVESTIGD]`. |
| `$5X` | `FOK` (`1` = Focus OK) | `0` | Stijgt naar `1` bij `ASEQ FOCUS_ON` (`cmd.cpp:107`) |
| `$6X`–`$9X` | `SEIN` (`$6X`) / `0` (`ASEQ=1`) | `1, 1, 1, 1` | Vast op `1` |
| `$AX` | `GFS` (`1` = Good Frame Sync) | `0` | `1` op `CLVS/H/P/A`, `0` in `CLV STOP` (activeert `SCOR`/SubQ) |
| `$BX` | `COMP` (Traverse counter == target) | `0` | Vast op `0` |
| `$CX` | `COUT` (Wisselt om de `N` sporen in `$Bxxxx`) | `0` | Wisselt in `moveSled()` om de 256 sporen (`drive_mechanics.cpp`) |
| `$EX` | `/OV64` (`0` = EFM > 64T) | `0` | Vast op `0` |

### 4.4 Bussen `SCOR`/`SQCK`/`SQSO`/`SOCT` en `I2S` (`DA15`/`DA16`/`LRCK`) `[BEVESTIGD]`
- **`SubQ` (fysiek frame van 98 bits = 2 sync + 80 + 16, “96 bits” in de datasheets betekent na de synchronisatie)** — 10 bytes voor besturing/TOC/MSF (`ctrladdr, tno, point/index, min, sec, frame, zero, pmin/amin, psec/asec, pframe/aframe`) + **2 geïnverteerde big-endian CRC-16-bytes** (Q10=MSB, Q11=LSB). Gecontroleerde parameters (zie `docs/controller-chips/*.docx`, audit 2026-12-10): polynoom `0x1021` (IEC 60908 §17.5), `init=0x0000`, `RefIn/RefOut=false` (MSB-first, geen reflectie), `XorOut=0xFFFF`. De Sony-datasheets (`CXD2510Q` §2-2 p.26, `CXD2545Q` §2-2 p.43) bevestigen de werking (interne validatie, `CRCF`, volgorde op SQSO) maar **vermelden geen** interne instellingen van het CRC-register. De polynoom komt uit IEC 60908 en init/XOR uit de Sub-Q-routine van psx-spx (`adjust_crc_16_ccitt`, len `0x0A`, laatste bytes `XOR FF/FF`). Vectoren gecontroleerd met onze LUT (`disc_image.cpp:410-421`): 10×`0x00` → `0xFFFF`, `00 01 02 03 04 05 06 07 08 09` → `0xDC87`. Op 2026-12-10 is de **LUT met 256 waarden uit v1.2** van de .docx-bestanden per waarde vergeleken met onze `crc16_lut`. **256/256 identiek, dezelfde formule** `(crc<<8) ^ lut[((crc>>8)^byte)&0xFF]`. Dit dient als regressiecontrole. Onze tabel komt al overeen met de referentie en hoeft niet geïmporteerd te worden. Het syndroom over 12 bytes is steeds **`0x1D0F`** zonder de inversie terug te draaien. Na het terugdraaien van de inversie van de twee ontvangen bytes is de rest `0x0000` (zoals de IEC vereist. Versie 1.1 van het .docx-bestand corrigeert hier §7.1 van v1.0). Primaire bronnen gecontroleerd op 2026-12-10 in de pdf’s in `docs/controller-chips/` (`CXD2510Q.pdf` §2-2 p.26, `CXD2545Q.pdf` §2-2 p.43 via OCR, IEC 60908 p.39 letterlijk: *"A 16-bit CRC on CONTROL, ADR and DATA-Q, MSB is first out. On the disc the parity bits are inverted. The syndrome shall be compared with 0. Polynominal: P(X) = X16 + X12 + X5 + 1"*). In `src/` is de standaardwaarde `0xBEEF` (zoals bij de officiële PM), tenzij `-DPICOSTATION_SUBQ_CRC=ON` is ingesteld. De `RC5` binary berekent altijd de werkelijke CRC `[BEVESTIGD]`. Frequentie `75 Hz` bij 1x, `150 Hz` bij 2x.
  - **Werkelijke SQSO (CXD2510Q/CXD2545Q) ≠ disc** — De DSP controleert alle 96 bits intern en geeft alleen de **80 informatiebits** door via SQSO, in dezelfde bytevolgorde en per byte LSB-first. De 16 CRC-bits gaan **niet** over SQSO. Signaal `CRCF=1` verschijnt als hoog niveau op `SQSO` direct na `SCOR` (de HC05 geeft dan 80 klokpulsen op `SQCK`). Bij een CRC-fout (leesfout of LibCrypt) blijft `SQSO` laag en blijft de vorige registerwaarde behouden. **Gedocumenteerde afwijking.** PicoStation-toestandsmachine `subq` verstuurt alle 96 bits `Q0..Q11` (inclusief CRC-bytes). De HC05 leest de 80 informatiebits. Bij het legen van de FIFO voor het volgende frame vervallen de laatste 16 bits (`src/subq.cpp:52-65`). Dit werkt met PM maar wijkt op bitniveau af van de CXD-uitgang. QFP-pinnen (originele datasheets): `CXD2510Q` SQSO=66/SQCK=67, `CXD2545Q` SQSO=77/SQCK=78. SQCK blijft 750 ns tot 120 µs hoog of laag. Een interne monostabiele schakeling van 270–400 µs voorkomt opnieuw laden tijdens het lezen.
  - **LEVELMETER/PEAK** — SQSO voert `80 bits SubQ + 16 bits peak` (15 bits LSB-first + L/R-vlag) in het CRC-veld. Dit hoort bij tak `crc = peak15` van `disc_image.cpp:401-407` en is geen CRC-fout.
  - **LibCrypt-waarnemingen (volledig lokaal Redump-pakket ingelezen op 2026-12-10)** — 233 bestanden `.sbi`, alle records type 1 (10 B inhoud), **7.350 sectoren in totaal**. 227 discs met 32, 5 met 16 (MediEvil-serie, Europa/Frankrijk/Duitsland/Italië/Spanje) en 1 met 6 (Net Yaroze (Europe) (Demo)). Uitsluitend de minuten **3 (3.678) en 9 (3.672)**. Geen ongeldige BCD, duplicaten of afwijkingen in EOF of magic volgens de exacte criteria van `loadSbi()` (geldige BCD, `ss<60`, `ff<75`). Dit bevestigt de uitgangspunten van de parser en de grens van 64 (`PS1_NOTAS` D6) voor de volledige beschikbare catalogus.
  - **Geen CRC-controle in Sony-software (BIOS-decompilatie, 2026-12-10)** — Zoeken naar `crc` in `src/shell/libcd`, `src/kernel`, `src/rom` en `include/` van `psx-bios-decomp-v0.9.2` leverde **geen treffers** op. De CXD doet alle controles intern (vlag `CRCF` via het niveau van SQSO). De MIPS-code van de console berekent de SubQ-CRC nergens opnieuw. Dit ondersteunt D4. Inschakelen van `PICOSTATION_SUBQ_CRC` kan alleen de HC05 beïnvloeden (80 bits plus signalering). Er is geen CPU-controle. Het restrisico zit dus daar en de A/B-test geeft de doorslag.
- **`SOCT` (`$8x` bit 13)** — De hardware stuurt interne statusbits (`PER0..7, C1F, C2F, FOK, GFS, LOCK`). PicoStation stuurt 17 bits `1` (`0xFFFFFFF` afgekapt door `x=16`) en gebruikt het overgangspatroon (`10 -> 255 -> 10`) als aanwijzing voor `skip_bootsector` (`include/cmd.h`) `[BEVESTIGD]`.
- **`I2S` (`DA15`, `DA16`, `LRCK`)** — Ingesteld door `CXD1815Q` (`DRVIF=0x00`). **`48 BCLKs` per stereoframe (`24 BCLKs`/L/R-kanaal), MSB-first, L-kanaal met `LRCK=0`**. PicoStation: `LRCK` `wrap=1535`, `DA15` `wrap=31` (verhouding `48:1`). `scramble_data()` verpakt elke 16-bits sample als `(word16 << 8)` (bits `[31:24]=0` + 16 databits `[23:8]` — **rechts uitgelijnd 24-bits Sony-formaat**) in 1176 dwords (`2352 bytes`/sector) per DMA-frame `[BEVESTIGD]`.

---

## 5. `SCEx` beveiliging, modchipdetectie en externe interfaces (`SIO0`, `SIO1`, `PIO`, `AV`) `[BEVESTIGD]`

### 5.1 `SCEx` en modchipdetectie
- **Wobble / `SCEx`** — 250 bps nominaal (`4000 µs/bit`), **geïnverteerd 8N2-frame** (rust/stop = `0V`, start = `+3.3/3.5V`, geïnverteerde databits LSB-first), 44 bits = `176 ms`/string (`"SCEA"`, `"SCEE"`, `"SCEI"`). Alleen in de eerste sectoren (`0 < sector < 4500`, wobblezone) `[BEVESTIGD]`.
- **Modchipdetectie (Spyro 3, Dino Crisis, Um Jammer Lammy, etc.)**
  1. Geef `Setloc` buiten het opstartgebied (`01:01:01` = sector `4426`), `Setmode(CDDA)` + `Mute` + `Play`.
  2. Voer uit `19h,04h` (`ResetSCExInfo`) → lange pauze → `19h,05h` (`GetSCExInfo`).
  3. Bij een tellerstand != 0 (modchip zonder stealth die buiten de lead-in injecteert) blokkeert het spel `[BEVESTIGD]`. Daarom injecteert PicoStation alleen bij `0 < sector < 4500` + `GFS=1` + hysterese `c_modchipHysteresis = 17` (`~227 ms`).
- **BIOS-opstartproces en shell (decompilatie van SCPH-5501 en varianten, bekeken op 2026-12-10)** — **Drie afzonderlijke controles**. (1) De ROM-kernel start de shell **vóór** het lezen van `SYSTEM.CNF` (`boot_system`: `run_shell()` → terugkeer → CNF verwerken → `Load`/`Exec`). (2) De shell herkent gelicentieerde discs via **GetID (Mechacon `0x1A`)**. `cdp_check_disc_status` wacht op de status van het loopwerk (6 frames, v1.x 600) en daarna op het resultaat van GetID met een time-out van `0x2D0` = **720 frames (~12 s)**. Gelicentieerd als er geen fout is en `!(result[1] & 0x80)`. De regiobytes `result[4..7]` (“SCEA/SCEE/SCEI” uit de wobble gelezen door de HC05) dienen alleen voor de tekst op het scherm “not PS” (`notps.c`). (3) `disc_check_license` leest de licentietekst in **sector 4** en vergelijkt **0x3278 bytes uit sector 5** met de gegevens van het intrologo in RAM (`disc_license_ref` **is** het TMD van het logo). Altijd strikt in v1.0/v1.x, **afwezig in v2.0**, later geregeld door `shell_strict_license_check` (PSone: strikt behalve bij Amerikaanse “A”-ROM’s. Bij DTL-H1100 staan NOP’s in de ROM op de plaats van de vergelijking). De teller voor modchipdetectie (`19h,04h/05h`) wordt **niet uitgelezen** tijdens het opstarten van shell of kernel. Spellen lezen hem tijdens het spelen via libCD. Het tijdvenster voor SCEx bij de start duurt **seconden** (wachttijd GetID). Dat ondersteunt de keuze voor bursts met hysterese. Incidenteel vastlopen wijst eerder op een elektrisch probleem met een bit of de eerste tekenreeks dan op een te kort tijdvenster.

### 5.2 Protocol `SIO0` (Controllers en memorycards — `0x1F801040..4F`)
- Synchrone SPI `~250 kHz` (`BR = 0x0088`, basisklok `33.8688 MHz`), **LSB-first**, **`CPOL=1, CPHA=1`** (data verandert bij de dalende flank van `SCK`, uitlezing bij de stijgende flank).
- **Handshake `/ACK` (`DSR`)** — Open-drain met pull-up in de console. Het apparaat geeft een puls op `LOW >= 2 µs` (`2..100 µs` na elke byte behalve de laatste). Vanwege een bekende PS1-glitch moet je `STAT.7=0` controleren voordat je `STAT.9` wist `[BEVESTIGD]`.
- **Adressen** — `0x01` Joypad (`0x42` lezen, IDs `5A41h` digitaal, `5A73h` DualShock analoog, `5A12h` muis, `5A23h` neGcon, `5A63h` GunCon met IRQ10, `5A80h` Multitap), `0x81` Memory Card (128 KB = 16 blokken × 64 frames × 128 B, `0x52` Read, `0x57` Write, `0x53` GetID, XOR-checksum, extra vertraging van ~31.000 cycli bij originele Sony-kaarten, basis voor `FreePSXBoot` en `GameID` in `MemCard Pro`/`PicoMemcard`) `[BEVESTIGD]`.
- **`SIO1` (`0x1F801050..5F`)** — Asynchrone 3.5V-UART met logica geïnverteerd door transistors `Q105`/`Q106` op de print (Link Cable `SCPH-1040`).
- **`CN103 PIO` (`0x1F000000` DEV0)** — Parallelle 8/16-bits bus voor ROM-uitbreiding (512 KB header + `"Licensed by Sony..."` + `0x1F000080` post-boot hook), gebruikt door Action Replay/GameShark, UniROM flash cart, Caetla en **`PSIO`** (via hergebruikte pinnen `31=/IRQ2`, `65=/CS5`, `5=SBEN`) `[BEVESTIGD]`.
