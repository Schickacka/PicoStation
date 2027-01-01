**Português (BR)** · [English](en/PROJECT_FEATURES.md) · [Nederlands](nl/PROJECT_FEATURES.md)

# PicoStation — Catálogo Mestre de Recursos Implementados (`PROJECT_FEATURES.md`)

> **Regra de ouro:** Sempre consultar este arquivo antes de propor ou implementar novos recursos, para nunca duplicar ou esquecer nada que já existe no projeto. Atualizar este documento a cada nova funcionalidade concluída.

**Versões atuais:**
- **PicoStation Firmware (RP2040):** `Release 2.9`
- **PicoMenu (PS1 Loader):** `Release 2.8` (Hub Ferramentas completo 4A/4B + Eventos Sazonais + 6 idiomas + Salto `L2`/`R2`)
- **PicoPlayer (Audio + MDEC/STR Video):** `Release 2.4` *(inalterado — SoundScope 24 padrões fiel à BIOS sem tearing + correção de troca de vídeos)*
- **PicoManager (Desktop):** `2.6.1` (Eventos Sazonais `snow=0|1|2`, preservação de `latest=`, exclusão de `Dumps/` e correções na aba Configurações)

---

## 1. Firmware RP2040 (`src/`, `include/`, `pio/`)

### Emulação de Drive Óptico & Hardware PS1
- **Core 0 / Core 1 split:** Core 0 controla reset, velocidade 1×/2×, sled/mechacon, SOCT e SubQ; Core 1 controla I2S DMA (`pio0`), leitura SD (FatFS SPI1) e modchip SCEX (`pio1`).
- **Suporte nativo a `.CUE` / multi-BIN** (via `cueparser`), além de `.ISO`.
- **LibCrypt nativo em hardware (`.sbi` e `.lsd`):** `DiscImage::loadSbi()` (`src/disc_image.cpp`) carrega automaticamente o `.sbi` (Redump) ou `.lsd` ao lado do `.cue`, ordena em memória e faz busca binária `O(log N)` para emular falha de CRC do SubQ (`CRCF=0` no CXD2510Q/CXD2545Q em `src/subq.cpp`). **Zero necessidade de patch PPF destrutivo.** Teto de 64 setores é o do próprio esquema LibCrypt — parse dos 233 `.sbi` do pacote Redump local: máximo de 32 por disco (227 discos), nenhum arquivo acima do cap (`PS1_NOTAS` D6; parâmetros do CRC real do SubQ em `DOC_D` §4.4).
- **Modchip SCEX em hardware (`pio1`, `src/modchip.cpp`) e licenças regionais:** suporta `SCEA` (`LICENSEA.DAT`), `SCEE` (`LICENSEE.DAT`), `SCEI` (`LICENSEJ.DAT`) e `Generic` (`LICENSEJ.DAT`), com temporização escalada automaticamente sob overclock (`_OC`) e suporte a open-drain.
- **Bootsector patching & EDC bypass (`src/disc_image.cpp`, `EXTENDED_SKIP_BOOTSECTOR`, `EXTENDED_SKIP_EDC`):** permite rodar jogos de qualquer região em consoles japoneses (`SCEI`), americanos ou europeus.
- **Overclock dinâmico do Mechacon / RP2040 (`_OC` + `EXTENDED_OVERCLOCK`):** perfis **PU-8 e PU-18** apenas (outras placas são rejeitadas na configuração do CMake), com overclock opcional configurável. Nas variantes `plus` sem pino de clock do Mechacon, a combinação `_OC` é recusada na configuração.
- **Hard Reset controlado pelo RP2040 (`EXTENDED_HARD_RESET`):** pulsa `Pin::RESET` do PS1 para Full Boot limpo.
- **Troca de disco / Multi-Disc:** suportado nativamente pelo PicoStation (incluindo sensor de tampa `Pin::DOOR` e botões de expansão).
- **Estabilidade USB & Bootloader SD (`CMakeLists.txt`, `tools/picostation-sdcard-bootloader-main/bootloaderpicostation.uf2`):** `PICO_FLASH_SPI_CLKDIV=4` no `bs2_default` para boot direto confiável via USB em `PU-8`/`PU-18` mantendo total compatibilidade com atualizações em `SD:/UPDATE/` via `bootloaderpicostation.uf2` (`0BSD`). Persistência via `EXTENDED_SAVE_CFG` (`config.tmp` → `f_sync` → rotação `config.ini→config.bak` → `f_rename`): uma queda de energia não deixa o SD sem nenhum `config.ini` legível. `CACHED_SECS=32` inalterado.
- **Bootloader USB por comando do menu (`PICO_CMD_BOOTLOADER`, arg `0xBEEF`):** entra direto em modo BOOTSEL do RP2040 sem abrir o console.
- **Telemetria do Sistema (`EXTENDED_GET_SYSINFO`, LBA virtual `160` / setor `4810`):** envia ao PicoMenu versão do firmware, placa-mãe alvo, status de overclock, região SCEX, clock real do RP2040 (MHz), **uso real de RAM (estática+heap+stack / 264 KB)** e **armazenamento Flash (binário / 2048 KB)**, temperatura interna do chip via ADC4 (em 0,1 °C), tipo de sistema de arquivos do SD (`FAT16`/`FAT32`/`exFAT`) e uso real em `% (GB usados de GB totais)` (FAT32 via FSInfo, exFAT via Allocation Bitmap).
- **Tampa aberta, hot-swap de SD e retry de cold boot (`EXTENDED_SD_REMOUNT`, `DirectoryListing::init`, `sd_spi.c`):** desmonta FatFS/SPI ao abrir a tampa (`Pin::DOOR`), remonta ao fechar (até 5 tentativas de `f_mount`, 50/80/100/120 ms, handshake `"LST1"`), inicializa em SPI Mode 0 com `CMD0` até 8 vezes e pulls coerentes no `sd_deinit()`.
- **Estabilidade SD/SPI, Pilha do Core 1 & Tempo Real (`Release 2.8` / `2.9`):** `CMD12` no caminho de erro do `CMD18`, clock SPI `24 MHz`, `MAX_RETRIES = 100000`, `GPIO_SLEW_RATE_FAST`/`12MA` em `SCK`/`MOSI`/`CS`, timeout de escrita/`CTRL_SYNC` (`500 ms`), retry físico em `disk_read()`, remontagem segura no reset do console, **pilha de `4 KB` no Core 1**, remoção de tabelas de *unwind*, heap livre `> 33 KB`, protocolo **SDIO `2.9`** para `/Dumps/BIOS` e `/Dumps/MemoryCards` (pasta `Dumps` oculta na raiz), **alarme `TIMER_IRQ_0` dedicado em RAM** para SubQ, pulso `SCOR` estável de `5 µs`, temporização rápida em RAM em `ModChip`/`DriveMechanics`, reinicialização limpa do Full Boot e do barramento I2S (com ordem segura dos PWMs e timeouts finitos) e fechamento limpo dos arquivos de menu ao montar imagens.

