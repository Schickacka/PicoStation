**Português (BR)** · [English](CHANGELOG.en.md) · [Nederlands](CHANGELOG.nl.md)

# Changelog — PicoStation

Todas as mudanças relevantes do ecossistema **PicoStation** (Firmware RP2040, PicoMenu, PicoPlayer e PicoManager) são registradas neste arquivo.

---

## Release 2.9 (2026-12-30)

**Versões incluídas:**
- **Firmware PicoStation (RP2040):** `2.9`
- **PicoMenu (PS1):** `2.8`
- **PicoPlayer (Áudio, Vídeos FMV/MDEC & SoundScope):** `2.4` *(inalterado nesta release)*
- **PicoManager (Desktop):** `2.6.1`

### Destaque — Utilitários de diagnóstico no PS1, Eventos Sazonais e mais de `33 KB` livres
Esta release traz os utilitários de diagnóstico das etapas **4A e 4B** no hub **Ferramentas** (`SELECT`) do **PicoMenu**, reforços de integridade na escrita do cartão SD/Memory Card, salto alfabético `L2`/`R2`, **Eventos Sazonais** (Natal e Ano Novo), tradução completa nos **6 idiomas**, correções de estabilidade no streaming de FMVs e Full Boot em hardware real e atualização do **PicoManager** para `2.6.1`.

### Firmware PicoStation `2.9` (RP2040)
- **Protocolo SDIO `2.9` e pasta `/Dumps/`:** suporte seguro à criação automática e transferência de arquivos em `/Dumps/BIOS` e `/Dumps/MemoryCards`, com validação de estado e ocultação fixa da pasta `Dumps` na listagem raiz de jogos (ao lado de `UPDATE` e `PICOPLAYER`).
- **Integridade de escrita SD e exclusão mútua:** timeout por tempo (`500 ms`) no caminho de escrita e `CTRL_SYNC`, proteção de buffers compartilhados entre Core 0 e Core 1 e invalidação limpa do cache de assets ao iniciar/encerrar sessões SDIO ou abrir a tampa.
- **SRAM, pilha e caminhos em RAM:** pilha do Core 1 ampliada para `4 KB`, remoção de tabelas de *unwind* desnecessárias em RAM, compartilhamento seguro dos buffers SDIO sobre a área de cache de assets (mantendo **heap livre acima de `33 KB`** em `PU-8` e `PU-18`) e caminhos críticos de leitura de setores mantidos em SRAM (`0` desvios para Flash nos loops quentes).
- **Estabilidade de áudio/FMV e Full Boot em hardware real:** alarme dedicado `TIMER_IRQ_0` 100% em RAM para geração de SubQ (sem chamadas à Flash nos loops quentes do Core 0), pulso `SCOR` estável de `5 µs` e temporização rápida em RAM nas rotinas de controle/sled, reinicialização limpa do Full Boot e do barramento I2S (ordem segura dos PWMs após quiesce e timeouts finitos) e fechamento limpo dos arquivos de menu ao montar imagens de disco.

### PicoMenu `2.8`
- **Suíte de Vídeo `240p`/`256p`:** padrões essenciais de calibração (grade/overscan, barras de cor/SMPTE, escala de cinza/PLUGE, checkerboard/nitidez, drop shadow/scroll), detecção automática de modo NTSC/PAL e HUD com legenda clara de todos os botões ativos.
- **Teste de Áudio SPU:** 5 testes independentes (balanço L/R, tom senoidal, varredura sweep, ruído branco e ADSR com 8 vozes), marcador claro de teste ativo, descrição contextual por linha e silenciamento limpo ao sair.
- **Benchmark do CD-ROM:** medição real de streaming contínuo `1×` e `2×`, tempos de seek curto/longo, verificação de integridade e bloco de referência calibrado em hardware real (`PU-8` e `PU-18`).
- **BIOS Dumper:** dump completo dos `512 KB` da BIOS do PlayStation 1 para `SD:/Dumps/BIOS/` com exibição de versão, região e CRC32.
- **Backup, Restauração e Exclusão de Memory Card no SD:** integrados diretamente ao menu de ações do **Gerenciador de Memory Cards**, operando em `SD:/Dumps/MemoryCards/` com validação do diretório antes da gravação e ordem segura de escrita (dados primeiro, diretório por último).
- **Salto alfabético `L2`/`R2` e estabilidade de navegação:** salto rápido por letra na lista de jogos com indicador visível suavemente mesmo segurando o botão, além de priorização limpa de troca de pasta sobre pré-busca de capas após abrir/fechar a tampa.
- **Full Boot e Overclock:** espera pela confirmação (`INT3` + `INT2`) da parada do CD-ROM antes do hard reset, silenciamento de SPU e timers no fallback de soft reset e correção da lista de exceções de overclock sobre o caminho real do jogo.
- **Eventos Sazonais (`snow=0|1|2`) e promoção automática (`latest=2.9`):** `Desligado`, `Natal` (neve + gorro no logotipo, restrito exclusivamente ao modo Natal) e `Ano Novo` (fogos de artifício no fundo do menu). No primeiro boot após atualizar de versões anteriores, `Ano Novo` é ativado automaticamente uma única vez e `latest=2.9` é salvo fora do CRC32; escolhas manuais posteriores são sempre respeitadas.
- **Tradução completa nos 6 idiomas e consistência visual:** `PT-BR`, `EN`, `DE`, `ES`, `FR` e `IT` cobertos em Configurações, Gerenciador de MC, Backup/Restaurar, Vídeo `240p`, Benchmark CD-ROM e Cheats; glifos gráficos padronizados em todo o menu; seta animada restrita a listas reais; rodapés de confirmação unificados nos 4 modais destrutivos.

