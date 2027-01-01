**Português (BR)** · [English](en/PicoStation-Firmware.md) · [Nederlands](nl/PicoStation-Firmware.md)

# PicoStation — Firmware RP2040

[← Voltar ao Índice da Wiki](README.md) | [README principal](../README.md)

O firmware **PicoStation** transforma um **Raspberry Pi Pico (`RP2040`)** em um emulador de drive óptico (ODE) em tempo real para PlayStation 1 (`PU-8` e `PU-18`), emulando tanto discos de jogos (`.cue`/`.bin`) quanto CDs de áudio virtuais (`.mp3`/`.wav` no **PicoPlayer**).

---

## Arquitetura interna (RP2040 Dual-Core + PIO)

O RP2040 opera a `271.2 MHz` dividindo o trabalho entre os dois núcleos:

- **Core 0 (Tempo real de controle e subcanal):**
  - Recebe e processa os comandos seriais do **Mechacon (`HC05`)** via PIO (`XLAT`, `CMD_CK`, `CMD_DATA`) e responde pelos sinais `SENS` (`GFS`, `FOK`, `COUT`, `XBUSY`, `LMTSW`).
  - Simula a mecânica de deslocamento do sled entre zonas de velocidade angular do CD.
  - Gera o subcanal **SubQ** em tempo real (`SCOR`, `SQCK`, `SQSO`), incluindo Lead-In TOC (`A0`/`A1`/`A2` priorizados para jogos multi-trilha), posição MSF e patches **LibCrypt (`.sbi`)**.
  - Monitora os botões físicos de **Reset** (toque curto = reset do jogo atual; segurar >1 s = volta ao PicoMenu) e **Tampa (`DOOR`)** (troca de disco em jogos multi-CD).
- **Core 1 (Leitura SD, decodificação e streaming I2S):**
  - Mantém o **cache de 32 setores (`CACHED_SECS = 32`)** para jogos PS1, com busca rápida O(1) (`FatFS CLMT` tanto em **FAT32** quanto em arquivos contíguos **exFAT `NoFatChain`**) e cache da última trilha acessada em leitura de setores.
  - Aloca o contexto de montagem de imagens (`DiscImage::load()`) no heap para manter ampla folga na pilha de `4 KB` (`4.096 B`) do Core 1.
  - Gerencia abertura *lazy* de faixas em jogos multi-trilha (ex.: jogos CDDA com dezenas de faixas montam em milissegundos).
  - Injeta a assinatura de região **ModChip (`SCEX`)** por máquina de estado dedicada no **PIO1** (zero jitter mesmo sob carga de SD).
  - Alimenta o barramento **I2S** do PlayStation 1 via **DMA** em sincronia com `LRCK` e `BCLK`.
  - Quando o **PicoPlayer** está ativo, reutiliza os setores ociosos do cache (`~141 KB`) como área temporária fixa (sem fragmentar o heap) e decodifica **MP3 (`libhelix-mp3` em SRAM)** ou **WAV PCM** em tempo real.
  - Disponibiliza telemetria em tempo real ao **PicoMenu** (`EXTENDED_GET_SYSINFO`): versão do firmware, placa-mãe alvo, status de overclock, região SCEX, clock real do RP2040 (MHz), uso real de RAM e Flash, temperatura interna via sensor `ADC4` (°C) e sistema de arquivos/ocupação do cartão microSD (`FAT16`/`FAT32`/`exFAT`), além de persistência atômica de `SD:/config.ini` via `EXTENDED_SAVE_CFG` (`config.tmp` → `f_sync` → `f_rename`).

### Tampa aberta, hot-swap de SD e retry no cold boot

- **Troca de cartão SD com o console ligado:** é possível **abrir a tampa do console e trocar o cartão microSD com o PlayStation 1 ligado**, sem desligar o videogame. Ao detectar a tampa aberta (`Pin::DOOR`), o firmware executa o comando estendido `EXTENDED_SD_REMOUNT`, que encerra com segurança o FatFS/SPI e desmonta o cartão microSD antes da troca (interrompendo também músicas/vídeos do PicoPlayer).
- **Remontagem automática sincronizada ao fechar:** ao fechar a tampa, o RP2040 remonta o cartão SD (até 5 tentativas de `f_mount` com pausas progressivas de 50/80/100/120 ms e `sd_deinit()` entre falhas), recarrega a listagem raiz e só então publica o setor `"LST1"` (`MenuDataKind::LISTING`) para o PicoMenu confirmar a remontagem real — sem espera cega. Se o cartão não estiver presente, o menu exibe a tela limpa `"Nenhum cartão SD."`, oculta e bloqueia o atalho `□ PicoPlayer` e mantém o salvamento em Memory Card.
- **Inicialização SPI reforçada no hot-plug e no cold boot:** `sd_init()` inicializa o barramento em **SPI Mode 0** (`CPOL=0`/`CPHA=0`, alinhado ao padrão SD e ao `boot3`), estabiliza por 2 ms após sair de `sd_deinit()`, configura pulls coerentes (`CS`/`MOSI`/`MISO` em pull-up e `SCK` em pull-down), envia 32 bytes de clock inicial (256 ciclos) com `CS` alto antes do `CMD0` e repete `CMD0` até 8 vezes mantendo os pinos SPI ativos (sem `sd_deinit()` entre tentativas), com 16 bytes dummy e 10 ms entre falhas; no `CMD0`, a espera por MISO pronto é limitada a 64 bytes para não travar após o hot-plug. `acmd41_loop()` e `cmd1_loop()` rejeitam retornos negativos do barramento. `sd_deinit()` mantém os 4 pinos em entrada com pulls coerentes com o Mode 0. `DirectoryListing::init()` e `remount()` tentam `f_mount(&s_fatFS, "", 1)` até 5 vezes com as mesmas pausas progressivas (0 ms extras quando monta na 1ª tentativa); só reportam `SD_MOUNT_FAIL` após esgotar todas as tentativas, mantendo `sd_present = false`.

