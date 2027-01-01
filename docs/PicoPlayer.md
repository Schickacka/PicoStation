**Português (BR)** · [English](en/PicoPlayer.md) · [Nederlands](nl/PicoPlayer.md)

# PicoPlayer & SoundScope — Player de Áudio e Vídeo (FMV/MDEC) para PlayStation 1

[← Voltar ao Índice da Wiki](README.md) | [PicoMenu](PicoMenu.md) | [PicoManager →](PicoManager.md)

O **PicoPlayer** é um reprodutor multimídia nativo integrado ao PicoStation e ao PicoMenu, com interface inspirada no clássico CD Player do BIOS Sony **PU-20** em **`640×480i`** e duas skins (**PlayStation** escura estilo BIOS e **PSone** clara bloqueada estilo PM-41). Ele oferece reprodução de **músicas do cartão microSD** (`.mp3`/`.wav`), o visualizador reativo **SoundScope** com **24 padrões gráficos** (`320×240p` NTSC / `320×256p` PAL em double-buffer disjunto, fiéis à BIOS e sem tearing) e reprodução de **vídeos FMV/MDEC em hardware** diretamente a partir de imagens `.cue`/`.bin` em **PiP** ou **Tela Cheia**.

---

## Como funciona e formatos suportados

Ao pressionar **`□` (Quadrado)** na tela raiz do **PicoMenu**, o RP2040 lê a pasta **`SD:/PicoPlayer/`** e monta um **CD de Áudio Red Book virtual**, decodificando as músicas em tempo real e enviando PCM 16-bit 44.1 kHz puro pelo barramento **I2S** diretamente para a SPU e DAC do PlayStation 1!

| Formato | Especificações suportadas |
|---|---|
| **MP3 (`.mp3`)** | MPEG-1 Layer III estéreo/mono, **CBR e VBR até 320 kbps** (incluindo **LAME VBR V0**), 44.1 kHz nativo (e resampling automático para 48 / 32 / 22.05 kHz). Decoder `libhelix-mp3` otimizado rodando em **SRAM** do RP2040 com buffer de 16 KB em setores alternados (áudio limpo, zero engasgos). |
| **WAV (`.wav`)** | PCM não comprimido **16-bit, 44.1 kHz** (estéreo ou mono — qualidade CD sem perdas). |
| **Metadados** | Tags **ID3v2.3 / ID3v2.4** (`TIT2`, `TPE1`, `TALB`) e **ID3v1**, além de taxa de bits e frequência exibidas na tela. |
| **Capas de Álbum (`.cov`)** | `128×128` 8bpp (`16.896 B`). Pode haver uma capa por música (`Musica.cov`) ou uma única capa compartilhada da pasta (`cover.cov`). |

---

## Aceleração com `index.pp` e deduplicação de capas

- Quando você usa o [**PicoManager**](PicoManager.md) para organizar `SD:/PicoPlayer/`, ele gera automaticamente o arquivo **`SD:/PicoPlayer/index.pp`** (índice TOC pré-calculado).
- Ao abrir o PicoPlayer no PS1, o firmware valida o hash da pasta em ~5 ms e carrega todas as faixas, durações e tags ID3 em menos de 20 ms (sem precisar abrir arquivo por arquivo no SD).
- Além disso, o `index.pp` identifica capas com conteúdo idêntico (SHA-256) e atribui o mesmo `artGroup`, fazendo o PS1 transferir cada capa única **apenas 1 vez** (por exemplo, um álbum de 13 faixas transfere a capa só 1 ou 2 vezes em vez de 13!).
- Se você copiar arquivos manualmente sem o PicoManager, o PicoPlayer continua funcionando normalmente fazendo a varredura automática direto no RP2040.

---

## Controles do PicoPlayer (`640×480i`)

| Botão | Ação |
|---|---|
| **D-Pad (↑ ↓ ← →)** | Navega entre a lista de músicas, a coluna de transporte (esquerda) e os botões de modo (base) |
| **`✕`** | Reproduz a faixa selecionada ou ativa o botão em foco |
| **`START`** | Play / Pause rápido |
| **`L1 / R1`** | Página anterior / próxima página na lista (ou faixa anterior / próxima fora da lista); **L1 na música** (todo lugar exceto o navegador da grade — menu, transporte, teclado numérico e **visualizador**): volta primeiro ao início da faixa atual e, apertado de novo dentro de 1 s, vai para a anterior; na grade L1/R1 seguem paginando |
| **`L2 / R2`** | Retrocede `-5 s` / Avança `+5 s` na música (segurar repete) |
| **`△` (Triângulo)** | Abre o teclado numérico rápido para digitar o número da faixa |
| **`SELECT`** | Entra no visualizador em tela cheia **SoundScope** |
| **`○` (ou botão `SAIR`)** | Sai do PicoPlayer e retorna ao **PicoMenu** |

