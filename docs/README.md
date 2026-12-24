# Documentação PicoStation (Wiki)

Bem-vindo à documentação completa do ecossistema **PicoStation**. Use o índice abaixo para navegar pelos guias detalhados de cada componente:

| Componente | O que você encontra neste guia |
|---|---|
| [**PicoStation Firmware**](PicoStation-Firmware.md) | Arquitetura RP2040 (Core 0/Core 1/PIO), telemetria de hardware/SD, troca do cartão SD pela tampa aberta (`Pin::DOOR` + `EXTENDED_SD_REMOUNT`), correções críticas SPI/SD (`CMD12` em erro de `CMD18`, `24 MHz`, retry físico), pilha segura no Core 1, cache de trilha, matriz das 16 variantes `.uf2` e compilação |
| [**PicoMenu**](PicoMenu.md) | Navegação e controles no PS1, **Hub Ferramentas (`SELECT`)**, **Gerenciador de Memory Cards** (estilo BIOS, hot-plug automático, cópia realocada, seleção múltipla com `□` e Game ID dinâmico do SD), **Diagnóstico de Controles** (controles originais Sony e BT, analógicos e vibração), **Configurações (`△`)**, **Cheats (`.cht`)**, **Informações do Sistema**, **Atualizador (BOOTSEL)**, **Protetor de Tela** e melhorias de Fast Boot/ISO9660/pilha |
| [**PicoPlayer & SoundScope**](PicoPlayer.md) | Player nativo `640×480i` estilo PU-20 (`PlayStation` e `PSone`): **Áudio (`MP3`/`WAV`)** em `SD:/PicoPlayer/` com `index.pp`, **Vídeos FMV/MDEC em hardware** (PiP e Tela Cheia, troca estável sem queda de SD), interrupção segura ao abrir a tampa e os **24 visualizadores** do SoundScope (`320×240p`/`320×256p` fiéis à BIOS e sem tearing) |
| [**Notas de Desenvolvimento PS1**](PS1_NOTAS_DESENVOLVIMENTO.md) | Mapa de VRAM como construído, disciplina de GPU/DMA/MDEC/CD/polling, orçamentos de tempo e checklist pré-mudança (complementa o DOC_D de hardware) |
| [**RP2040 + PS1 expansion**](RP2040-PS1-EXPANSION.md) | `RP2040` poderio, `PicoStation`, QoL, ODE `PU7..PM41(2)`, `PU8`+`PU18` |
| [**PU-8 subrevisões**](PU-8-SUBREVISIONS.md) | Todas `1-658-467-11..-42`, EARLY/LATE, `X302`, `IC304`, `CXD8514Q/CXD8561Q`, `PU8`, `_OC` |
| [**PU-18 subrevisões**](PU-18-SUBREVISIONS.md) | Todas `1-664-537-11..-82`, diferenças, DRAM, `IC304/701`, `PU-8`+`PU-18`, `_OC`, PicoStation |
| [**Motherboards PU-8 + PU-18**](MOTHERBOARDS-PU8-PU18.md) | Comparativo `PU8`/`PU18`, subrevisões, pinagem, FFC20 |
| [**PicoManager**](PicoManager.md) | Guia do aplicativo desktop (Windows, Linux e macOS): utilitário **Formatar SD** (`exFAT` padrão / `FAT32`), gerenciamento de jogos/capas, importação e conversão de áudio de alta fidelidade (`VBR V0`, `320k CBR`, `WAV`), geração do `index.pp` e configuração do `config.ini` |

---

## Estrutura recomendada do cartão microSD

```text
SD:/
├── config.ini              # Configurações visuais, idioma, botões e wallpaper do PicoMenu
├── background.raw          # Papel de parede 320x240 8bpp opcional (gerado pelo PicoManager)
├── PicoPlayer/             # Biblioteca de áudio do PicoPlayer
│   ├── index.pp            # Índice TOC pré-calculado com deduplicação de capas (opcional, gerado pelo PicoManager)
│   ├── cover.cov           # Capa padrão da pasta (opcional, 128x128 8bpp)
│   ├── 01. Musica.mp3      # Músicas .mp3 (CBR/VBR até 320 kbps) ou .wav (16-bit 44.1 kHz)
│   └── 01. Musica.cov      # Capa individual da faixa (opcional, 128x128 8bpp)
└── Jogos/
    └── Meu Jogo/
        ├── Meu Jogo.cue    # Cue sheet do jogo
        ├── Meu Jogo.bin    # Faixas de dados/áudio (suporta multi-trilha CDDA)
        ├── Meu Jogo.cov    # Capa 128x128 8bpp opcional (ou Meu Jogo.cov na pasta pai)
        ├── Meu Jogo.cht    # Códigos GameShark opcionais
        └── Meu Jogo.sbi    # Dados de subcanal LibCrypt PAL opcionais (.sbi / .lsd)
```

---

[← Voltar ao README principal](../README.md)