- **Estabilidade de leitura/escrita SD/SPI (`Release 2.8` / `2.9`):** `sd_spi.c` opera em `24 MHz` com `MAX_RETRIES = 100000`, `GPIO_SLEW_RATE_FAST` / `12 mA` em `SCK`/`MOSI`/`CS`, envia `CMD12` no caminho de erro do `CMD18` (com espera segura de busy pós-STOP), usa timeout por tempo (`500 ms`) no caminho de escrita e `CTRL_SYNC`, e executa uma tentativa automática de reinicialização física do SD em `disk_read()` antes de sinalizar erro. Falhas consecutivas são contabilizadas e o reset do console aciona remontagem automática segura quando o SD estiver ausente ou marcado com erro.
- **Protocolo SDIO `2.9`, pasta `/Dumps/` e heap `> 33 KB` (`Release 2.9`):** oferece transferência segura de arquivos para `SD:/Dumps/BIOS/` e `SD:/Dumps/MemoryCards/` (com criação automática de diretórios e exclusão fixa de `Dumps` na listagem raiz de jogos, junto de `UPDATE` e `PICOPLAYER`). A pilha do Core 1 foi ampliada para `4 KB`, tabelas de *unwind* desnecessárias foram removidas da RAM, os buffers SDIO compartilham de forma segura a área de cache de assets (com exclusão mútua e invalidação limpa) e todas as funções críticas de entrega de setores permanecem 100% em SRAM (`0` veneers para Flash nos loops quentes).
- **Estabilidade de tempo real e Full Boot (`Release 2.9`):** alarme de hardware dedicado `TIMER_IRQ_0` instalado exclusivamente em RAM para geração de SubQ com proteção contra wrap de 71 min (evitando acessos à Flash no Core 0), pulso `SCOR` estável de `5 µs` em RAM, temporização rápida em RAM nas rotinas de `ModChip` e `DriveMechanics`, reinicialização limpa no Full Boot (desabilitando e rearmando IRQs com timeouts finitos, reiniciando a máquina de estado I2S com DMA parada e ajustando os divisores de PWM somente após o quiesce) e fechamento limpo dos arquivos de menu ao montar imagens de disco.

---

## Como escolher entre as 16 variantes `.uf2`

Cada release disponibiliza um arquivo compactado (`PicoStation_Release_2.9_Firmwares.zip`) contendo os **16 arquivos `.uf2`**, organizados em duas pastas (`PU8/` e `PU18/`), além do bootloader SD opcional `bootloaderpicostation.uf2` (licença `0BSD`):

| Parâmetro | Opções | Explicação |
|---|---|---|
| **Placa-mãe** | `PU8` / `PU18` | Escolha conforme a revisão da placa do seu PS1 (`PU-8` ou `PU-18`). |
| **Overclock do Mechacon** | *(padrão)* / `_OC` | Use `_OC` **somente** se você tiver feito a modificação de clock do Mechacon ligada ao `GPIO 3`. Se não instalou esse fio, use a versão **sem `_OC`**. |
| **Região (`SCEX`)** | `SCEA`, `SCEE`, `SCEI`, `Generic` | Deve corresponder à **região da BIOS do seu console**:<br>• `SCEA` = NTSC-U (América)<br>• `SCEE` = PAL (Europa)<br>• `SCEI` = NTSC-J (Japão)<br>• `Generic` = envia todas as regiões (ideal se não souber qual BIOS está instalada). |

