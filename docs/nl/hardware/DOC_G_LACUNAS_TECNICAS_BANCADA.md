[Português (BR)](../../hardware/DOC_G_LACUNAS_TECNICAS_BANCADA.md) · [English](../../en/hardware/DOC_G_LACUNAS_TECNICAS_BANCADA.md) · **Nederlands**

# Document G — Open technische vragen (`[ONBEKEND]` / `[AFGELEID]`) & controle op de werkbank (`PU-8 OC/SCEI` & `PU-18`)

> Dit document vermeldt **alle** punten die de primaire documentatie niet bevestigt. Het beschrijft de controles met **multimeter, oscilloscoop of logic analyzer en macrofoto’s** voordat je de PS1 en PicoStation samen inschakelt.

---

## 1. Overzicht van punten met de aanduiding `[ONBEKEND]` en `[AFGELEID]`

| ID | Onderdeel / Revisie | Onbevestigde of tegenstrijdige gegevens | Classificatie | Gevolgen voor PicoStation |
|---|---|---|---|---|
| **G-01** | `PU-8` (`IC309 CXD2510Q`) | `psx-spx` vermeldt `IC309.33 = VDD 5V` en `23/73 = VDDa/VDD`. Volgens de datasheet geldt `VDD - AVDD` max `±0.3V`. Op de print moet nog worden vastgesteld of `IC309.73` en I/O (`XLAT, CMD, SQCK, SENS, SCOR, SQSO`) werken op `3.5V` (zoals `IC304 HC05`) of dat er `5.0V` is gekoppeld bij `IC309`. | `[ONBEKEND]` / `[ONDERBOUWD]` | **Kritiek voor de veiligheid van de RP2040**. RP2040 maximaal `3.80V` ingeschakeld (`IOVDD+0.5V`) en `0.5V` uitgeschakeld. Meet de gelijkspanning voordat je GPIO aansluit! |
| **G-02** | `PU-8 OC` (testconsole) vs. `PU-18` | Ga na welke oscillatoren zijn verwijderd op `PU-8 OC` (`X101 67.737MHz`, `X302 4.000MHz`, of beide) en waar `GPIO 21` (`APLL`) binnenkomt. `src/` **genereert geen** PWM op `GPIO 3` (`3.988/4.238 MHz`) zoals in `RC5`! | `[ONBEKEND]` op de print | **Kritiek voor opstarten**. Als `X302` (`PU-8`) of `IC701.68` (`PU-18`) los of verwijderd is en de gecompileerde firmware geen ondersteuning heeft voor `GPIO 3`, krijgt de `HC05` geen kloksignaal en start hij niet. |
| **G-03** | `EARLY-PU-8`, `LATE-PU-8`, `PU-18` | Aanduidingen `Rnnn` en exacte waarden van de verwijderde weerstanden. (a) boven `1 weerstand + 1 filter` bij `X101` op `PU-7`/`PU-8`, (b) onder `3 weerstanden` op `PU-7`/`PU-8`, (c) onder `1 weerstand` bij `V67.737 KDS813` op `PU-18`, plus het passieve netwerk op `WFCK`/`APTL`. | `[ONBEKEND]` (waarden/printreferenties), `[AFGELEID]` dat de 3 weerstanden onderop horen bij `DA15/DA16/LRCK` | Breng dit met macrofoto’s en een multimeter in kaart voor 100% reproduceerbare instructies, vooral bij directe bedrading. |
| **G-04** | `PU-8` & `PU-18` | Nummering van testpunten `CLnnn` op `PU-8` en `PU-18` (`psx-spx` beschrijft alleen `CLnnn` voor `PU-23`/`PM-41`, plus `CL316 = IC304.21 TEST1`). Exacte draadaansluitingen van `APLL`, `IO35` (`EARLY-PU-8`), `IO16` (`LATE-PU-8`) en `LIDSW` (`PU-7`). | `[ONBEKEND]` | Detailfoto’s koppelen elke QSB-pad aan de juiste IC-pin op `PU-8` en `PU-18`. |
| **G-05** | `PU-8` (`EARLY`/`LATE`) & `PU-18` | Exact injectiepunt van `SCEX_DATA` (`GPIO 4`). `PU-18` vermeldt `IC706 uPC5023GR-118` (`pin 1 DATA`, `pins 7/10 GATE`), maar op `PU-8` (`IC702 CXA1782BR` / op-amp `082B`/`2903` vs `IC304`) tonen alleen de PNG’s van `PsNee` de pads, zonder legenda met printreferenties. | `[ONBEKEND]` (PU-8 PCB), `[ONDERBOUWD]` (`IC706` PU-18) | Controleer de verbinding van FFC-pin `3` (`J2.3 = GPIO 4`) naar de QSB en beoordeel het risico op een push-pullconflict met `IC706.1`. |
| **G-06** | `EARLY-PU-8` vs `LATE-PU-8` | Montagezijde (boven/onder) van `IC702 CXA1782BR` en volledige pinbezetting van `IC304 80p MC68HC05L16` (afgeleid uit `PortX.BitY` zonder Sony-schema voor `PU-7`/`EARLY-PU-8`). | `[AFGELEID]` (`IC304` 80p), `[ONBEKEND]` zijde van `IC702` | Alleen van belang voor `EARLY-PU-8 (-11..-13)`. |
| **G-07** | Onvolledige componentgegevens in `psx-spx` | Geen volledige pinbezetting voor `CXD2922Q/BQ` (100p), `CXD2516Q` (100p), `CXD1817R` (144p, alleen pin `49 SCOR`), `BA6398FP`/`BA6397FP`/`BA6392FP`/`BA5977FP`, `CXA2550N`, `NEC 424805AL-A60`, `CXA2075M`. Ook ontbreken coëfficiënten `K00..K4F` van `CXD2545Q` en de subrevisie van de video-DAC op `PU-18` (`216:613` vs `216:2922`). | `[ONBEKEND]` | Vermeld om onjuiste claims te voorkomen. Geen belemmering voor `PicoStation` op `PU-8`/`PU-18`. |
| **G-08** | `PU-20` (`1-668-413-xx`) | Tegenstrijdige informatie in `psx-spx` over de kloksignalen op `PU-20` (`X101+X201` vs één kristal + `IC204 CY2081 SL-500`). | `[ONBEKEND]` | `PU-20` is al incompatibel met PicoStation (`CXD1817R`), maar hoort wel in het overzicht. |
| **G-09** | `PicoStation-main` (`docs/TEST-LOG.md`) | Praktijktests op een console na de patches van fase 1 (`PU-8 OC/SCEI` met Japans BIOS en `PU-18`) staan nog open. | Wacht op praktijktest | Controleer het opstarten `NORMAL BOOT`, zoeken aan het einde van de disc (*Resident Evil*), spellen met meerdere tracks, `GetSCExInfo` modchipdetectie en discwissels (`DOOR`). |

