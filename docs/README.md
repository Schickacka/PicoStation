**Português (BR)** · [English](en/README.md) · [Nederlands](nl/README.md)

# Documentação PicoStation (Wiki)

Bem-vindo à documentação completa do ecossistema **PicoStation**. Use o índice abaixo para navegar pelos guias detalhados de cada componente:

| Componente | O que você encontra neste guia |
|---|---|
| [**PicoStation Firmware**](PicoStation-Firmware.md) | Arquitetura RP2040 (Core 0/Core 1/PIO), telemetria de hardware/SD, protocolo SDIO `2.9` (`/Dumps/`), troca do cartão SD pela tampa aberta (`Pin::DOOR` + `EXTENDED_SD_REMOUNT`), correções críticas SPI/SD (`CMD12` em erro de `CMD18`, `24 MHz`, timeout de escrita), pilha de `4 KB` no Core 1, heap `> 33 KB`, estabilidade em RAM e Full Boot, matriz das 16 variantes `.uf2` e compilação |
| [**PicoMenu**](PicoMenu.md) | Navegação e controles no PS1 (**salto alfabético `L2`/`R2`**), **Hub Ferramentas (`SELECT`)** completo (**Gerenciador de Memory Cards** com Backup/Restaurar/Apagar no SD, **Diagnóstico de Controles**, **Vídeo `240p`/`256p`**, **Teste de Áudio SPU**, **Benchmark CD-ROM**, **BIOS Dumper**, **Informações do Sistema**, **Atualizador (BOOTSEL)** e **Créditos**), **Configurações (`△`)** com **Eventos Sazonais** (`snow=0\|1\|2` + `latest=2.9`), **7 idiomas completos**, **Cheats (`.cht`)** e **Protetor de Tela** |
| [**PicoPlayer & SoundScope**](PicoPlayer.md) | Player nativo `640×480i` estilo PU-20 (`PlayStation` e `PSone`): **Áudio (`MP3`/`WAV`)** em `SD:/PicoPlayer/` com `index.pp`, **Vídeos FMV/MDEC em hardware** (PiP e Tela Cheia, troca estável sem queda de SD), interrupção segura ao abrir a tampa e os **24 visualizadores** do SoundScope (`320×240p`/`320×256p` fiéis à BIOS e sem tearing) |
| **Notas de Desenvolvimento PS1** (`PS1_NOTAS_DESENVOLVIMENTO.md`, ausente nesta revisão) | Mapa de VRAM como construído, disciplina de GPU/DMA/MDEC/CD/polling, orçamentos de tempo e checklist pré-mudança (complementa o DOC_D de hardware) |
| **RP2040 + PS1 expansion** (`RP2040-PS1-EXPANSION.md`, ausente nesta revisão) | `RP2040` poderio, `PicoStation`, QoL, ODE `PU7..PM41(2)`, `PU8`+`PU18` |
| **PU-8 subrevisões** (`PU-8-SUBREVISIONS.md`, ausente nesta revisão) | Todas `1-658-467-11..-42`, EARLY/LATE, `X302`, `IC304`, `CXD8514Q/CXD8561Q`, `PU8`, `_OC` |
| **PU-18 subrevisões** (`PU-18-SUBREVISIONS.md`, ausente nesta revisão) | Todas `1-664-537-11..-82`, diferenças, DRAM, `IC304/701`, `PU-8`+`PU-18`, `_OC`, PicoStation |
| **Motherboards PU-8 + PU-18** (`MOTHERBOARDS-PU8-PU18.md`, ausente nesta revisão) | Comparativo `PU8`/`PU18`, subrevisões, pinagem, FFC20 |
| [**PicoManager**](PicoManager.md) | Guia do aplicativo desktop **2.6.1** (Windows, Linux e macOS): utilitário **Formatar SD** (`exFAT` padrão / `FAT32`), gerenciamento de jogos/capas (ignorando `Dumps/`), importação e conversão de áudio (`VBR V0`, `320k CBR`, `WAV`), `index.pp`, **Eventos Sazonais** (`snow=0\|1\|2`) e preservação de `latest=` no `config.ini` |
| [**VirtualPicoStation**](https://github.com/Schickacka/VirtualPicoStation) | Repositório irmão: emulador HLE do protocolo ODE PicoStation integrado ao PCSX-Redux para testes no Windows |

---

## Hardware

- [A · Arquitetura e revisões](hardware/DOC_A_ARQUITETURA_GERAL.md)
- [B · Componentes e pinagens](hardware/DOC_B_INVENTARIO_COMPONENTES.md)
- [C · Mapa elétrico e pontos de solda](hardware/DOC_C_MAPA_ELETRICO_PONTOS_SOLDA.md)
- [D · Protocolos e temporização](hardware/DOC_D_PROTOCOLOS_E_TEMPORIZACAO.md)
- [E · Engenharia reversa](hardware/DOC_E_PROJETOS_ENGENHARIA_REVERSA.md)
- [F · Arquitetura do PicoStation](hardware/DOC_F_ARQUITETURA_PICOSTATION.md)
- [G · Lacunas técnicas e testes de bancada](hardware/DOC_G_LACUNAS_TECNICAS_BANCADA.md)

## Estrutura recomendada do cartão microSD

```text
SD:/
├── config.ini              # Configurações visuais, idioma, botões, snow e latest do PicoMenu
├── background.raw          # Papel de parede 320x240 8bpp opcional (gerado pelo PicoManager)
├── Dumps/                  # Criada automaticamente pelo Firmware 2.9 (oculta da lista de jogos)
│   ├── BIOS/               # Dumps da BIOS do PS1 (512 KB, gerados pelo BIOS Dumper)
│   └── MemoryCards/        # Backups .mcr de Memory Cards (Backup / Restaurar / Apagar)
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
