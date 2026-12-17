# PicoMenu — Menu Open-Source para PlayStation 1

[← Voltar ao Índice da Wiki](README.md) | [Firmware](PicoStation-Firmware.md) | [PicoPlayer →](PicoPlayer.md)

O **PicoMenu** é o menu open-source embarcado dentro do firmware do PicoStation (`320×240p` double-buffered, escrito em C/MIPS sobre `ps1-bare-metal`). Ele carrega instantaneamente ao ligar o console, permitindo escolher jogos, gerenciar cheats, ajustar opções por jogo e abrir o **PicoPlayer**.

---

## Controles na tela principal

| Botão | Ação |
|---|---|
| **↑ / ↓** | Move a seleção na lista (segurar ativa auto-repetição) |
| **← / →** ou **L1 / R1** | Avança ou volta uma página inteira |
| **`✕` (ou botão `Abrir`)** | Abre uma pasta ou abre o menu de **Opções** do arquivo `.cue` selecionado |
| **`○` (ou botão `Voltar`)** | Volta para a pasta anterior |
| **`□` (Quadrado)** | Abre o **PicoPlayer** *(disponível na pasta raiz com cartão SD inserido)* |
| **`△` (Triângulo)** | Abre a tela de **Configurações** *(disponível na pasta raiz)* |
| **`SELECT`** | Abre/fecha a tela de **Informações** e Créditos *(disponível na pasta raiz)* |
| **`△` (em Informações)** | Abre a tela de **Informações do Sistema** (diagnóstico PS1 + telemetria RP2040) |
| **`L1 + R1` (em Informações)** | Coloca o RP2040 em modo **Bootloader (`RPI-RP2`)** |

> Os botões de **Abrir** (`actopen`) e **Voltar** (`actback`) podem ser invertidos ou remapeados via `config.ini` ou **PicoManager**.

---

## Menu de Opções do Jogo

Ao selecionar um arquivo `.cue`, o menu de opções oferece:

1. **Inicialização rápida (`Fast Boot`):** monta o jogo, lê `SYSTEM.CNF`, envia o **GameID** ao Memory Card virtual e executa diretamente o binário do jogo via kernel BIOS sem reiniciar o console (mais rápido).
2. **Inicialização normal (`Regular Boot` / Full Boot):** monta o jogo, envia o **GameID** e reinicia o PS1 pela BIOS completa (mostrando os logos Sony e PlayStation). Recomendado para jogos com proteção especial ou telas de boot específicas.
3. **Códigos de trapaça (`Cheats`):** carrega o arquivo `.cht` do jogo e abre a lista interativa de códigos GameShark.
4. **Abrir no PicoPlayer:** monta a imagem `.cue` selecionada sem reiniciar o console e abre o **PicoPlayer 2.2** diretamente no modo de **Vídeos** para reproduzir os streams FMV/MDEC contidos no disco.
5. **Overclock:** liga/desliga o overclock do Mechacon para o boot atual *(os títulos conhecidos com incompatibilidade de overclock são desativados automaticamente)*.
6. **Correção EDC (`EDC correction`):** ativa/desativa regeneração de EDC/ECC em tempo real.
7. **Correção Bootsector (`Bootsector fix`):** aplica patch do setor de licença/logo (LBA `0..11`) para permitir boot de jogos fora de região ou traduzidos (inclusive em consoles com BIOS Japonesa `SCEI`).

---

## Informações do Sistema e Protetor de Tela

### Tela de Informações do Sistema (`SELECT` → `△`)
Acessível a partir da tela de Créditos, exibe em tempo real o diagnóstico completo do console e do firmware:
- **PlayStation 1:** versão, data, modelo e **CRC32 da BIOS**, região e modo de vídeo (`NTSC 60Hz` / `PAL 50Hz`), revisão da **GPU (`GPUv0`/`GPUv2`)**, data/versão do **Mechacon (`HC05`)**, RAM e VRAM.
- **PicoStation (RP2040):** versão do firmware, placa-mãe alvo (`PU-8`/`PU-18`), status de Overclock, região `SCEX`, clock real (MHz), uso de RAM e Flash, temperatura interna do chip (`ADC4`, em °C) e tipo/ocupação do cartão microSD (`FAT16`/`FAT32`/`exFAT`).
- **Legibilidade por tema:** o título “INFORMAÇÕES DO SISTEMA” é desenhado em branco no tema `PSone` (claro) para contraste sobre a faixa de título, mantendo o corpo do texto nas cores do tema.