---

## 2. Metingen vóór het aansluiten en inschakelen van het systeem

> **GULDEN REGEL VOOR `PU-8`** — De 7-polige voeding houdt **`+3.5V EVER` (`3.54 V`) op `CN602.5` onder spanning zolang de stekker in het stopcontact zit** `[BEVESTIGD]`. **Trek de netstekker uit het stopcontact** voordat je soldeert, verbindingen doormeet of USB op de Pico aansluit!

### Fase A — Spanningsloos controleren (multimeter op doorgang `Beep` en weerstand `Ω`, netstekker los)
1. **Bepaal de exacte revisie.** Lees `1-658-467-XX` (`PU-8`: `-11..-13` = Early 80p HC05 + 2×VRAM, `-21..-42` = Late 52p HC05 + SGRAM) of `1-664-537-XX` (`PU-18`: `-11,-21,-52,-62` 4×RAM vs `-31,-41,-72,-82` 1×RAM). Controleer of `X101` en `X302` (`4.000 MHz` op `PU-8`) nog aanwezig zijn.
2. **Controleer de isolatie van losgemaakte pinnen (`OL` / open verbinding naar de pad en aangrenzende pinnen).**
   - `PU-8` (`IC309 CXD2510Q`): pinnen **`44, 63, 66, 69`** — weerstand `> MΩ` tussen elke losgemaakte pin en de bijbehorende pad, geen kortsluiting tussen naastliggende pinnen. Controleer ook op een open verbinding op de plaats van de verwijderde **3 weerstanden onderop** (`DA15, DA16, LRCK`) en de **weerstand en het filter bovenop** (`X101/APLL`).
   - `PU-18` (`IC701 CXD2545Q`): pinnen **`45, 46, 47, 56, 74, 77, 78, 80`** los van de pads. Controleer of pin **`68 (FSOF)`** is vastgesoldeerd (eigen klok bij `src/`/`xStation`) of losgemaakt (alleen bij `RC5 GPIO 3`!).
3. **Doorgang over de hele verbinding (`< 2 Ω` tot 20-polige FFC-connector `J2` / Pico).**
   - Controleer alle 20 FFC-pinnen (`DOC_C` paragraaf 2). Let vooral op `J2.1/11/18 = GND`, `J2.2` zonder kortsluiting naar `GND`, `J2.17 = RESET` zonder kortsluiting naar `3.5V`, `J2.3 = SCEX`. Volg het spoor naar het IC (op-amp/HC05 op `PU-8`, `IC706.1` op `PU-18`), en volg `J2.12 = APLL` naar `IC103.4` / `IC305.80` / pad `X101`.
4. **Test diode `D1 (1N5819)` op `picostation_pcb`.** Meet in de diodestand van uitgang `U1 (7805 pin 3)` naar `J3.39 (VSYS)`. De diode moet geleiden (~`0.2–0.35 V`) alleen in de richting `7805 -> VSYS` en sperren (`OL`) in de richting `VSYS -> 7805`. **Sluit bij ingeschakelde console nooit USB aan zonder eerst `D1` te controleren.**