### Áudio SD em Tempo Real (`src/pico_audio.cpp`, `third_party/libhelix-mp3/`)
- **Decodificação direta no RP2040 via I2S:** **MP3** (CBR/VBR até 320 kbps via `libhelix-mp3` otimizado em SRAM, hardened contra OOB em SideInfo/CRC e `CLZ` sem UB) e **WAV** (PCM 16-bit 44,1 kHz). **FLAC/OGG Vorbis NÃO são decodificados no Pico** — o PicoManager os converte para MP3/WAV no PC na importação.
- **Arena scratch compartilhada** sobre `pioSamples[2..31]` (`CACHED_SECS = 32`), preservando RAM crítica do RP2040.
- **Catálogo SD `/PicoPlayer/` (`PPA1`):** leitura de metadados (título, artista, álbum, duração, bitrate, sample rate, formato) + capas `.cov` 128×128 8bpp (`PP_ART`).

---

## 2. PicoMenu (`picomenu/src/`)

### Navegação & Boot
- **Navegação de arquivos e subpastas aninhadas** com ordenação, scroll suave de nomes longos (marquee), contador `X de Y` e suporte a `config.ini` + `background.raw` (wallpaper customizado).
- **Capas de jogos assíncronas (`.cov` 128×128 8bpp)** para pastas e arquivos `.cue`.
- **Tradução completa multi-idioma (`pm_lang.c`):** padrão **PT-BR** (`lang=8`), mais EN, DE, ES, FR, IT e NL (`lang=11`).
- **Menu de Opções por jogo (`OVERLAY_OPTIONS`):**
  - **Inicialização Rápida** (Fast Boot — envia GameID `0x21` p/ MemCard PRO / SD2PSX + LoadExec);
  - **Inicialização Normal** (Full Boot — hard reset na BIOS Sony);
  - **Códigos de Trapaça** (Cheat Engine PM com `.cht`, ON/OFF individual ou em lote);
  - **Abrir no PicoPlayer** (monta o `.cue` sem resetar o PS1 e abre o PicoPlayer 2.4 direto no modo Vídeos do Disco);
  - Toggles por sessão: **Overclock**, **Correção EDC** e **Correção Bootsector**.
