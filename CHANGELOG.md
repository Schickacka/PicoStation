# Changelog — PicoStation

Todas as mudanças relevantes do ecossistema **PicoStation** (Firmware RP2040, PicoMenu, PicoPlayer e PicoManager) são registradas neste arquivo.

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