### Fase B — Gelijkspanningen meten (Pico LOSGEKOPPELD van de print, FFC verwijderd)
1. Zet alleen de PS1-print onder spanning (Pico los) en meet tot op 0.01 V ten opzichte van `GND`.
   - `CN602`: Pin 1 (`+7.69V` PU-8 / `+7.92V` PU-18), Pin 3 (`+3.48V` PU-8 / `+3.53V` PU-18), `AV Multi-Out Pin 3` (`+5.00V`).
   - **Kritiek (`G-01`)** — Meet in rust de gelijkspanning **op de pads** van `XLAT`, `CMD_DATA`, `CMD_CK`, `SQCK`, `DOOR`, `RESET`, `SCEX` (QSB-pad verbonden met `J2.3`) en **`IC309.73` (`PU-8`)**. Komt een lijn boven **`3.60 V`** (bijv. pull-up naar `5.0 V`), **sluit deze dan NIET rechtstreeks aan op de RP2040**. Gebruik een spanningsdeler of niveauomzetter `74LVC`!
   - Meet de spanningsval aan de uitgang van regelaar `U1 (7805)` en `VSYS` op `picostation_pcb` zonder belasting (`~4.6 V` op `VSYS`, `3.30 V` op `3V3`).

### Fase C — Metingen met oscilloscoop of logic analyzer (`Saleae` / `sigrok`)
1. **Kloksignalen (`X101`/`APLL`/`OSC1 HC05`)**
   - Meet de exacte frequentie en Vpp op pin `14` (`OSC1`, 52p) / pin `21` (80p) van **`IC304 MC68HC05`** (`4.000 MHz` op standaard PU-8 vs `4.2336 MHz` op standaard PU-18 vs `GPIO 3 RC5`) en op **`IC103.4 CRYSTALP`** (`67.7376 MHz`, `67.800 MHz` Pico, of frequentie van de overklokmod!) + `IC103.201 SYSCK0`.
2. **Protocol tussen Mechacon en PicoStation**
   - Meet 8 kanalen tegelijk (`>= 10 MS/s`): `XLAT (GP0)`, `CMD_CK (GP27)`, `CMD_DATA (GP26)`, `SENS (GP14)`, `SCOR (GP18)`, `SQCK (GP1)`, `SQSO (GP19)`, `RESET (GP7)`.
   - Controleer (a) `RESET` LOW puls van `300 ms` bij de start, (b) `XLAT` daalt na elke groep van 8/16/24 bits van `CMD_CK`/`CMD_DATA`, (c) HC05 leest `SENS($4X XBUSY)` en ontvangt een overgang na `ASEQ FOCUS_ON ($47)`, (d) `SCOR` pulst op `75 Hz` (`13.32 ms`) / `150 Hz` (`6.66 ms`) gevolgd door `96` klokpulsen `SQCK` + `12` bytes `SubQ`, (e) op `SCEX (GP4)` frames van `250.0 bps` (`4.000 ms/bit`, `8N2` geïnverteerd `"SCEI"`) alleen met `GFS=1` in de lead-in.
3. **I²S-bus en SD-kaart**
   - `DA15` (`2.11875/4.2375 MHz`) en `LRCK` (`44.14/88.28 kHz`) met een **verhouding van precies 48:1**. Controleer op *overshoot/ringing* `< 3.8 V` op de draden.

---

## 3. Aanbevolen macrofoto’s (`PU-8` en `PU-18`)

Leg voor volgende versies de punten met de markering `[ONBEKEND]` vast met de volgende foto’s.
1. Goed belicht **overzicht van beide zijden** met de opdruk `1-658-467-XX` / `1-664-537-XX` en zekeringmarkeringen `PS601..605`.
2. Detailfoto’s van **`IC309` (`CXD2510Q`, `PU-8`)** en **`IC701` (`CXD2545Q`, `PU-18`)** waarop de losgemaakte pinnen van opzij zichtbaar zijn, zodat je kunt zien of er soldeerbruggen naar de pads zijn.
3. Detailfoto van het **gebied rond de oscillatoren (`X101`, `X201`, `X302`) + overklokmod** (beide kanten) waarop je ziet welk kristal, welke weerstand of welk filter is verwijderd en waar de draad van de overklokmod of `APLL` is gesoldeerd.
4. Detailfoto van de **onderkant (`QSB` of fly-wires)** met de vrijgekrabde pads, de plaatsen van de 3 verwijderde weerstanden (`PU-8`) / 1 verwijderde weerstand (`PU-18`) en de omringende opdruk (`Rnnn`, `CLnnn`).
5. Detailfoto van **`IC304` (`MC68HC05`)** en **`IC102` (BIOS `40p`/`32p`)** voor de exacte maskercode (`4246xx` / `SC4309xx` / `SONY 20xx`) en de `SCEx` versterker/comparator (`IC702` / `IC706 uPC5023GR-118`).