### Protetor de Tela Anti-Burn-in (DVD Bounce)
Após o tempo configurado de inatividade no menu (padrão `60` segundos), o PicoMenu escurece a tela para preto puro (`RGB 0,0,0`) e anima o logotipo colorido do PlayStation quicando nas bordas. Qualquer botão do controle acorda o menu instantaneamente. O tempo pode ser ajustado ou desativado (`screensaver = 0`) no `config.ini` ou pelo **PicoManager**.

---

## Menu de Cheats (`.cht` / GameShark)

Coloque um arquivo `.cht` com o mesmo nome do `.cue` dentro da pasta do jogo (ex.: `Meu Jogo.cht`).

- **Todas as chavinhas abrem desligadas por padrão** (paridade com o emulador; evita que blocos alternativos se sobrescrevam a cada VBlank). Ligue só os códigos desejados com `←/→` ou `L2`/`R2`. No autoinício com máscara salva, vale a seleção da sessão anterior.
- **Controles no menu de Cheats:**
  - **↑ / ↓:** navega entre os códigos
  - **`← / →`:** desliga (`←`) / liga (`→`) o cheat selecionado
  - **`L2` / `R2`:** desliga **todos** (`L2`) / liga **todos** (`R2`) os cheats de uma vez
  - **`✕` (`Jogar`):** inicia o jogo com todos os cheats ativados instalados no hook de VBlank GameShark
  - **`○` (`Voltar`):** fecha o menu de cheats

---

## Capas (`.cov`), Papel de Parede (`background.raw`) e `config.ini`

### Capas de jogos (`.cov`)
- Formato: **128×128 pixels, 8bpp indexado** (`512 B` paleta BGR555 + `16.384 B` pixels = `16.896 B`).
- Pode ser colocada tanto com o nome da pasta (`Meu Jogo.cov` ao lado da pasta `Meu Jogo/`) quanto com o nome do `.cue` (`Meu Jogo.cov` dentro da pasta).
- O **PicoManager** converte qualquer `.png`/`.jpg`/`.webp` para `.cov` automaticamente.

### Papel de parede (`SD:/background.raw`)
- Formato: **320×240 pixels, 8bpp indexado** (`512 B` paleta + `76.800 B` pixels = `77.312 B`).
- Para ativar, defina `wallpaper = 1` em `SD:/config.ini` (ou use a aba **Configurações** do **PicoManager**).

### Arquivo `SD:/config.ini`
Exemplo completo das chaves aceitas pelo PicoMenu:
```ini
background     = 080828
frame          = 3141C5
filelist       = 222662
cursor         = 4C5EF0
text           = FFFFFF
style          = 0        ; 0 = lista + capa à direita | 1 = apenas lista
wallpaper      = 0        ; 0 = fundo do tema | 1 = usa SD:/background.raw
actopen        = 14       ; bit do botão Abrir (14 = X, 13 = O)
actback        = 13       ; bit do botão Voltar (13 = O, 14 = X)
lang           = 8        ; 0=EN, 1=DE, 2=ES, 3=FR, 5=IT, 8=PT-BR
screensaver    = 60       ; segundos para protetor de tela (0 = desligado)
theme          = 0        ; 0 = PlayStation | 1 = PSone | 2 = Midnight/OLED | 3 = Personalizado
opt_overclock  = 1        ; opção global padrão de Overclock (1 = ON, 0 = OFF)
opt_edc        = 1        ; opção global padrão de Correção EDC
opt_bootsector = 0        ; opção global padrão de Correção Bootsector (ON padrão em BIOS SCEI)
snow           = 1        ; 1 = modo sazonal de Natal (neve + gorro no logo) | 0 = desligado
save_target    = 0        ; 0 = SD (config.ini) | 1 = Memory Card (Slot 1)
```

---

## Compatibilidade com acessórios modernos

- **OpenWirelessMC (OWMC), MemCard PRO e SD2PSX:** o PicoMenu envia automaticamente o **GameID** (`0x81 0x21`) nas Portas 1 e 2 antes de iniciar o jogo, trocando o canal de Memory Card virtual automaticamente.
- **BlueRetro / controles sem fio:** o barramento `SIO0` só é consultado após o término completo do DMA da GPU (`waitForDMADone()` + `waitForGP0Ready()`), eliminando qualquer ruído no barramento ou vibração fantasma nos menus.

---

## Como compilar o PicoMenu

Requer `mipsel-none-elf-gcc`, `cmake`, `ninja` e `mkpsxiso`:
```sh
cd picomenu
cmake -B build -G Ninja
cmake --build build
cp build/picostation-menu.bin ./picostation-menu.bin
```

---

[← Firmware](PicoStation-Firmware.md) | [Índice da Wiki](README.md) | [Próximo: PicoPlayer & SoundScope →](PicoPlayer.md)

## Tela de Configurações (`△`) & Save no Memory Card (`PicoMenu 2.6`)

