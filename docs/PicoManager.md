**Português (BR)** · [English](en/PicoManager.md) · [Nederlands](nl/PicoManager.md)

# PicoManager — Gerenciador Desktop para Cartão SD

[← Voltar ao Índice da Wiki](README.md) | [PicoPlayer](PicoPlayer.md) | [README principal](../README.md)

O **PicoManager** é o aplicativo desktop open-source (Windows, Linux e macOS Apple Silicon) criado para preparar e organizar todo o cartão microSD do **PicoStation**, **PicoMenu** e **PicoPlayer** sem precisar lidar com conversões manuais ou formatos binários.

---

## Download e requisitos

Baixe o executável pronto para o seu sistema na aba [**Releases**](https://github.com/Schickacka/PicoStation/releases):

| Sistema | Executável | Observações |
|---|---|---|
| **Windows (64-bit)** | `PicoManager-Windows-x64.zip` | Extraia o `.zip` e execute `PicoManager.exe` (formato `--onedir` portátil, sem auto-extração em `%TEMP%` para evitar falsos positivos no Windows Defender). |
| **Linux (x86_64)** | `PicoManager` | Dê permissão de execução: `chmod +x PicoManager && ./PicoManager`. |
| **macOS (Apple Silicon)** | `PicoManager-macOS-arm64` | Dê permissão e execute no Terminal (`chmod +x PicoManager-macOS-arm64`); se o Gatekeeper avisar, permita em *Ajustes do Sistema → Privacidade e Segurança*. |

> **Requisito para conversão de áudio (FFmpeg):** coloque a pasta `ffmpeg` (contendo `ffmpeg` e `ffprobe`, ou a subpasta `bin/` extraída do pacote oficial) **dentro da pasta do executável do PicoManager** (`PicoManager/ffmpeg/`), **ou** instale o [**FFmpeg oficial**](https://ffmpeg.org/download.html) no `PATH` do sistema (`sudo apt install ffmpeg` no Linux, `brew install ffmpeg` no macOS, `winget install Gyan.FFmpeg` no Windows). Se o FFmpeg não for encontrado ao abrir, o PicoManager exibe um aviso com o link oficial e o caminho exato da pasta. Todas as demais funções (jogos, capas `.cov`, `config.ini`, papel de parede e `index.pp`) funcionam normalmente sem FFmpeg.

---

## Funcionalidades por aba

### 1. Aba **Jogos & Capas**
- Lista automaticamente todos os jogos e pastas do cartão SD selecionado (ignorando `UPDATE`, `PicoPlayer` e `Dumps`).
- Mostra status de capa (`.cov`) e arquivo de cheats (`.cht`) de cada jogo.
- Permite associar qualquer imagem (`.png`, `.jpg`, `.jpeg`, `.webp`, `.bmp`) e convertê-la automaticamente para o formato exato do PS1 (**`128×128` 8bpp indexado, paleta BGR555, `16.896 B`**) com quantização de alta qualidade.

### 2. Aba **PicoPlayer (Áudio)**
- Gerencia a pasta **`SD:/PicoPlayer/`** com visualização de título, artista, álbum, formato, bitrate e presença de capa `.cov`.
- **Importação e conversão de áudio de alta fidelidade** (`.flac`, `.wav`, `.mp3`, `.ogg`, `.m4a`, `.aac`, `.opus`, `.wma`):
  - **`VBR V0 (~245 kbps, LAME -V 0 -q 0 — Recomendado)`:** transparência praticamente indistinguível de CD com arquivos compactos e otimizados para o decoder SRAM do PicoStation.
  - **`320 kbps CBR (LAME -b 320 -q 0)`:** bitrate constante máximo do padrão MP3.
  - **`WAV 16-bit 44.1 kHz (Sem Perdas / CD)`:** PCM puro idêntico a CD de áudio Red Book.
  - **Qualidade audiófila:** fontes que já estão em `44.1 kHz` passam **bit-exatas sem resampling**; fontes em `48/96 kHz` usam resampler **SoXR** (`precision=28`) com dither triangular (`triangular_hp`).
  - Extrai automaticamente a **capa embutida** (ID3 `APIC` / FLAC Picture) ou aceita imagem externa, gerando `.cov` `128×128` 8bpp automaticamente.
- **Botão `Gerar/Atualizar TOC (index.pp)`:**
  - Reconstrói `SD:/PicoPlayer/index.pp` em menos de 1 segundo com hash da pasta, durações exatas (Xing/Info/VBRI), metadados ID3 e **deduplicação automática de capas por SHA-256** (acelerando drasticamente a abertura de álbuns no PS1).

### 3. Aba **Configurações (`config.ini`) & Wallpaper**
- Edita visualmente as cores do tema do **PicoMenu** (`background`, `frame`, `filelist`, `cursor`, `text`), além de sincronizar as chaves `theme`, `opt_overclock`, `opt_edc`, `opt_bootsector`, `save_target`, `rev` e `crc32` bit-a-bit com o **PicoMenu 2.8** (mantendo compatibilidade total com `config.ini` antigos).
- Na versão **`2.6.1`**, adiciona o seletor visual de **Eventos Sazonais (`snow=0|1|2`: Desligado / Natal / Ano Novo)**, preserva `latest=` (ex.: `latest=2.9`) fora do corpo canônico do CRC32, ignora a pasta `/Dumps/` nos scanners de jogos e imagens, e corrige a gravação de `Onde salvar`, layout de botões `Ocidente`/`Ásia` e sincronia do seletor de Tema.
- Permite escolher o idioma do aplicativo (português, inglês ou neerlandês) e o **idioma** do menu (incluindo português do Brasil, `lang = 8`, inglês, `lang = 0`, e neerlandês, `lang = 11`), layout da lista (`Estilo 0` com capa ou `Estilo 1` tela cheia), tempo do **Protetor de Tela (`screensaver`)** e remapeamento dos botões `Abrir`/`Voltar`.
- Converte qualquer imagem para **`SD:/background.raw`** (`320×240` 8bpp, `77.312 B`) e ativa `wallpaper = 1` com um clique.

### 4. Utilitário **Formatar SD** (`MBR + 4 MiB + exFAT / FAT32`)
- Botão dedicado na barra superior (com ícone de escudo UAC) que lista **apenas** cartões SD/USB removíveis (bloqueando discos internos/SO) e solicita permissão de administrador **somente ao confirmar a formatação**.
- Prepara o cartão no padrão recomendado para PicoStation: **MBR (DOS)**, partição alinhada em **`4 MiB` (setor `8192`)**, **`exFAT` (padrão)** ou **`FAT32 LBA`** (incluindo suporte nativo a cartões **acima de 32 GB no Windows** sem depender do limite padrão do sistema), clusters de **`32 KB`** (ou **`64 KB`** em cartões ≥ 128 GB), e verificação automática de `exfatprogs` no Linux ao selecionar `exFAT`.

---

## Como rodar pelo código-fonte (Python)

```sh
cd picomanager
python3 -m venv .venv
source .venv/bin/activate   # Windows: .venv\Scripts\activate
pip install -r requirements.txt
python app.py
```

---

[← PicoPlayer & SoundScope](PicoPlayer.md) | [Índice da Wiki](README.md) | [README principal](../README.md)