- **Atalhos da tela principal:**
  - `X`/`O` (`openMask`): abrir pasta ou menu de opções do jogo;
  - `QUADRADO`: abrir **PicoPlayer 2.4** (Músicas do SD) — oculto no rodapé e bloqueado sem cartão SD;
  - `SELECT`: abrir o hub **Ferramentas** (`Gerenciador de Memory Cards`, `Diagnóstico de Controles`, `Informações do Sistema`, `Atualizador do Sistema (BOOTSEL)` e `Créditos`).
- **Hub Ferramentas (`pm_mcman.c`, `pm_padtest.c`, `pm_sysinfo.c`):**
  - **Gerenciador de Memory Cards:** hot-plug automático, cópia multi-bloco realocada, Mover atômico, seleção múltipla com `□`, formatação completa do Bloco 0 (*Broken Sector List* `16..35` + backup `'MC'` `63`), montagem dinâmica por Game ID do SD com opção fixa `Memory Card do PicoStation` (`PICO-00001`), neve e protetor de tela.
  - **Diagnóstico de Controles:** estabilizado no `SIO0` para controles originais Sony e adaptadores BT, leitura digital/analógica (mín./máx., drift), troca Digital/Analógico, vibração independente em ambos os motores, neve e protetor de tela.
  - **Informações do Sistema:** lê e exibe em tempo real **Versão/Data/Modelo/CRC32 da BIOS do PS1**, região e modo de vídeo (`NTSC 60Hz`/`PAL 50Hz`), **revisão da GPU (`GPUv0`/`GPUv2`)**, **data/versão do Mechacon HC05**, RAM/VRAM + toda a telemetria do RP2040 (placa, overclock, SCEX, clock MHz, temperatura °C e uso do SD). Retorna com `○`.
  - **Atualizador do Sistema (BOOTSEL):** entra em modo bootloader USB (`RPI-RP2`).
  - **Créditos:** créditos e licenças (retorna com `○`).
- **Auditoria BIOS (`PicoMenu 2.7` / `2.8`):** Fast Boot e Full Boot aguardam `CDROM_CMD_STOP` (`INT3` + `INT2` antes de `PICO_EXT_HARD_RESET`), limpam IRQs CD-ROM, silenciam SPU e zeram timers (incluindo fallback de soft reset), e a lista de exceções de overclock verifica o caminho real do jogo; ISO9660 root dir multi-setor (até 16) e `SYSTEM.CNF` case-insensitive; `_heapLimit = 0x801F4000` (48 KB de proteção de pilha).
- **Tela de Configurações (`pm_settings.c`, `△` na tela principal, `OVERLAY_SETTINGS`):** layout alinhado `config | valor`; navegação padronizada pelos valores com o direcional `←/→` e setas indicadoras na cor do tema; Tema (`PlayStation`, `PSone` com grade bloqueada cinza e pulso de cursor contrastado, `Midnight/OLED`, `Personalizado`), Tema PicoPlayer (`PlayStation`, `PSone`), **Eventos sazonais** (`Desligado` / `Natal` / `Ano Novo`, `snow=0|1|2`, promoção única via `latest=2.9`), Estilo da lista `0/1`, **Wallpaper (só se `SD:/background.raw` existir)**, Protetor de Tela `0/30/60/120/300`, Autoinício `0/3/5/10`, Confirmar/Voltar `X/O`↔`O/X`, padrões globais (`opt_overclock` oculto sem `_OC` / `opt_edc` / `opt_bootsector`), Onde salvar (`SD (config.ini)` padrão boot rápido / `Memory Card (Slot 1)` com fallback automático sem SD).
- **Tampa aberta + hot-swap de SD com o console ligado (`main.c`, `pm_settings.c`):** permite **abrir a tampa do console e trocar o cartão microSD com o PlayStation 1 ligado**; o modal aguarda o handshake sincronizado da listagem `"LST1"` publicada pelo firmware (com retry de `EXTENDED_SD_REMOUNT` na metade do timeout de 2500 ms e aborto seguro em INT5/timeout), remonta o SD ao fechar, exibe a tela limpa `"Nenhum cartão SD."` sem cartão, oculta e bloqueia o atalho `□ PicoPlayer` sem SD, bloqueia o salvamento em `.ini` (travando `Onde salvar` em `Memory Card (Slot 1)` e exibindo erro real em vez de sucesso) e sincroniza telemetria/wallpaper após a remontagem.
- **Save no Memory Card (Slot 1, `pm_memcard.c`):** 1 bloco 8 KB PS1 `SC`, ícone Raspberry 16×16 colorido, título completo `Configurações do PicoStation`, Serial/Game ID `BIPICO-00001`, compatível com PSXMemCard / SD2PSX / MemCard PRO / OWMC, retry no cold-boot sem SD; gravação atômica de `config.ini` via `EXTENDED_SAVE_CFG`.
- **Correções visuais:** título de **Informações do Sistema** em branco legível no tema `PSone`, wallpaper com desenho opaco e flush da faixa direita de textura, e neve sem rastros sobre wallpaper.
- **Protetor de Tela Anti-Burn-in (DVD Bounce):** após inatividade configurável no `config.ini` (`screensaver=60`, padrão **60 segundos**, configurável via PicoManager; `0` = desligado), escurece para preto puro (`RGB 0,0,0`) e anima o **logo oficial colorido do PlayStation** (cores originais intactas!) quicando com direção aleatorizada nas bordas da tela estilo DVD. Qualquer botão acorda instantaneamente o menu.

