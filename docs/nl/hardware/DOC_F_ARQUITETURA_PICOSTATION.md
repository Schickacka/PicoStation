[Português (BR)](../../hardware/DOC_F_ARQUITETURA_PICOSTATION.md) · [English](../../en/hardware/DOC_F_ARQUITETURA_PICOSTATION.md) · **Nederlands**

# Document F — Hardware en firmware van PicoStation en elektrische analyse van de RP2040

> Gebaseerd op inspectie van `src/*.cpp`, `src/*.c`, `include/*.h`, `pio/main.pio`, `CMakeLists.txt`, `boards/*.cmake`, `picostation_pico1.elf` / `.elf.map`, `HANDOFF.md`, `releases/RC5/PATCHES.md`, binaire analyse en disassemblage van `releases/RC5/flash/*.bin`, het schema van `paulocode/picostation_pcb.kicad_sch` en de **officiële RP2040-datasheet (paragraaf 5.2.3)**.

---

## 1. Klokopwekking, PLL, PWM, PIO en geheugen op de RP2040 `[BEVESTIGD]`

### 1.1 Systeem-PLL (`271.200 MHz`) en PWM-klokken (`src/main.cpp`, `src/picostation.cpp`)
- **PLL-instellingen (`vcocalc` / `set_sys_clock_khz(271200, true)`)**
  - Interne regelaar ingesteld op **`1.15 V`** (`VREG_VOLTAGE_1_15`) + wachttijd van `100 ms`.
  - Vanuit het Pico-kristal `12.000 MHz`: `REFDIV=1, FBDIV=113 → VCO = 1356.0 MHz`, `PD1=5, PD2=1 → clk_sys = clk_peri = 271.2000 MHz` `[BEVESTIGD]`.
- **PWM-uitgangen op `src/picostation.cpp:58-83, 389-419` (allemaal gehele delers, geen fractionele PWM-jitter)**

| Signaal (`Pin`) | GPIO (`pico1`/`plus`) | `wrap` | `clkdiv` | `level` | `invert` | Opgewekte frequentie (nominaal PS1) | Statische afwijking | Functie |
|---|---|---|---|---|---|---|---|---|
| **`CLK`** (`pwmMainClock`) | `21` / `21` | `1` (periode 2) | `2` | `1` (50%) | `false` | **`67.800000 MHz`** (`67.7376 MHz`) | **`+0.09212%`** (`+921.2 ppm`) | Hoofdklok (`APLL` / CD Decoder / CPU als `X101` verwijderd is) |
| **`DA15` (`BCLK`) 1x** | `15` / `15` | `31` (periode 32) | `4` | `16` (50%) | **`true`** | **`2,118,750 Hz`** (`2,116,800 Hz`) | `+0.0921%` | I²S-bitklok (`48 × LRCK`) |
| **`DA15` (`BCLK`) 2x** | `15` / `15` | `31` (periode 32) | `2` | `16` (50%) | **`true`** | **`4,237,500 Hz`** (`4,233,600 Hz`) | `+0.0921%` | I²S-bitklok op `DSPB=1` (`2x`) |
| **`LRCK` 1x** | `17` / `17` | `1535` (periode 1536) | `4` | `768` (50%) | `false` | **`44,140.625 Hz`** (`44,100 Hz`) | `+0.0921%` | Word Select (`75.069 sectoren/s`, `13,321.06 µs/sector`) |
| **`LRCK` 2x** | `17` / `17` | `1535` (periode 1536) | `2` | `768` (50%) | `false` | **`88,281.25 Hz`** (`88,200 Hz`) | `+0.0921%` | Word Select (`150.138 sectoren/s`, `6,660.53 µs/sector`) |
| **`GPIO 3` *(alleen RC5)*** | `3` (ontbreekt in `src/`) | `67` (`PU8`) / `63` (`PU18`) | `1` | `34` / `32` | `false` | `3.9882 MHz` (`PU8`) / `4.2375 MHz` (`PU18`) | `-0.294%` / `+0.092%` | **Klok `OSC1` van `MC68HC05`** (`X302` / `CXD2545Q.68`) |
| **`Si5351` DFO (`I2C0`)** | `12,13` / `8,9` | — | — | — | `8 mA` | `53.203425 MHz` (CLK1) / `53.693175 MHz` (CLK2) | Eigen kristal | PAL/NTSC-klok voor GPU (voorkomt kleurverlies door afwijking `+921 ppm`) |