### Botões do painel inferior
- **`CONTINUAR`:** reprodução sequencial normal
- **`ALEATÓRIO`:** embaralha todas as faixas sem repetir nenhuma já tocada no ciclo (suporta avançar e voltar na ordem embaralhada)
- **`PROGRAMAR`:** permite montar uma fila personalizada de faixas
- **`REPETIR`:** alterna entre `OFF`, `REPETIR 1` (faixa atual) e `REPETIR TUDO`
- **`TEMPO`:** alterna o visor entre tempo decorrido (`TEMPO`), tempo restante da faixa (`REST. FAIXA`) e tempo restante do disco (`REST. DISCO`)
- **`SAIR`:** faz o fade-to-black no texto `SAIR`, desmonta o CD de áudio virtual e volta ao **PicoMenu**

---

## Modo Vídeos (FMV / MDEC em Hardware)

O **PicoPlayer 2.4** decodifica e reproduz vídeos diretamente no hardware **MDEC**, **GPU** e **SPU** do PlayStation 1, sem necessidade de conversão prévia no computador. Na `2.4`, a condição de corrida ao pausar/trocar streams foi eliminada em conjunto com as correções de SD/SPI do **Firmware 2.8+** (e permanece inalterado e 100% compatível com o **Firmware 2.9** e **PicoMenu 2.8**).

### Como acessar
- **Pelo PicoMenu:** selecione qualquer imagem `.cue` e escolha **Abrir no PicoPlayer** no menu de opções (a imagem é montada sem reiniciar o console e o PicoPlayer já abre na lista de vídeos).
- **Por dentro do PicoPlayer:** pressione **`△` (Triângulo)** na tela de músicas para navegar pelo cartão SD e selecionar uma imagem `.cue` (ou desmontar a imagem atual para voltar às músicas).

### Formatos, containers e áudio suportados

| Camada | Especificações suportadas |
|---|---|
| **Descoberta de faixas (Scanner)** | Varredura **ISO9660** iterativa (setor completo 2340 B, imune a setores Form 2 e ciclos de diretório), containers **`.HOG`** e **`ZMOVIE.STR`**, além de **scanner raw-disc automático** com barra de progresso para imagens sem índice ISO9660. |
| **Vídeo (MDEC em hardware)** | Streams **STR / MDEC** nos formatos **BS v1, v2 e v3** (com detecção automática de velocidade `1×` / `2×`), streams com prefixo de câmera `+0x28`, streams **`SMJ\x01`** (2040 B/setor) e formato **Polyphony IKI (`0x0160 / "IS"`)** com descompressor **GT-ZIP LZSS** em software, leitura byte-safe desalinhada e recorte exato da altura visível (`rawH`). |
| **Pipeline VLC + MDEC** | Execução **sobreposta** (stepper de VLC em CPU intercalado com fatias `DMA1` do MDEC e uploads GPU) em **Tela Cheia** (`≤ 320 px` 24-bit e `> 320 px` 16-bit escalado) e no **PiP** (`16-bit`). |
| **Áudio em hardware** | **XA-ADPCM** nativo via CD-ROM/SPU e **AKAO SPU-ADPCM 44.1 kHz Estéreo** via ring-buffer DMA4 + `IRQ_SPU` (vozes 22/23) com adiamento de `DMA3` fora de `DMA1`, prioridade dedicada no `DMA_DPCR` e dreno da FIFO de 64 bytes da SPU entre canais L/R (zero estalos). |
| **Apresentação** | **PiP 16-bit** em buffer de **40 colunas** (`320 KiB`, fallback automático `20` cols) sincronizado pós-VBlank na interface `640×480i` (UI sincronizada no campo par para zero listras de entrelaçamento), **Tela Cheia** tear-free (`320×240p` 24-bit / `512×240p` 16-bit) e **SoundScope** com transições sem artefatos. |

