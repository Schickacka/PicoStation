# PicoStation

Emulador de drive óptico (ODE) 100% open-source para **PlayStation 1 (`PU-8` e `PU-18`)** baseado no **Raspberry Pi Pico (`RP2040`)**, acompanhado do **PicoMenu** (menu open-source embarcado com diagnóstico de hardware e protetor de tela), **PicoPlayer** (player nativo de áudio MP3/WAV, vídeos FMV/MDEC em hardware e visualizador SoundScope) e **PicoManager** (gerenciador desktop de cartão SD para Windows, Linux e macOS).

> **Downloads e histórico de versões:** consulte sempre a aba [**Releases**](https://github.com/Schickacka/PicoStation/releases).
> **Documentação completa (Wiki):** acesse o [**Índice da Documentação**](docs/README.md).

---

## Componentes do ecossistema

- **PicoStation (Firmware RP2040):** emula o barramento óptico do PlayStation 1 em tempo real usando os dois núcleos e PIOs do RP2040, com suporte a placas `PU-8` e `PU-18`, Overclock (`_OC`), regiões `SCEA`/`SCEE`/`SCEI`/`Generic`, jogos multi-trilha CDDA, LibCrypt, decodificação de áudio em tempo real, telemetria de hardware/SD, montagem do cartão SD no cold boot com retry e desmontagem/remontagem segura no hot-swap da tampa.
  [Documentação completa do Firmware →](docs/PicoStation-Firmware.md)

- **PicoMenu (Menu embarcado PS1):** interface open-source carregada diretamente no PlayStation 1 para navegar pelas pastas do cartão microSD, exibir capas `.cov`, usar `Fast Boot` ou `Full Boot`, configurar `Overclock` / `EDC` / `Bootsector`, aplicar cheats GameShark (`.cht`), enviar GameID para Memory Cards virtuais (`OpenWirelessMC`, `MemCard PRO`, `SD2PSX`), consultar a tela de **Informações do Sistema** (BIOS/CRC32, GPU, Mechacon e telemetria do RP2040), ativar **protetor de tela anti-burn-in** e abrir o **PicoPlayer** (músicas do SD ou vídeos de uma imagem `.cue`). Inclui detecção de tampa aberta com hot-swap de SD, Configurações com navegação padronizada por direcional `←/→`, bloqueio de salvo em `.ini` sem SD, ocultação/bloqueio do atalho `□ PicoPlayer` sem cartão e save no Memory Card com ícone Raspberry colorido.
  [Documentação completa do PicoMenu →](docs/PicoMenu.md)

- **PicoPlayer (Player de Áudio, Vídeo FMV/MDEC & SoundScope):** player nativo para o PS1 em **`640×480i`** com temas **PlayStation** (escuro PU-20) e **PSone** (claro PM-41), capaz de reproduzir arquivos `.mp3` (CBR/VBR até 320 kbps) e `.wav` diretamente de `SD:/PicoPlayer/` com metadados ID3, capas de álbum e o **SoundScope** com **24 visualizadores gráficos** (`320×240p`), além de reproduzir **vídeos FMV/MDEC em hardware** (STR/BS v1–v3, SMJ, Polyphony IKI com GT-ZIP LZSS, containers `.HOG`, Raw-Disc scanner, áudio XA-ADPCM e AKAO SPU-ADPCM 44.1 kHz Estéreo) em PiP ou Tela Cheia, com interrupção segura ao abrir a tampa do console; no navegador de mídia, a ausência de cartão SD é exibida em PT-BR com orientação para inserir o cartão e fechar a tampa.
  [Documentação completa do PicoPlayer →](docs/PicoPlayer.md)

- **PicoManager (Aplicativo Desktop — Windows, Linux e macOS):** ferramenta gráfica para preparar o cartão microSD no computador — formata o cartão SD no padrão recomendado (**MBR + alinhamento 4 MiB + exFAT [padrão] ou FAT32 32/64 KB**, inclusive acima de 32 GB no Windows com elevação sob demanda e detecção automática de `exfatprogs` no Linux), organiza jogos e converte capas `.cov`, importa e converte músicas (`.flac`, `.wav`, `.mp3`, `.ogg`, `.m4a`, `.opus`) com alta fidelidade LAME (`VBR V0`, `320 kbps CBR` ou `WAV` sem perdas), gera o índice acelerado `index.pp` com deduplicação de capas e edita o `config.ini` (tema, opções padrão de boot, protetor de tela) e papel de parede (`background.raw`).
  [Documentação completa do PicoManager →](docs/PicoManager.md)

---

## Troca de cartão SD com o console ligado (Hot-Swap pela tampa)

Agora é possível **abrir a tampa do CD do PlayStation 1 com o console ligado e trocar o cartão microSD sem precisar desligar o videogame**. O PicoStation trata a tampa como uma troca a quente segura, tanto no PicoMenu quanto no PicoPlayer:

1. Com o console ligado (no PicoMenu ou no PicoPlayer), **abra a tampa do CD**.
2. Aguarde aparecer o **aviso de tampa aberta** na tela — nesse momento o PicoStation já desmontou o cartão SD e o barramento SPI com segurança (se houver música, vídeo ou protetor de tela ativo no PicoPlayer, a reprodução é interrompida com segurança).
3. **Remova o cartão microSD atual e insira o novo cartão.**
4. **Feche a tampa.** O PicoStation remonta o novo cartão automaticamente e recarrega a lista de jogos e as configurações na hora, sem reiniciar o console.

> **Boas práticas:** não remova o cartão SD com a tampa fechada nem durante a gravação de configurações. Se fechar a tampa sem nenhum cartão inserido, o PicoMenu exibe `"Nenhum cartão SD."`, oculta o atalho `□ PicoPlayer` e trava o salvamento em `Memory Card (Slot 1)`.

---

## O que é e de onde veio

O **PicoStation** substitui o leitor de CD original do PlayStation 1 por um **Raspberry Pi Pico**, permitindo carregar jogos (`.cue`/`.bin`) e áudio diretamente de um cartão microSD com velocidade real de drive óptico, mantendo o console fiel ao hardware original.

Este repositório é um fork open-source construído sobre o trabalho de referência da comunidade PS1:
- **Origem:** [paulocode/picostation](https://github.com/paulocode/picostation) (criador original do PicoStation)
- **Base de firmware e menu:** [megavolt85/PicoStation](https://github.com/megavolt85/PicoStation) e [megavolt85/picostation-menu](https://github.com/megavolt85/picostation-menu)
- **Ecossistema open-source:** `ps1-bare-metal` (spicyjpeg), `FatFS`, `cueparser` e `libhelix-mp3`

O objetivo deste fork é manter **100% do código-fonte aberto** (firmware RP2040, menu PS1 em MIPS, player de áudio e utilitário desktop), com foco em estabilidade em hardware real, compatibilidade com jogos multi-trilha CDDA, BIOS de todas as regiões (`SCEA`/`SCEE`/`SCEI`), acessórios modernos (`OpenWirelessMC`, `MemCard PRO`, `SD2PSX`, `BlueRetro`) e suporte a `PU-8` e `PU-18`.

---

## Como funciona

No PlayStation 1, o microcontrolador do drive (**Mechacon / `HC05`**) se comunica com o processador de sinal do CD (**DSP**) através de sinais seriais de comando, subcanal **SubQ** (`SCOR`, `SQCK`, `SQSO`), sensores mecânicos (`LMTSW`, sled/foco) e barramento de dados de áudio/setores **I2S** (`DATA`, `BCLK`, `LRCK`).

O **RP2040** usa seus dois núcleos e as máquinas de estado **PIO** para emular esse barramento em tempo real:
- **Core 0:** responde aos comandos do Mechacon, simula a mecânica do sled, gera o **SubQ** (TOC, posição MSF, LibCrypt) e injeta o sinal de região (**ModChip `SCEX`**).
- **Core 1:** lê setores `.bin`/`.cue` (ou decodifica MP3/WAV no PicoPlayer) diretamente do cartão microSD via **SPI/FatFS**, aplica o *scrambling* CD-ROM e alimenta o barramento **I2S via DMA**.
- **Menu embarcado (`PicoMenu`):** o próprio RP2040 apresenta inicialmente um disco virtual contendo o menu open-source; ao escolher um jogo ou abrir o PicoPlayer, o PicoStation desmonta o menu e monta a imagem selecionada no SD.

---

## Recomendações importantes da comunidade (Hardware & SD)

A estabilidade de qualquer ODE no PS1 depende muito da qualidade da instalação física e do cartão microSD:

### Cartão microSD
- **Use cartões originais de boa procedência** (ex.: SanDisk Ultra/Extreme, Samsung EVO/PRO, Kingston Canvas Select/Go!). Cartões genéricos ou falsificados costumam ter picos altos de latência aleatória, causando travamentos em FMVs, áudio picotado ou falha ao montar jogos multi-trilha.
- **Formato recomendado:** **MBR (DOS) + alinhamento em `4 MiB` + `exFAT` (padrão) ou `FAT32`** com cluster de **`32 KB`** (ou `64 KB` em cartões ≥ 128 GB). O próprio **PicoManager 2.5** traz o botão **Formatar SD** para preparar o cartão automaticamente nesse padrão (em **exFAT** por padrão, com opção **FAT32**).
- **Evite fragmentação excessiva:** ao copiar muitos jogos de uma vez (especialmente jogos com dezenas de `.bin` CDDA), copiar para um cartão recém-formatado melhora o tempo de busca.

### Soldagem, fiação e elétrica (`PU-8` e `PU-18`)
- **Mantenha os fios os mais curtos possível** — especialmente os sinais rápidos de clock/I2S (`BCLK`, `LRCK`, `DATA`), SPI do leitor microSD e `MECHACON_CLK` (`GPIO 3`). Fios longos funcionam como antenas, introduzindo ruído, erros de leitura ou instabilidade de boot.
- **Use fios finos adequados (`28–30 AWG` para sinais e `24–26 AWG` para `3.3V`/`GND`)** e garanta um **bom ponto de `GND`** próximo à placa do PS1 e ao módulo microSD.
- **Leitor de cartão microSD:** prefira módulos passivos de **3.3V direto** (sem regulador 5V→3.3V nem conversor de nível em série, que derrubam tensão e degradam o sinal SPI).
- **Procedimento de bancada (obrigatório):** na **PU-8**, o trilho de standby mantém `~3.54 V` com o cabo AC na tomada mesmo desligado — **desconecte o cabo AC** antes de soldar, medir continuidade ou plugar USB no Pico. Faça ESD básico, confira a orientação do cabo FFC (“lado azul p/ cima” no QSB) **antes** de energizar e meça continuidade→GND nos pinos para descartar curtos.
- **Níveis lógicos (`3,3 V` × `3,5 V`):** o RP2040 **não tolera 5 V** (com o Pico desligado, qualquer GPIO acima de `~0,5 V` o alimenta pelas proteções ESD). USB no Pico com o FFC plugado só é seguro se a placa QSB possuir diodo de proteção (`D1 / 1N5819`); em instalações *fly-wire*, desconecte o console completamente antes de usar o USB.
- **Pinos levantados (evitam contenção e curto):** **PU-8** — levantar os pinos correspondentes do `IC309` (`44, 63, 66, 69`), remover os 3 resistores de série do I2S no verso e o resistor/filtro perto do `X101`. **PU-18** — levantar `IC701` (`45, 46, 47, 56, 74, 77, 78, 80`) e remover o resistor próximo ao oscilador de 67,737 MHz.
- **Placas NÃO suportadas:** **PU-16** (`SCPH-5903`) e **PU-20 em diante** (barramento interno ao `CXD1817R`/`CXD2938Q`).
- **Atenção elétrica obrigatória (`GPIO 3` / Overclock `_OC`):** nunca ligue o pino `GPIO 3` (`MECHACON_CLK`) do RP2040 ao `OSC1` do `IC304` enquanto o sinal original da placa (`IC701.68` na `PU-18` ou cristal `X302` na `PU-8`) ainda estiver conectado. **Atenção ao encapsulamento do `IC304`:** no HC05 de **52 pinos** (`PU-8 LATE` / `PU-18`), `OSC1` é o **pino 14**; no **EARLY PU-8 de 80 pinos** (`MC68HC05L16`), `OSC1` é o **pino 21**.
- **Limpeza pós-solda:** remova resíduos de fluxo com álcool isopropílico para evitar capacitância parasita nos pinos do DSP/Mechacon.

---

## Como escolher o arquivo `.uf2` correto

Cada release disponibiliza **16 variantes** para Raspberry Pi Pico (`RP2040`):

| Parâmetro | Opções | Quando usar |
|---|---|---|
| **Placa** | `PU8` / `PU18` | Conforme a revisão da placa-mãe do seu PlayStation 1 |
| **Clock** | Padrão / `_OC` | Use `_OC` **somente** se a ligação de clock do Mechacon (`GPIO 3`) estiver instalada |
| **Região (`SCEX`)** | `SCEA` (EUA), `SCEE` (EUR), `SCEI` (JPN), `Generic` | Escolha a região da **BIOS do seu console** (ou `Generic` se não tiver certeza) |

Para instruções detalhadas de instalação, estrutura do cartão microSD e compilação, consulte a [**Wiki do projeto**](docs/README.md).

---

## Créditos e licença

- **Fork e manutenção:** **Schickacka**
- **Agradecimentos:** Gemmi, megavolt85, paulocode, Rama, Skitchin, Raijin, spicyjpeg, Danhans42, NicolasNoble, Maniac Vera e toda a comunidade PSX.dev.
- **Licença:** Apache License 2.0 ([LICENSE](LICENSE)).

---

## Novidades da Release 2.7 (`PicoStation 2.7` / `PicoMenu 2.6` / `PicoPlayer 2.2` / `PicoManager 2.5`)

- **Troca de cartão SD com o console ligado (abrindo a tampa):** abra a tampa do CD com o PlayStation 1 ligado, aguarde o aviso de tampa aberta, troque o cartão microSD e feche a tampa — o PicoStation desmonta e remonta o cartão com segurança e recarrega a lista de jogos e configurações na hora, sem desligar o console (veja o passo a passo completo acima).
- **PicoStation 2.7 (Firmware RP2040):**
  - **Cold boot do SD reforçado:** a montagem inicial do cartão microSD (`f_mount`) agora tenta até 5 vezes com pausas progressivas (50/80/100/120 ms) e reinicialização do barramento SPI entre falhas; `sd_init()` inicializa em **SPI Mode 0** (alinhado ao padrão SD/`boot3`), envia 32 bytes de clock inicial com `CS` alto, repete `CMD0` até 8 vezes com 16 bytes dummy e 10 ms entre tentativas mantendo os pinos SPI ativos, trata retornos negativos em `acmd41_loop`/`cmd1_loop` e sinaliza erro apenas ao esgotar todas as tentativas. `sd_deinit()` mantém pulls coerentes com o Mode 0 (`CS`/`MOSI`/`MISO` em pull-up e `SCK` em pull-down).
  - **Tampa aberta e hot-swap de SD (`EXTENDED_SD_REMOUNT`):** ao abrir a tampa (`Pin::DOOR`), o firmware desmonta FatFS/SPI com segurança; ao fechar, remonta o cartão automaticamente (com retry progressivo) e sincroniza a remontagem com o PicoMenu antes de liberar a listagem raiz atualizada (`"LST1"`), sem espera cega.
- **PicoMenu 2.6:**
  - **Detecção de tampa aberta + hot-swap de SD:** modal de tampa aberta, tela limpa `"Nenhum cartão SD."` quando o cartão é removido, handshake sincronizado aguardando a nova listagem do firmware e sincronização de telemetria/wallpaper após a remontagem.
  - **Sem cartão SD:** o atalho `□ PicoPlayer` é ocultado do rodapé e bloqueado (não abre sem cartão); qualquer fallback de lista no PicoPlayer é exibido em PT-BR (`"Nenhum cartão SD."` e instruções para inserir o cartão e fechar a tampa, sem o texto antigo em inglês).
  - **Configurações aprimoradas:** navegação padronizada pelos valores com o direcional `←/→` e setas na cor do tema; sem cartão SD, `Onde salvar` fica travado em `Memory Card (Slot 1)` e o salvamento em `config.ini` é bloqueado sem gravar.
  - **Save no Memory Card:** ícone Raspberry 16×16 colorido e título completo `Configurações do PicoStation` no bloco PS1 salvo no Slot 1.
  - **Correções visuais:** título de **Informações do Sistema** branco e legível no tema `PSone`, e correção de wallpaper + neve (fundo opaco e flush da faixa direita de textura, sem rastros).
- **PicoPlayer 2.2:** abrir a tampa durante música, vídeo (PiP/Tela Cheia) ou protetor de tela interrompe e desmonta a imagem com segurança, retornando ao modal de tampa aberta.
- **PicoManager 2.5:** mantido com o seletor de tema do PicoPlayer e o utilitário **Formatar SD**.

## Novidades da Release 2.6 (`PicoStation 2.6` / `PicoMenu 2.5.1` / `PicoPlayer 2.2` / `PicoManager 2.5`)

- **Modo Sazonal de Natal (`Fazer nevar`):**
  - Neve suave em duas camadas atrás das caixas de diálogo em todos os temas (e sobre wallpapers) + gorrinho de Papai Noel no logotipo `PicoStation` (tela inicial, menu principal, autoinício e Informações do Sistema).
  - Ativado por padrão e configurável em **Configurações (`△`) → Fazer nevar (`Sim` / `Não`)**, salvo em `SD:/config.ini` mantendo 100% de compatibilidade com o **PicoManager 2.5**.
- **PicoPlayer 2.2:**
  - **Pipeline VLC + MDEC sobreposto:** decodificação de bitstream em software executada concorrentemente com as fatias DMA1 do hardware MDEC e uploads na GPU tanto em **Tela Cheia** (`≤ 320 px` 24-bit e `> 320 px` 16-bit escalado) quanto em **PiP**, eliminando quedas de quadros em FMVs exigentes.
  - **PiP em alta resolução (40 colunas) e áudio SPU-ADPCM limpo:** buffer completo de `40` colunas (`320 KiB`) com fallback automático para `20` colunas preservando proporção e nitidez em vídeos de `512`/`640 px`; adiamento (`deferral`) de `DMA3` (CD-ROM) fora de `DMA1` (MDEC-out), prioridade dedicada no `DMA_DPCR` e dreno completo da FIFO de 64 bytes da SPU entre uploads L/R eliminando estalos no áudio AKAO SPU-ADPCM.
  - **Estabilidade geral em `640×480i`:** sincronização no campo par (`Even`) eliminando listras horizontais pretas no cursor e listas durante rolagem, protetor de tela em double-buffering nas grades de áudio e vídeo com wake-latch correto, transições limpas música↔SoundScope e leitura byte-safe desalinhada no bitstream IKI.
- **PicoMenu 2.5.1 & Firmware 2.6:**
  - Saída limpa do **PicoPlayer** de volta à listagem de arquivos (sem páginas duplicadas nem falso aviso de pasta vazia ao lançar jogos multi-trilha).
  - Abort seguro no timeout de *quiesce* de reset no RP2040, pré-busca ping-pong de capas/cheats/BG/cfg, teardown drenado por callback no `PicoAudio`, `SCEx` *open-drain* na `PU-18` e *push-pull* na `PU-8`, e menu de cheats iniciando desligado por padrão com proteção contra pares/slides truncados e atalhos `←/→` + `L2/R2`.

## Novidades da Release 2.5 (`PicoStation 2.5` / `PicoMenu 2.5` / `PicoPlayer 2.1` / `PicoManager 2.5`)

- **Otimização de SRAM/Heap no RP2040 (+31,7 KB livres):** rotinas frias de boot, montagem e listagem foram movidas para Flash XIP mantendo todos os caminhos de tempo real (Mechacon, `SubQ`, I2S, leitura de setor/SD, `readLastGame()` e o decodificador `libhelix-mp3`) 100% em SRAM, garantindo ampla folga de memória para imagens multi-trilha CDDA sem reduzir `CACHED_SECS=32`.
- **Autoinício preservando modo de boot e máscara de cheats:** `lastgame.txt` registra e restaura automaticamente o modo (`Fast Boot`, `Regular Boot` ou `Cheats`) e a máscara de cheats selecionada (`PICO_EXT_SET_LASTCHEATS`), com pré-carregamento seguro fora do loop I2S.
- **PicoPlayer 2.1:**
  - **Tema `PSone`:** grade clara bloqueada inspirada na PM-41, VU horizontal E/D oculto no modo vídeo, modal de escaneamento integrado à skin, barra de progresso e redesenho parcial sem flicker em `640×480i`.
  - **SoundScope com 24 padrões gráficos:** `SELECT` abre com padrão aleatório na primeira entrada e retorna limpo a `640×480i`; `△` congela rastros, `○` embaralha e `□` alterna a paleta.
  - **PiP em duas fases e controles aprimorados:** decodificação para buffer seguido de upload e quad único sincronizado no VBlank (sem rasgo horizontal), envio do GameID da imagem montada ao Memory Card virtual e `L1` na música (incluindo SoundScope) reiniciando a faixa atual antes de voltar à anterior.
- **PicoManager 2.5:** seletor de tema do PicoPlayer (`PlayStation` / `PSone`), persistência sincronizada no `config.ini` e nomenclatura unificada dos temas do menu (`PlayStation`, `PSone`, `Midnight`, `OLED`, `Personalizado`).

## Novidades da Release 2.4 (`PicoStation 2.4` / `PicoMenu 2.5` / `PicoManager 2.4`)

- **Boot direto via USB estável (`PICO_FLASH_SPI_CLKDIV=4`) + telas de licença regionais:** o firmware principal agora configura `CLKDIV=4` no `boot2` para inicializar de forma confiável via USB direto na `PU-8` e `PU-18` (sem depender de bootloader externo), mantendo 100% de compatibilidade com atualizações via `SD:/UPDATE/` usando o `bootloaderpicostation.uf2` (incluso na release). Variantes `SCEA` e `SCEE` exibem suas telas de licença regionais autênticas, enquanto `SCEI` e `Generic` utilizam a licença japonesa universal.
- **Tela de Configurações no PicoMenu 2.5 (`△` na raiz):** layout alinhado em duas colunas (`config | valor`), seleção de **Tema** (`PS1 Fat`, `PSone Slim` com grade 3D e pulso de cursor contrastado, `Midnight/OLED`, `Personalizado`), estilo de lista, wallpaper condicional, protetor de tela, troca de `X`/`O`, padrões globais de **Overclock / EDC / Bootsector** separados por execução e gravação atômica de `SD:/config.ini` (`EXTENDED_SAVE_CFG`) ou **Memory Card Slot 1 (`BIPICO-00001`)** com fallback automático sem cartão SD.
- **Utilitário Formatar SD no PicoManager 2.4:** botão dedicado com escudo de elevação sob demanda (UAC no Windows com suporte a **exFAT** e **FAT32 > 32 GB**, `pkexec` no Linux com verificação de `exfatprogs`, e `diskutil` no macOS) para formatar apenas discos removíveis no padrão **MBR + 4 MiB + exFAT (padrão) ou FAT32 32/64 KB**.