> **Omschakelen tussen 1x en 2x** — `updatePlaybackSpeed()` (`src/picostation.cpp:411-416`) zet `pwm_set_mask_enabled(0)` kort op nul bij het opnieuw instellen van `DA15`/`LRCK`. Alle slices stoppen in dezelfde cyclus gedurende enkele tientallen nanoseconden en starten daarna synchroon `[BEVESTIGD]`.

### 1.2 Vier toestandsmachines op `pio0` (`30/32` instructies) + `spi1` op 30 MHz `[BEVESTIGD]`
*Correctie. Het project gebruikt **4 toestandsmachines** op `pio0`, **geen 5**. De SD-kaart gebruikt de hardware-interface **`spi1`** in plaats van PIO.*

1. **`pio0 SM 0` (`i2s_data`, 3 instr.)** — `in = DA15 (15)`, `out = DA16 (16)`, **`input_sync_bypass` actief op `DA15`** (nodig bij 4.24 MHz om de vertraging van 2 cycli door de synchronisator te vermijden), `shift_right=false` (MSB-first), `autopull=true (24 bits)`, TX FIFO joined (`8 words`).
2. **`pio0 SM 1` (`mechacon`, 7 instr.)** — `in = CMD_DATA (26)`, `jmp_pin = CMD_CK (27)`, RX FIFO joined (`8 words`), `shift_right=true` (**LSB-first**), activeert **`IRQ 0`** (`PIO0_IRQ_0`) om de 8 bits (`rxf >> 24`). Vereist `GPIO_CMD_CK == GPIO_CMD_DATA + 1`.
3. **`pio0 SM 2` (`soct`, 8 instr.)** — `out = SQSO (19)`, `in = SQCK (1)`. Na het laden van `0xFFFFFFF` volgen **`x = 16` (17 bits `1`)** synchroon met `SQCK`. `push block` geeft dit door aan Core 0.
4. **`pio0 SM 3` (`subq`, 12 instr.)** — `out/set = SQSO (19)`, `in = SQCK (1)`. Haalt 3 dwords op (`96 bits`), begint met `SQSO=1`, schuift **LSB-first** op de flank van `SQCK`, forceert daarna `SQSO=0` en blijft in een lus (`hang`) tot de volgende sector.
5. **DMA + SRAM-cache (`src/i2s.cpp`)** — 1 DMA-kanaal (`DREQ_PIO0_TX0`, `1176 × 32-bit = 4704 B/sector`) met een ringbuffer van **`32 sectoren` (`pioSamples[32][1176] = 150,528 B`)**. Core 1 laadt sectoren van de SD-kaart (`spi1 @ 30 MHz`, `12 mA`, `SLEW_FAST`), berekent ECC/EDC + `scramble_data()` en wacht op de flank `LRCK 1→0→1` voordat elke sector wordt klaargezet `[BEVESTIGD]`.

### 1.3 Taakverdeling tussen beide kernen en werkelijk geheugengebruik (`picostation_pico1.elf`) `[BEVESTIGD]`
- **Core 0** — GPIO IRQ’s (`RESET` open-drain 300ms + korte/lange reset, `DOOR` debounce 50ms, `XLAT` dalende flank), `PIO0_IRQ_0` (`mechacon`), `moveSled` (tick `29 µs`), `send_subq` via alarm (`<= 3333 µs`), `resetXBUSY` via alarm (`15 ms`), `LMTSW`, omschakelen van 1x/2x PWM en legen van `SOCT`.
- **Core 1** — SD/FatFs lezen via `spi1`, sectoren opbouwen, menu (`DirectoryListing`), DMA I²S-loop (`6.66 ms/sector` maximale marge bij 2x!) en **`ModChip::sendLicenseString`** (250 bps niet-blokkerend).
- **Gecontroleerd gebruik (`arm-none-eabi-size` / `.elf.map` voor `tools/build-src/picostation_pico1.elf`)**
  - Flash: **`320,908 B`** (`~313.4 KB`).
  - Hoofd-SRAM (`256 KB` op `0x20000000`): **`213,596 B` (`81.48%`)** — `.ram_vector_table = 192 B`, `.data = 42,436 B` (**`41,008 B` / 126 functies `__time_critical_func` naar SRAM gekopieerd** om vertraging door de XIP-cache tijdens DMA/IRQ te voorkomen), `.bss = 170,964 B` (inclusief `150,528 B` van `pioSamples`) en `.heap = 2,048 B`. Vrije ruimte **`48,548 B` (~47.4 KB)** plus de 4 KB gereserveerd voor `scratch_x`/`scratch_y` (stacks van kern 1 en 0).