- **Troca de cartão SD com o console ligado (tampa aberta + hot-swap):** é possível **abrir a tampa do console e trocar o cartão microSD com o PlayStation 1 ligado**, sem desligar o videogame. Ao abrir a tampa (`Pin::DOOR`), o firmware desmonta o cartão SD com segurança e o PicoMenu exibe o modal de tampa aberta; ao fechar, o SD é remontado automaticamente com retry progressivo e o menu aguarda o handshake sincronizado da nova listagem `"LST1"` antes de recarregar. Se o cartão for removido, o menu mostra a tela limpa `"Nenhum cartão SD."`, oculta e bloqueia o atalho `□ PicoPlayer` (o PicoPlayer também não abre sem SD, e seu navegador exibe o fallback em PT-BR com `"Nenhum cartão SD."` e instruções para inserir o cartão e fechar a tampa), atualiza a telemetria e desativa wallpaper até o cartão voltar.
- **Interface em duas colunas (`config | valor`):** acessível diretamente pelo botão **`△`** na tela principal, com proteção contra saída acidental caso haja alterações não salvas e suporte integrado ao **Protetor de Tela** sobre a janela.
- **Navegação padronizada:** alterne os valores com o direcional **`←/→`**, com setas indicadoras na cor do tema (sem setas quando há uma única opção disponível).
- **Opções disponíveis:**
  - **Tema:** `PlayStation` (anéis azuis PU-20), `PSone` (cinza bloqueado PM-41 com grade de quadrados e cursor contrastado), `Midnight/OLED` e `Personalizado`;
  - **Tema PicoPlayer:** `PlayStation` ou `PSone`;
  - **Fazer nevar:** `Sim` (padrão, neve em duas camadas atrás das caixas + gorro de Papai Noel no logotipo `PicoStation`) ou `Não`;
  - **Estilo da lista:** `Lista + Capa` ou `Apenas Lista`;
  - **Wallpaper:** exibido apenas quando `SD:/background.raw` existe;
  - **Protetor de Tela:** `Desligado (0)`, `30s`, `60s`, `120s`, `300s`;
  - **Autoinício:** `Desligado`, `3s`, `5s`, `10s` (preserva Fast Boot / Full Boot / Cheats da última sessão);
  - **Confirmar/Voltar:** `Padrão Ocidental (X/O)` ↔ `Padrão Oriental (O/X)`;
  - **Padrões globais de execução:** `Overclock` *(ocultado automaticamente em firmwares Stock sem `_OC`)*, `Correção EDC` e `Correção Bootsector` (alterações feitas dentro do menu de um jogo específico valem apenas para aquele boot);
  - **Onde salvar:** `SD (config.ini)` *(padrão, boot instantâneo)* ou `Memory Card (Slot 1)`.
- **Bloqueio de salvamento sem SD:** sem cartão SD, `Onde salvar` fica travado em `Memory Card (Slot 1)` (sem setas nem opção SD) e a gravação em `.ini` é recusada sem gravar, evitando o falso aviso de configurações salvas; sem Memory Card presente, é exibida a mensagem de erro correspondente.
- **Saída limpa do PicoPlayer:** ao retornar de mídia ou vídeos do PicoPlayer, `PP_EXIT` limpa cache de setores e o carregador de diretórios valida páginas `"LST1"` contra duplicatas, evitando páginas repetidas ou falso estado de pasta vazia antes de montar títulos multi-trilha.
- **Memory Card Virtual (`PICO-00001`) e Save físico (`BIPICO-00001`):** no boot, o PicoMenu envia `sendGameID("PICO-00001")` em menos de `2 ms` (deixando o canal montado em segundo plano em **PSXMemCard / SD2PSX / MemCard PRO / OWMC**). Quando **`Onde salvar`** está em **`SD (config.ini)`**, o boot pula leituras ao Memory Card para abrir instantaneamente; quando está em **`Memory Card (Slot 1)`** (ou quando o console é ligado **sem cartão SD**), o menu carrega e persiste tudo em um save PS1 válido de **1 bloco (`8 KB`, `PicoStation Config`)** com ícone Raspberry 16×16 colorido, título completo `Configurações do PicoStation` e verificação CRC32.
- **Gravação atômica em `SD:/config.ini` (`EXTENDED_SAVE_CFG`):** ao salvar no SD, o firmware Core 1 grava em `config.tmp`, executa `f_sync()`, verifica e renomeia atomicamente para `config.ini` (com `rev` e `crc32` compatíveis com o **PicoManager 2.5**).
- **Correções visuais:** wallpaper com desenho opaco e flush da faixa direita de textura + neve sem rastros/acúmulo de flocos, além do título de **Informações do Sistema** legível em branco no tema `PSone`.