### PicoPlayer `2.4`
- Mantido sem alterações nesta release (100% compatível com `PicoStation 2.9` e `PicoMenu 2.8`).

### PicoManager `2.6.1`
- **Eventos Sazonais (`snow=0|1|2`) e `latest=2.9`:** novo seletor visual (`0 - Desligado`, `1 - Natal (Neve)`, `2 - Ano Novo (Fogos)`) na aba Configurações e preservação automática de `latest=` fora do CRC32.
- **Compatibilidade com `/Dumps/`:** scanners de jogos e imagens agora ignoram `Dumps/` na raiz do SD, evitando listar dumps de BIOS ou backups `.mcr` como jogos.
- **Correções na aba Configurações:** corrigida conversão de `Onde salvar` (`config.ini no SD` / `Memory Card (Slot 1)`), seleção de layout de botões `Ocidente`/`Ásia` e sincronia entre o seletor de Tema e `theme=` no `config.ini`.

---

## Release 2.8 (2026-12-24)

**Versões incluídas:**
- **Firmware PicoStation (RP2040):** `2.8`
- **PicoMenu (PS1):** `2.7`
- **PicoPlayer (Áudio, Vídeos FMV/MDEC & SoundScope):** `2.4`
- **PicoManager (Desktop):** `2.6` *(inalterado nesta release)*

### Por que o firmware subiu para `2.8`
Durante testes intensivos em hardware real (`PU-8` e `PU-18`), foram diagnosticados e corrigidos bugs críticos que derrubavam o cartão SD durante a troca ou reprodução de vídeos e em sequências específicas de carregamento:
1. **Protocolo SD/SPI em leitura multi-bloco (`CMD18`):** o caminho de erro não enviava `CMD12` de parada, deixando o cartão travado em leitura após uma falha transitória em SPI Mode 0.
2. **Estouro de pilha do Core 1:** a rotina de abertura de imagens de disco alocava seu contexto inteiro na pilha limitada de `2.048 B` do Core 1.
3. **Condição de corrida em ISR de CD-ROM:** a pausa/troca de vídeos podia disparar comando de pausa dentro da interrupção de leitura enquanto o stream era encerrado.
4. **Auditoria contra o decomp da BIOS do PS1:** encontrados e corrigidos desvios de limpeza de estado no Fast Boot, controle da SPU, leitura ISO9660 multi-setor, formatação do Bloco 0 de Memory Card e margem de segurança da pilha do PS1.

Todos os itens foram corrigidos e validados em console real antes do congelamento desta release.

### Firmware PicoStation `2.8` (RP2040)
- **Estabilidade do cartão SD / SPI:**
  - Envio correto de `CMD12` no caminho de erro do `CMD18` e espera segura de busy após a parada;
  - Clock SPI ajustado para `24 MHz`, `MAX_RETRIES` ampliado e `GPIO_SLEW_RATE_FAST` / `12 mA` nos pinos `SCK`, `MOSI` e `CS`;
  - Tentativa automática de reinicialização física do SD em falhas de leitura, contador de erros consecutivos e remontagem segura no reset do console.
- **Orçamento de pilha do Core 1:**
  - Contexto de montagem de imagens movido da pilha do Core 1 para o heap (reduzindo `DiscImage::load()` de `3.088 B` para `64 B` e `fileopen()` de `568 B` para `64 B`).
- **Performance:**
  - Cache da última trilha acessada na leitura de setores do SD (resetado corretamente ao carregar ou desmontar imagens).

### PicoMenu `2.7`
- **Hub `Ferramentas` (`SELECT` na tela principal):**
  - Centraliza **Gerenciador de Memory Cards**, **Diagnóstico de Controles**, **Informações do Sistema**, **Atualizador do Sistema (BOOTSEL)** e **Créditos**;
  - Navegação padronizada em todas as telas com `○` para voltar e atalho único sem duplicação em Configurações.