---

## 2. Verklaring van de twee bytes `PU-8` vs `PU-18` en de `_OC` varianten van RC5 `[BEVESTIGD]`

Disassemblage en onderzoek van de geheugenindeling van de officiële binaries in `releases/RC5/flash/` verklaren de bytes uit `releases/RC5/PATCHES.md`.

1. **Het verschil van precies twee bytes tussen `picostation_PU8.bin` en `picostation_PU18.bin` (`0x3CB04..0x3CB23`)**
   - Deze horen bij de `PWMSettings` struct voor **`GPIO 3`** (aanwezig in de gesloten RC5 maar **afwezig in snapshot `src/`**, waar `GPIO 3` vrij is op `pico1` of dient als `EXP_BUTTON0` op `plus_pico1`).
     - **`PU-8` (`0x3CB18 = 0x43 [67]`, `0x3CB22 = 0x22 [34]`)** — $271.2\text{ MHz} / 68 = \mathbf{3.988235\text{ MHz}}$ (duty 50%), vervangt kristal `X302 = 4.000 MHz` dat de klok levert aan **`MC68HC05` (`IC304`)** (`-0.294%`).
     - **`PU-18` (`0x3CB18 = 0x3F [63]`, `0x3CB22 = 0x20 [32]`)** — $271.2\text{ MHz} / 64 = \mathbf{4.237500\text{ MHz}}$ (duty 50%), vervangt signaal `FSOF = 4.2336 MHz` van losgemaakte pin **`IC701.68`** (`+0.0921%`) voor `IC304.14` (`OSC1`).
   - **DRINGENDE waarschuwing bij het compileren van `src/`** — **`src/` configureert GEEN PWM op `GPIO 3`**. Als het moederbord (`PU-8` of `PU-18`) is bedraad voor `RC5` (met `X302` verwijderd op `PU-8` of `IC701.68` losgemaakt op `PU-18`), **verliest de Mechacon `IC304` zijn kloksignaal zodra je een UF2 flasht die is gebouwd uit `src/`!** Bij klassieke `xStation` of standaard `src/` installaties moeten `X302` en `IC701.68` intact blijven, tenzij er ondersteuning voor `GPIO 3` komt in `src/`.

2. **Analyse van routine `_OC` (`PU8_OC.bin` / `PU18_OC.bin`, `0x35CF8..0x35D94`)**
   - Deze routine **overklokt de Mechacon `IC304` dynamisch en past `UART1` voor `SCEx`** evenredig aan om reacties en zoekacties van de HC05 te versnellen.
     - **`PU8_OC`:** normaal → `wrap=65` (`4.109 MHz`), `uart1=257 bps` (begrensd door PL011 op `258.64 bps`), `c_MaxTrackMoveTime=29`. OC-modus → `wrap=41` (**`271.2/42 = 6.4571 MHz` = `+61.4%`** op HC05!), `level=21`, **`uart1=404 bps`** (`0xCA << 1`, evenredig met `6.457/4.000 × 250 = 403.6 bps`, zonder verzadiging van `IBRD`!), `c_MaxTrackMoveTime=15`.
     - **`PU18_OC`:** normaal → `wrap=63` (`4.2375 MHz`), `uart1=250 bps` (`258.64 bps`), `c_MaxTrackMoveTime=29`. OC-modus → `wrap=35` (**`271.2/36 = 7.5333 MHz` = `+77.9%`** op HC05!), `level=18`, **`uart1=444 bps`** (`0xDE << 1`, evenredig met `7.533/4.234 × 250 = 444.9 bps`), `c_MaxTrackMoveTime=15`.
   - *Vergelijking met `HANDOFF.md`.* `HANDOFF.md` omschreef de testopstelling als `"PU-8, overclock (oscilador removido) e BIOS japonesa (SCEI)"` (PU-8, overgeklokt, oscillator verwijderd, Japans SCEI-BIOS). Dit sloeg waarschijnlijk op het overklokken van de CPU en het verwijderen van `X101`/`X302`. Disassemblage bevestigt dat de RC5-binaries `*_OC` specifiek de **Mechacon-klok op `GPIO 3`** verhogen en de volgende instellingen aanpassen `UART1` + `c_MaxTrackMoveTime=15` `[BEVESTIGD]`.