---

## 3. PicoPlayer 2.4 (`picomenu/src/picoplayer/`)

### Modo Músicas & SoundScope (`320×240p`/`320×256p`)
- **Visual PlayStation/PSone (640×480i)** com lista de faixas numerada (cor da bolinha por slot, “>” tocando), grade, capa do álbum, barra de progresso verde, VU horizontal E/D (oculto no vídeo), Repeat (Off/One/All), Shuffle, Program e controles de transporte.
- **SoundScope 24 padrões (fiel à BIOS, `PicoPlayer 2.4`):** double-buffer estritamente disjunto em `320×240p` NTSC / `320×256p` PAL (`(0,0)` e `(320,0)`), `GP0(02h)` FillRect, `GP0(01h)` flush de cache, reset de `GP0(E2h)`/`GP0(E6h)`, feedback fatiado sem UV wrap, espera de borda fresca VBlank (zero tearing em 12 e 24 mantendo 60 fps), captura SPU alinhada com timeout seguro, LUT `sin`/`cos` exata e retorno limpo a `640×480i`.
- **Navegador de mídia interno (`TRIÂNGULO` — Mudar Fonte):** permite alternar para os vídeos de um jogo `.cue` do SD diretamente de dentro do PicoPlayer; sem cartão SD, exibe o fallback em PT-BR (`"NENHUM CARTÃO SD."`, `"INSIRA UM CARTÃO SD"`, `"E FECHE A TAMPA"`) com catálogo vazio e nunca lista `"No SD Card"` como pasta clicável.
- **Interrupção segura pela tampa:** abrir a tampa durante música, vídeo (PiP/Tela Cheia) ou protetor de tela encerra a reprodução, desmonta a imagem/cartão com segurança e retorna ao modal de tampa aberta do PicoMenu.