### Recursos e controles no Modo Vídeo
- **Cronômetro `MIN:SEG` 1.000× exato** sincronizado por VBlank de hardware (`g_vblankCounter`).
- **Pause/Resume no frame exato** (via `GETLOC_P`), **OSD de status por 3 segundos** em Tela Cheia, **avanço automático** ao final de cada vídeo e **diálogo de confirmação (`DESMONTAR IMAGEM?`)** ao pressionar `△`.
- **VU oculto no vídeo** (área restaurada ao fundo limpo, sem esboço nem rótulos), **Protetor de Tela** nativo em double-buffering nas grades de áudio e vídeo (nunca dispara durante reprodução/pausa de vídeo) e **Memory Card pelo ID do jogo**: ao montar a imagem, o GameID do disco (`SYSTEM.CNF`) é enviado ao card; SAIR/unmount restaura `PICO-00001`.
- **Tampa aberta durante a reprodução (troca de SD com o console ligado):** abrir a tampa do console durante música, vídeo (PiP ou Tela Cheia) ou protetor de tela interrompe a reprodução, desmonta a imagem/cartão com segurança e retorna ao modal de tampa aberta do PicoMenu — você pode trocar o cartão microSD com o PlayStation 1 ligado; ao fechar a tampa, o SD é remontado automaticamente.
- **Sem cartão SD no navegador de mídia:** se o cartão não estiver presente, o navegador exibe em PT-BR `"Nenhum cartão SD."`, `"INSIRA UM CARTÃO SD"` e `"E FECHE A TAMPA"` (nada de `"No SD Card"`/`"NO SD CARD"` como pasta clicável), mantendo o catálogo vazio até o cartão ser inserido.

| Botão | No modo PiP (`640×480i`) | Em Tela Cheia (`240p`/`256p`) |
|---|---|---|
| **↑ / ↓** | Navega na lista de vídeos | — |
| **`✕`** | Reproduz o vídeo selecionado (ou entra em Tela Cheia se já estiver tocando) | Volta ao modo PiP |
| **`SELECT`** | Alterna para Tela Cheia | Volta ao modo PiP |
| **`START`** | Play / Pause no frame exato | Play / Pause no frame exato |
| **`L1 / R1`** | Página anterior / próxima na lista | Vídeo anterior / próximo vídeo |
| **`△` (Triângulo)** | Abre o diálogo `DESMONTAR IMAGEM?` para trocar de fonte | — |
| **`○` (Bola)** | Para a reprodução / retorna ao **PicoMenu** | Volta ao modo PiP |

---

## SoundScope — 24 Visualizadores em Tempo Real (`320×240p` / `320×256p`)

Pressione **`SELECT`** durante a reprodução para abrir o **SoundScope**, que captura o áudio real em tempo real diretamente dos buffers de captura CD-Left/CD-Right da SPU do PlayStation 1 (alinhado à metade ativa com timeouts seguros) e calcula o espectro de 24 bandas a **60 FPS** em **`320×240p` NTSC / `320×256p` PAL** com **dois buffers estritamente disjuntos** (`(0,0)` e `(320,0)`). Na versão `2.4`, o feedback segue o comportamento real da GPU do PS1 (`GP0(02h)` FillRect, `GP0(01h)` flush de cache, reset de `GP0(E2h)`/`GP0(E6h)` e fatiamento sem UV wrap), com espera de borda fresca de VBlank eliminando tearing horizontal (inclusive nos padrões `12` e `24`), tabelas trigonométricas exatas e retorno limpo a `640×480i` ao pressionar `SELECT`.

### Controles no SoundScope

| Botão | Ação |
|---|---|
| **`← / →`** ou **`△`** | Troca entre os **24 padrões de visualização** |
| **`↑ / ↓`** | Aumenta / diminui o ganho e a velocidade de resposta (`1` a `8`) |
| **`○` (Bola)** | Alterna entre **5 paletas de cores** (*Fire/Spectrum*, *Ice/Cyan*, *Neon/Magenta*, *Emerald*, *Gold/Solar*) |
| **`□` (Quadrado)** | Alterna entre **4 níveis de rastros de fósforo** (*OFF*, *Curto*, *Médio*, *Longo*) |
| **`L1 / R1`** | Faixa anterior / Próxima faixa |
| **`L2 / R2`** | Retrocede `-5 s` / Avança `+5 s` |
| **`START`** | Play / Pause |
| **`SELECT`** | Volta para a tela do **PicoPlayer** |

---

[← PicoMenu](PicoMenu.md) | [Índice da Wiki](README.md) | [Próximo: PicoManager →](PicoManager.md)