---

## 3. Elektrische analyse van RP2040 (`3.3 V`) vs. PS1-bussen (`3.48–3.54 V`, `5.0 V`, `7.92 V`) `[ONDERBOUWD]`

### 3.1 Compatibiliteit van logische niveaus en absolute grenzen (RP2040-datasheet, paragraaf 5.2.3)
- `IOVDD` nominaal `3.30 V` (absoluut maximum **`3.63 V`**). `VSYS` (via `RT6150`) accepteert `1.8 V..5.5 V`.
- **`V_PIN` absoluut maximum op digitale pinnen** — **`IOVDD + 0.5 V`** (**`3.80 V`** bij `IOVDD = 3.30 V`, **slechts `0.50 V` bij `IOVDD = 0 V`!**).
- **Waarschuwing** — De GPIO-pads van de RP2040 **zijn NIET bestand tegen 5 V**. De interne ESD-diodes geleiden direct naar `IOVDD` boven `IOVDD + 0.5 V` (`FT` beschermt alleen tegen kleine stromen of tot `3.63 V` onder specifieke omstandigheden bij uitgeschakelde voeding).
- Drempels bij `3.3 V`: `VIH >= 2.0 V`, `VIL <= 0.8 V`, `VOH >= 2.62 V`, `VOL <= 0.5 V` ↔ PS1-CMOS op `3.5 V` (`VIH ~ 2.45 V`, `VIL ~ 1.05 V`) biedt een ruime logische marge (~`0.85 V` bij hoog niveau in open circuit).

### 3.2 Elektrische risico’s op de werkbank (`PU-8` & `PU-18`)
1. **`+3.5V EVER` op `PU-8` (`CN602.5 = 3.54 V` altijd onder spanning) & *terugvoeding* [`HOOG RISICO`]**
   - Zolang het netsnoer van de `PU-8` in het stopcontact zit, ook met de schakelaar uit, blijft `CN602.5` op `3.54 V`. Bij het opstarten ontstaat een overgangsverschijnsel tussen de PS1-lijn `+3.5V` en het Pico-circuit `7805 → 1N5819 → RT6150 (3.3V)`.
   - Een **USB-aansluiting op de Pico** zonder diode **`D1 (1N5819)`** of met een gedeeltelijk gevoede `PS1` kan de PS1 via de GPIO-pinnen voeden (`RESET`, `DOOR`, `XLAT`, `SQCK`)! **Trek altijd eerst de netstekker uit het stopcontact voordat je werkt aan of USB aansluit op de `PU-8`.**
2. **Pin `33` van `CXD2510Q` (`VDD 5V` op `PU-8`) [`HOOG RISICO` bij kortsluiting of een vastzittende pin]**
   - `psx-spx` vermeldt expliciet `IC309.33 = VDD 5V` op `PU-8` (`CXD2510Q`). Bij een onvoldoende geïsoleerd signaal of een TTL/CMOS-oscillator van `5 V` bij `X101`/`APLL`, beschadigt `5.0 V` op een RP2040-pin de GPIO/IOVDD onherstelbaar. Meet met een multimeter de maximale gelijkspanning op `XLAT`, `CMD_DATA`, `CMD_CK`, `SQCK`, `DOOR`, `RESET` en punt `APLL` (`DOC_G`).