### Modo Vídeos de Jogos (STR/MDEC + Square SMJ + Polyphony IKI + XA-ADPCM + AKAO SPU-ADPCM)
- **Scanner ISO9660 + `.HOG` + `ZMOVIE.STR` + Raw-Disc (`pp_iso_scan.c`):** BFS iterativo com detecção de ciclos (`s_visitedDirs`), leitura de setor inteiro 2340 bytes (zero travamentos em setores Form 2), deduplicação por LBA, suporte a `.STR`, `.FMV`, `.MOV`, `.BS`, `.IKI`, `.MDEC` (incluindo cabeçalho de câmera `+0x28` em títulos com esse layout e vídeos **Polyphony IKI `0x0160/"IS"`** com descompressor LZSS), containers **Eidetic `.HOG`**, **Konami `ZMOVIE.STR`** e **scanner raw-disc com passo primo `2557` e barra de progresso** para discos sem índice ISO (incluindo variantes `0x8001`/`0x8101`, `SMJ\x01` e `STREAM.DAT`), além de estimativa de duração (`| HH:MM:SS | EXT |`).
- **Decodificador MDEC em Hardware (`pp_mdec.c`):**
  - Suporte a **BS v1, v2, v3**, **prefixo `+0x28`**, **Square `SMJ\x01` (2040 B/setor)** e **Polyphony IKI com descompressor GT-ZIP LZSS** (`qscale` + DC de 10 bits individuais por bloco 8×8, alturas não múltiplas de 16 como `640×216 → 640×224`) com VLC/RLE em software + IDCT/YUV→RGB via hardware MDEC DMA0/DMA1 (0 UB) e detecção automática de velocidade **1× / 2×** (briefings a 1× vs vídeos a 30 fps);
  - **Áudio XA-ADPCM** via hardware CD-ROM/SPU **e Áudio Square AKAO SPU-ADPCM 44.1 kHz Estéreo** via streaming por ring-buffer DMA4 + `IRQ_SPU` nas vozes dedicadas 22/23 (`SMN\x01`/`SMR\x01`), com mute imediato em Pause/Stop;
  - **Timer 1.000× exato por hardware VBlank (`g_vblankCounter`)** e **Pause/Resume no frame exato** via `GETLOC_P`;
  - **PiP (16-bit)** dentro do quadro `(111, 161, 238×126)` na UI 640×480i com apresentação sincronizada pós-VBlank (zero flicker na lista de vídeos e zero tearing vertical no PiP);
  - **Tela Cheia (24-bit True Color 320×240p/256p, ou 512×240p 16-bit HDMI-safe para `w > 320` com downscale GPU 640→512 sem corte horizontal para larguras como `640×192` e `640×216`/`640×224`, respeitando altura visível `rawH`)** com double-buffering vertical tear-free em borda fresca de VBlank, mantendo VRAM `x >= 640` intacta;
  - **OSD 24-bit no canto superior esquerdo:** silencioso ao abrir FS já tocando; `▶ NOME.EXT` por 3s ao trocar vídeo ou retomar da pausa; `|| PAUSADO NOME.EXT` em texto dourado ao pausar;
  - **Avanço automático** para o próximo vídeo no EOF e retorno automático ao menu do PicoPlayer ao final da lista;
  - **Diálogo de confirmação com moldura dourada (`DESMONTAR IMAGEM?`)** ao apertar `TRIÂNGULO` em modo vídeo, exibindo o nome do arquivo `.cue`.

---

## 4. PicoManager (`picomanager/`)
- Aplicativo desktop multiplataforma (Python) para organizar o cartão SD: jogos `.cue`/`.bin`, extração de Game ID, download/conversão de capas `.cov`, cheats `.cht`, `config.ini`, wallpapers e catálogo de áudio `/PicoPlayer/`.
- **Release 2.6.1 (Release 2.9):** seletor visual de Eventos Sazonais (`snow=0|1|2`), preservação automática de `latest=` fora do CRC32, exclusão de `Dumps/` nos scanners de jogos/imagens, e correções na aba Configurações (`Onde salvar`, layout `Ocidente`/`Ásia` e sincronia do seletor de Tema); além do utilitário **Formatar SD** (`sd_format.py`) com elevação sob demanda no padrão **MBR + 4 MiB + exFAT (padrão) ou FAT32 32/64 KB**.

---

## 5. Utilitários de Bancada Implementados (Etapas 4A e 4B — `PicoMenu 2.8` / `FW 2.9`)
- Salto alfabético `L2`/`R2` na lista principal do PicoMenu (com badge suave);
- Suíte de calibração/teste de vídeo `240p`/`256p` no hub **Ferramentas** (NTSC/PAL auto + HUD completa);
- Teste de áudio SPU (5 testes independentes) no hub **Ferramentas**;
- Benchmark / diagnóstico CD-ROM ↔ PicoStation (calibrado em HW real) no hub **Ferramentas**;
- BIOS Dumper (`512 KB` → `SD:/Dumps/BIOS/`) e Backup/Restaurar/Apagar Memory Card (`.mcr` ↔ `SD:/Dumps/MemoryCards/`).