- **Gerenciador de Memory Cards (estilo BIOS + Game ID dinâmico do SD):**
  - Detecção automática de inserção/remoção (**hot-plug**) com limpeza imediata do slot ao remover o cartão;
  - Cópia multi-bloco com **realocação automática de blocos livres** no destino (comportamento fiel à BIOS original do PS1), sem sobrescrever saves existentes;
  - Movimentação atômica entre slots, **seleção múltipla com `□`** e suporte a **Protetor de Tela** e **modo neve**;
  - Formatação completa do Bloco 0 gravando a *Broken Sector List* (frames `16..35`) e a cópia de backup do cabeçalho `'MC'` (frame `63`);
  - Montagem dinâmica por Game ID de qualquer imagem `.cue` do cartão SD (para `OpenWirelessMC`, `MemCard PRO`, `SD2PSX` e compatíveis), com opção fixa **Memory Card do PicoStation** (`PICO-00001`) no topo da lista, navegação `[D] ..` funcional para subir diretórios e setas de rolagem simétricas (`5 px`);
  - Ajustes de contraste no tema claro **PSone**.
- **Diagnóstico de Controles (estilo BIOS):**
  - Correção de timing/máquina de estados `SIO0` para estabilização completa com **controles originais Sony** (além de adaptadores sem fio como 8BitDo e BlueRetro);
  - Layout fiel à BIOS com exibição de todos os botões digitais, eixos analógicos (posição X/Y, mín./máx., drift), alternância Digital/Analógico e acionamento independente dos dois motores de vibração (inclusive em modo digital);
  - Suporte a Protetor de Tela e modo neve.
- **Auditoria BIOS & estabilidade geral:**
  - Fast Boot aguarda confirmação da parada do drive, limpa IRQs de CD-ROM, silencia canais/volume da SPU e zera timers antes de entregar o controle ao jogo;
  - Leitura ISO9660 do diretório raiz agora percorre múltiplos setores (até 16) e é case-insensitive / tolerante a espaços e `;1` (assim como a leitura de `SYSTEM.CNF`);
  - Proteção de pilha do PS1 definida em `_heapLimit = 0x801F4000` (`48 KB` reservados até `$sp`), mantendo folga saudável em transições Música → Capas → Vídeos.

### PicoPlayer `2.4`
- **SoundScope fiel à BIOS e sem tearing:**
  - Operação dedicada em `320×240p` NTSC / `320×256p` PAL com dois buffers estritamente disjuntos (preservando a UI do PicoPlayer em `640×480i`);
  - Limpeza de framebuffer (`GP0(02h)`), flush do cache de textura (`GP0(01h)`), reset de janela de textura/máscara (`GP0(E2h)`/`GP0(E6h)`) e feedback fatiado sem UV wrap — eliminando borrão acumulado, saturação e listras pretas no hardware real;
  - Espera de borda fresca de VBlank mantendo `60 fps` nos padrões rápidos e eliminando tearing horizontal (incluindo os padrões `12` e `24`);
  - Captura de áudio SPU alinhada à metade ativa com timeouts de segurança, tabelas trigonométricas exatas e proteção de combinação `× + ↑/↓`.
- **Vídeos FMV/MDEC:**
  - Correção da condição de corrida ao pausar/trocar streams, eliminando travamentos e quedas do cartão SD em qualquer imagem de disco.

### PicoManager `2.6`
- Mantido sem alterações nesta release (compatível com `PicoStation 2.8`, `PicoMenu 2.7` e `PicoPlayer 2.4`).

### Próximos passos (Roadmap — Etapa 4A)
Para o próximo ciclo de desenvolvimento estão planejados novos utilitários de bancada integrados ao menu **Ferramentas**:
- Salto alfabético `L2`/`R2` na lista principal de jogos;
- Mini-suíte de calibração/teste de vídeo `240p`;
- Teste de áudio SPU (canais E/D, tons e varredura);
- Benchmark / diagnóstico de leitura CD-ROM ↔ PicoStation.

---

## Release 2.7.1 / 2.7
- **PicoStation 2.7:** montagem do SD reforçada no cold boot (até 5 tentativas + SPI Mode 0 + `CMD0` até 8 vezes), detecção de tampa aberta (`Pin::DOOR`) e hot-swap de SD sincronizado (`EXTENDED_SD_REMOUNT`).
- **PicoMenu 2.6:** modal de tampa aberta, tela `"Nenhum cartão SD."`, ocultação/bloqueio de `□ PicoPlayer` sem SD, bloqueio de gravação em `.ini` sem SD, save no Memory Card (`BIPICO-00001`) com ícone Raspberry colorido e navegação por `←/→` em Configurações.
- **PicoPlayer 2.2:** interrupção segura de áudio/vídeo/protetor de tela ao abrir a tampa e fallback sem SD em PT-BR.
- **PicoManager 2.6 / 2.5:** seletor de tema do PicoPlayer e utilitário **Formatar SD** (`MBR + 4 MiB + exFAT / FAT32`).