3. **`SCEX_DATA` (`GPIO 4`) push-pull vs. oorspronkelijke comparator (`IC702`/`IC703`/`IC706 uPC5023GR-118`) [`MATIG RISICO`]**
   - **Stand van zaken (2026-12-10)** — Per bord via `CMakeLists.txt`. PU-18 **altijd open-drain/Hi-Z** (gate IC706, geïnverteerde woorden in `src/modchip.cpp` `encodeScexChar`, programma `scex_tx_od` met interne pull-up) en PU-8 **altijd push-pull** (op-amp IC702, bevestigd bij 100% van de starts). De eerdere beschrijving met overal push-pull is achterhaald. De veilige standaard voor open drain op PU-18 moet nog op hardware worden bevestigd met 10 koude starts. Referentie voor de schakeling: `PSNee`/`Old Crow` (open-collector met pull-up/serieweerstand `>= 470 Ω..1 kΩ`).
4. **Signaalintegriteit bij losse bedrading (`67.8 MHz CLK`, `30 MHz SD_SCK`)**
   - Lange draden (> 10–15 cm) zonder massavlak als retourpad veroorzaken inductief *natrillen* (`> 3.8 V` op de Pico of een `CRC` leesfout op SD bij `30 MHz`). Aanbevolen dempweerstanden in serie (`22–47 Ω` op `CLK`/`DA15`/`DA16`/`LRCK`/`SD_SCK`, en `100–470 Ω` op de `3.5 V`-ingangen van de PS1).

---

## 4. Correcties uit fase 1 en planning voor `PicoStation-main` `[BEVESTIGD]`

- **Correcties uit fase 1, gecontroleerd en gecompileerd met 0 waarschuwingen (`HANDOFF.md` / `docs/source-changes.patch`)**
  1. Zoneberekening na begrenzing (`cur_zone = 15` klopt bij `c_sectorMax = 333000`, herstelt een afwijking van één stap bij terugzoeken in spellen als *Resident Evil*).
  2. Flag `-DPICOSTATION_SUBQ_CRC=ON` (werkelijke CRC-16/CCITT voor de 12 SubQ-bytes in plaats van `0xBEEF`, parameters `poly=0x1021/init=0/xorout=0xFFFF` getoetst aan IEC 60908, psx-spx en testvectoren op 2026-12-10. Blijft OFF tot de A/B-test op hardware, zie DOC_D §4.4 en PS1_NOTAS D4).
  3. Nauwkeurige bit-banging van `SCEx` op **`250.0 bps` `8N2` geïnverteerd** (`-DPICOSTATION_SCEX_REGION=2` voor `SCEI`, hysterese `17`), verhelpt de `+3.456%` afwijking van UART1 in RC5.
  4. Beveiliging tegen UART0-conflicten in `CMakeLists.txt` (`PICO_DEFAULT_UART_TX/RX = 0/1` conflicteert met `XLAT=0`/`SQCK=1` als `DEBUG_LOGGING_ENABLED=1`).
- **Aanbevolen technische planning voor deze werkruimte**
  1. **Direct (vóór tests op `PU-8 OC/SCEI`)** — Meet de spanningen volgens `DOC_G`. Controleer of `X302` aanwezig is of dat de `GPIO 3` PWM van `4.000 MHz` uit RC5 moet worden overgezet naar `src/`. Controleer `APLL`/`X101` en `IC309` op 3.5V vs 5V. Maak open drain optioneel voor `SCEX_DATA`. Pas `initHW()` in `picostation.cpp` aan voor controle op `!= NOT_USED (31)` vóór het initialiseren van `I2C0`.
  2. **Middellange termijn (port en stabiliteit `PU-18`)** — Controleer de polariteit van `XBUSY` (`$4X` omgekeerd in `cmd.h`). Verwerk eventuele `$39xx` van `vC2` tijdens diagnostiek. Test `Si5351` DFO voor PAL-spellen op `SCPH-5500 SCEI`. Overweeg bij CRC-fouten met lange kabels om `SD_BAUD_RATE` van `30 MHz` naar `20–24 MHz` te verlagen met een serieweerstand.
  3. **Lange termijn** — Voeg ondersteuning toe voor `GameID` (`0x81 / 0x21`) in `SIO0` voor integratie met `MemCard Pro`/`PicoMemcard+`.