> **Por que o firmware subiu para `2.8`:** durante testes em hardware real foram corrigidos bugs críticos que derrubavam o cartão SD durante troca/reprodução de vídeos (ausência de `CMD12` em erro de `CMD18`, estouro da pilha do Core 1 em `DiscImage::load()`, e condição de corrida ao pausar streams na ISR de CD-ROM), além de melhorias de recuperação automática e cache de trilha. Todos foram validados em console real (`PU-8` e `PU-18`).
>
> **Licenças regionais, `SCEx` e estabilidade USB:** a partir da **Release 2.4**, todos os `.uf2` são compilados com `PICO_FLASH_SPI_CLKDIV=4` no `boot2` para inicializar de forma estável mesmo gravados direto via USB em `PU-8` e `PU-18`. A **Release 2.6** também força `SCEx` em modo *open-drain* na `PU-18` e *push-pull* na `PU-8`, além de abortar o *reset* de forma segura caso o Core 1 esteja ocupado no FatFS durante o *quiesce*. A **Release 2.7** acrescenta retry de `f_mount` no cold boot e desmontagem/remontagem segura do SD ao abrir e fechar a tampa (`EXTENDED_SD_REMOUNT`). As variantes `SCEA` e `SCEE` embutem as telas de licença regionais autênticas (`LICENSEA.DAT` / `LICENSEE.DAT`), enquanto `SCEI` e `Generic` utilizam `LICENSEJ.DAT` por compatibilidade com BIOS japonesas.

---

## Como instalar ou atualizar o firmware

### Método 1 — Via USB (`BOOTSEL`)
1. Desligue o PlayStation 1 da tomada.
2. Segure o botão **`BOOTSEL`** do Raspberry Pi Pico e conecte o cabo USB no computador.
3. Solte o botão: aparecerá uma unidade removível chamada **`RPI-RP2`**.
4. Copie o arquivo `.uf2` escolhido (ou o `bootloaderpicostation.uf2` caso queira atualizar futuros firmwares pelo cartão SD) para dentro de **`RPI-RP2`**.
5. O Pico reinicia automaticamente e o firmware já está gravado!

### Método 2 — Entrar em Bootloader pelo próprio PicoMenu
1. Na tela raiz do **PicoMenu**, aperte **`SELECT`** para abrir o hub **Ferramentas**.
2. Selecione **`Atualizador do Sistema (BOOTSEL)`** para colocar o RP2040 em modo **Bootloader (`RPI-RP2`)** sem precisar abrir o console para apertar o botão físico `BOOTSEL` (basta ter acesso ao cabo USB).

### Método 3 — Atualização automática via cartão SD (`SD:/UPDATE/`)
1. Grave o **`bootloaderpicostation.uf2`** (incluso na Release, baseado em `pico-sdcard-bootloader` sob licença `0BSD`) **uma única vez** via USB (`BOOTSEL`).
2. Sempre que sair uma nova versão, copie apenas o arquivo `.uf2` do seu modelo para a pasta **`SD:/UPDATE/`** no cartão microSD e ligue o console.
3. O bootloader valida a imagem, atualiza o firmware em ~2 segundos, apaga o `.uf2` de `UPDATE/` e reinicia direto no PicoMenu.

---

## Recomendações elétricas, soldagem e microSD

- **Cartão microSD:** prefira cartões originais de marca confiável (**SanDisk Ultra/Extreme**, **Samsung EVO/PRO**, **Kingston Canvas**), formatados em **MBR + alinhamento 4 MiB + exFAT (padrão) ou FAT32 (`32 KB` de cluster, ou `64 KB` ≥ 128 GB)** — o botão **Formatar SD** do **PicoManager 2.6.1** faz isso automaticamente.
- **Comprimento dos fios:** mantenha todos os fios os mais curtos possível — especialmente `BCLK`, `LRCK`, `DATA`, sinais SPI do leitor microSD e `GPIO 3` (`MECHACON_CLK`).
- **Bitola:** `28–30 AWG` para linhas de sinal e `24–26 AWG` para alimentação (`3.3V` e `GND`), com aterramento sólido próximo à placa.
- **Módulo microSD:** use leitor passivo de **3.3V direto** (sem regulador 5V→3.3V nem conversor de nível em série).
- **Cuidado crítico com `_OC` (`GPIO 3`):** jamais conecte `GPIO 3` ao pino `14` (`OSC1`) do `IC304` sem antes isolar o sinal de clock original da placa (`IC701.68` na `PU-18` ou cristal `X302` na `PU-8`).

---

## Como compilar do código-fonte

### Requisitos
- `cmake >= 3.24` e `ninja`
- Toolchain `arm-none-eabi-gcc`
- [Raspberry Pi Pico SDK 2.1.1](https://github.com/raspberrypi/pico-sdk)

### Compilação da matriz completa (16 `.uf2`)
Configure o CMake para cada combinação de `PICOSTATION_MAINBOARD` (`PU8`/`PU18`), `PICOSTATION_OVERCLOCK` (`OFF`/`ON`), `PICOSTATION_SCEX_REGION` (`0`..`3`) e `PICOSTATION_MENU_BIN` (`picostation-menu-scea.bin`, `picostation-menu-scee.bin`, `picostation-menu.bin`), ou execute `./tools/build_release_matrix.sh Release_2.9` para gerar os 16 `.uf2` em `releases/Release_2.9/PU8/` e `releases/Release_2.9/PU18/`.

---

Subrevisões PU-18: `docs/PU-18-SUBREVISIONS.md`. Comparativo PU8/PU18: `docs/MOTHERBOARDS-PU8-PU18.md`.

[← Voltar ao Índice da Wiki](README.md) | [Próximo: PicoMenu →](PicoMenu.md)
