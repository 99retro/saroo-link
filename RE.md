# SAROO — engenharia reversa para o "SAROO Link"

Data: 12/12/2026. Fontes: código aberto `tpunix/SAROO` (master `aaf0988`, 05/12/2026), binários oficiais
`firm_v0.9.rar` (12/02/2026), esquema `HW/ssmaster_v2.PDF` (V1.3) e o estado USB do Mac com o cartucho ligado.

Legenda: **[O]** observado (código, binário ou medição) · **[I]** inferido · **[?]** não verificado.

## 1. Estado ao vivo (Mac ↔ micro-USB)

- **[O]** O SAROO não enumera. O único aparelho USB novo é o Billboard VIA `2109:0100`, que é do dock/monitor.
- **[O]** O `mcuapp.bin` v0.9 (62.528 bytes, sha256 `5dc0f912fda00011…`) não tem pilha USB: a tabela de vetores só
  usa EXTI1 (IRQ do FPGA), DMA1_Stream1, SDMMC1, UART4 e TIM6. O vetor do OTG_FS aponta para o handler padrão.
- **[O]** O autor confirma: "There has a usb port but no plan to use it" (issue #2 do repositório).
- **[O]** Portas USB-C do Mac no momento da análise (registro de E/S): porta 1 = monitor (só DisplayPort),
  porta 3 = adaptador de vídeo (é dele o Billboard), **porta 2 = nada detectado no pino CC**
  (`ConnectionActive = No`, `IOAccessoryDetect = No`). Ou o SAROO está numa USB do monitor/adaptador (só energia,
  sem dados), ou o cabo não se apresenta ao Mac. Para o teste: cabo **direto na porta livre do Mac** e conferir
  se o LED do SAROO acende.
- **[O]** As constantes do código-fonte batem com o `ssfirm.bin` v0.9 distribuído: gancho `0x0600090C` e opcode
  `d401442b` em `0x020065F8`, `SS_CMD`/`SS_ARG` (12 usos cada), TMPBUFF `0x220C7000`, vetor do first-read
  `0x06002270`. O binário termina em ~`0x02076396`.
- Conclusão: a porta só entrega energia até o nosso firmware estar no cartão SD; sondagem ao vivo por USB é
  impossível antes disso (sem DFU, sem pilha USB).

### Bancada de 12/12/2026 (SAROO fora do Saturn, firmware de teste no cartão)

- **[O]** Cartão SD dele: `mcuapp.bin`, `ssfirm.bin` e `update/SSMaster.rbf` idênticos bit a bit ao firm_v0.9 oficial.
  Cópia de segurança em `~/Documents/Backups/saroo-sd-2026-12-12/`; no cartão o original ficou como `mcuapp.orig.bin`.
- **[O]** **A V1.37B liga pela micro-USB**: com cabo USB-A os LEDs acenderam e o LED vermelho (PC13) passou a seguir
  o nosso firmware. Logo D7 existe, o bootloader carrega o `mcuapp.bin` do cartão e o nosso código roda.
- **[O]** O primeiro cabo USB-C↔micro-USB não acendia nada (nem detecção no pino CC); depois passou a acender e o
  Mac marca a porta 2 com `TransportsActive = ("CC")`, **sem USB2**.
- **[O]** Nenhum cabo fez o Mac registrar conexão de dados: `kPortStatConnectCount` das três portas parado
  (23 / 81 / 6) e nenhuma falha de enumeração. Ou seja, o Mac nunca viu o D+ subir.
- **[O]** Do lado do firmware a pilha está certa no papel: modo dispositivo forçado, B-valid forçado (sem leitura de
  VBUS, PA9 solto), VBDEN desligado, PHY FS ligado, `tusb_init()` retorna (o relógio de 48 MHz existe).
- **[O]** Erro meu no v2/v3: o handler `OTG_FS_IRQHandler` sumiu na reescrita do LED; a primeira interrupção USB
  cairia no handler de pânico. Não explica o D+ parado, mas quebraria a enumeração. Corrigido no v4.

### Sonda ao vivo pela micro-USB (12/12/2026, firmware de teste v4) — **funcionou**

O SAROO enumera no Mac como CDC `1209:0001` "SAROO USB test / Generic CDC", número de série = UID do chip
(`343934363133510A00510039`), porta `/dev/cu.usbmodem*`. Tudo abaixo foi lido com `tools/saroo.py`.

- **[O] Causa do "não enumera":** o bootloader liga `USBREGEN` (`PWR_CR3 |= 0x03000000`; no dump está em
  `0x08000672`, `orr.w r3, r3, #0x3000000`). No LQFP100 não há pino VDD50USB, o regulador fica sem entrada e o D+
  nunca sobe. Com `USBREGEN` desligado enumera na hora. Reproduzido duas vezes: após reiniciar, a porta volta em
  11,6 s, logo depois da primeira troca automática do regulador (10,5 s), com `PWR_CR3 = 0x05000042`
  (USB33DEN + USB33RDY, USBREGEN = 0). O v5 já desliga no início.
- **[O]** O cabo USB-C↔micro-USB tem dados (`host_on_lines=1`). Os testes anteriores falharam pelo regulador e,
  no v2/v3, pelo handler de interrupção que eu tinha apagado.
- **[O] Chip:** `DEVID 0x450`, `REVID 0x2003` (revisão V), encapsulamento LQFP100 (`SYSCFG_PKGR = 0`), flash
  declarada 128 KB. **Sem proteção de leitura** (`FLASH_OPTSR_CUR = 0x1BC6AAF0`, RDP = `0xAA`, nível 0).
  Leituras em `0x08020000`–`0x081FFFFF` devolvem `0xFF` sem BusFault: o chip responde nos 2 MB.
- **[O] Bootloader original baixado da flash:** 131.072 bytes lidos, 26.720 usados, sha256 `253a64da5348a30e…`,
  MSP `0x20008F90`, reset `0x080002AD`, strings `/SAROO/mcuapp.bin`, `/SAROO/update/mcuboot.bin`,
  `/SAROO/update/SSMaster.rbf`, "MCU update OK!". Guardado em
  `~/Documents/Backups/saroo-sd-2026-12-12/live/bootloader_flash_08000000.bin`. Bate com o código-fonte.
- **[O] FPGA:** `0x60000000 = 0x5253` ("SR"), `0x60000002 = 0x1205` → HW 1.2, **bitstream 0.5** (de 11/2023).
  O código atual é `0x1207`; faltam a correção de acesso simultâneo ao HIRQ (`0x1206`, 01/2026) e as mudanças de
  12/2026. O `SSMaster.rbf` do cartão nunca foi aplicado (o firmware original só grava por comando no console
  serial e apaga o arquivo depois). `SS_CTRL = 0x0100`, `0x60000016 = 0xF0DF`.
- **[O] SDRAM pelo FPGA funciona fora do Saturn:** escrita e leitura conferem em `0x61000000` e `0x61FFFFFC`;
  `0x62000000` relê `0x12055253` (a janela dá a volta para os registradores). `FMC_BCR1 = 0x8000B05B`,
  `BTR1 = 0x00020612`; o controlador SDRAM do MCU está no valor de reset (a SDRAM é do FPGA, como no esquema).
- **[O] Relógios e periféricos deixados pelo bootloader:** `RCC_CR = 0x0F03F027` (HSE, PLL1/2, HSI48 prontos),
  `AHB1ENR = 0x08000003` (DMA1/2 + OTG_FS), `AHB3ENR = 0x00011001` (MDMA, FMC, SDMMC1),
  `APB1LENR = 0x0008C011` (TIM2, TIM6, SPI2/3, UART4). UART4 ligada com `BRR = 100`.
  GPIOA `MODER = 0x2AA00000` (só PA10–PA14 em função alternativa).
- **[O] Núcleo USB:** Synopsys 3.30a (`GSNPSID 0x4F54330A`), `GOTGCTL = 0x04C900C0` (B-valid forçado),
  `GCCFG = 0x00010000`, full speed. CRS travado no SOF (trim 27).
- **[I]** V1.37B × esquema V1.3: tudo que foi lido (pinos USB, LED em PC13, FSMC, SDRAM pelo FPGA, HW 1.2 no FPGA)
  bate com o esquema; nenhuma diferença apareceu no lado do MCU.

### Fatia 1 feita na bancada (12/12/2026): firmware ORIGINAL + porta USB, instalado no cartão

Tudo abaixo rodou no cartucho dele e está instalado no cartão (`/SAROO/mcuapp.bin` = original + gancho,
sha256 `aff8a0117754baae…`; `/SAROO/mculink.bin` 19.232 bytes; `/SAROO/mcuapp.orig.bin` intacto).

- **[O] Método, sem portar o firmware para GCC:** o `main_task` do original (`0x85FC`) faz `sdio_init`, monta o
  cartão e chama `saturn_config` em `0x8616`. Esse `bl` passa a apontar para um gancho colocado no fim livre do ITCM
  (`0xF440`, a imagem original termina exatamente ali). O gancho usa o `f_open`/`f_read`/`f_close` do próprio original
  para carregar `/SAROO/mculink.bin` em `0x38000000` e chama a entrada do módulo; depois segue para `saturn_config`.
- **[O] Onde o módulo mora:** SRAM D3 (`0x38000000`, 64 KB). O original usa DTCM, AXI (`0x24000000`–`0x2407D000`:
  setores, blocos do CD, GIF) e D2 (`0x30000000`, `0x30020000`: fila da UART e áudio). D3 fica livre.
- **[O] Como o módulo roda:** pega o vetor do OTG_FS (vago no original; a tabela está no ITCM, que é RAM) só para
  enfileirar eventos, e cria uma thread no RTX do original (`osThreadNew`), prioridade 16, pilha própria de 8 KB.
  USB e comandos rodam nessa thread; por isso dá para usar o FatFs do original, cujo driver de SD espera em semáforo.
- **[O] Verificado ao vivo:** o original roda inteiro ao lado (SysTick do RTX ligado; interrupções 7, 12, 49, 52 e 54
  dele ativas mais a 101 nossa; `ssfirm.bin` carregado na SDRAM, idêntico ao arquivo; estado do bloco de CD nos
  registradores `0x60000018`–`1E`). Arquivo lido do cartão pelo cabo confere com o backup; arquivo gravado pelo cabo
  confere na releitura; depois de `reboot` o bootloader real carrega tudo do cartão e a porta volta em ~4 s.
- **[O] Pegadinhas que custaram tempo:** (1) o bootloader entrega o app com interrupções ligadas e o original nunca
  as liga; quem imita o bootloader tem de fazer o mesmo, senão o RTX morre no primeiro SVC. (2) `USBREGEN` (acima).
  (3) O macOS leva até ~25 s para recriar a porta quando o dispositivo some e volta sem desconectar direito.

Endereços no `mcuapp.bin` v0.9 (sha256 `5dc0f912…`), achados por desmontagem e conferidos contra o código-fonte:

| Função | Endereço | Função | Endereço |
|---|---|---|---|
| `main_task` | `0x85FC` | `saturn_config` | `0xADB8` |
| `f_open` | `0x3B14` | `f_read` | `0x3E5C` |
| `f_write` | `0x41F4` | `f_close` | `0x3874` |
| `f_lseek` | `0x38A8` | `f_sync` | `0x401A` |
| `f_unlink` | `0x410A` | `f_opendir` / `f_readdir` | `0x3DC4` / `0x3FCE` **[I]** |
| `fs_lock` / `fs_unlock` | `0x56B8` / `0x5728` | `printk` | `0xA47C` |
| `osThreadNew` | `0x9AC4` | `osDelay` | `0x8F44` |
| `osSemaphoreNew` / `Acquire` / `Release` | `0x9A30` / `0x99DC` / `0x9A54` | `led_event` | `0x78E4` |
| `device_init` | `0xE078` | `sdio_init` | `0xB838` |

Outros fatos do binário: vetores usados = 7 (EXTI1), 12, 49, 52, 54; `SystemInit` do app só ajusta prioridades e
VTOR (relógios e `USBREGEN` são só do bootloader); FatFs com `FF_FS_TINY`, exFAT, LFN estático, **não reentrante**
(por isso a trava); tick do RTX = 10 ms; pilha principal 1 KB, threads 4 KB.

## 2. Hardware (esquema V1.3; a placa dele é V1.37B **[?]** diferenças)

| Item | Fato |
|---|---|
| MCU | STM32H750VB: 128 KB de flash (bootloader), ITCM 64 KB, DTCM 128 KB, AXI 512 KB, D2 288 KB, D3 64 KB |
| FPGA | EP4CE6 (6.272 LEs), configura sozinho pela flash U8 (SST25VF080B) |
| SDRAM | 64 MB; o MCU vê uma janela de 16 MB em `0x61000000` (banco em `ST_CTRL[11:10]`) |
| J1 micro-USB | D−→PA11, D+→PA12, ID→PA10. VBUS → diodo D7 → trilho de 5 V. PA9 solto: **sem leitura de VBUS** |
| J2 | UART4 de debug (PB8/PB9, 1.048.576 baud) + SWD. Sem pinos soldados |
| J3 | JTAG do FPGA (única recuperação de um bitstream ruim) |
| BOOT0 | Preso no GND. **Não existe DFU por USB**; todo código entra pelo SD |
| IRQ para o Saturn | AIRQ (CN1 B53) ← FPGA T15. Hoje = `HIRQ & HMSK` do CD block emulado, só com `cdc_en=1` |
| IRQ FPGA→MCU | Uma linha (PB1/EXTI1): comando CD, comando `SS_CMD`, limiares da FIFO |
| Sobras | FPGA: ~27 bolas sem rota, `ST_GPIO3` (PB2) ligado e sem uso. MCU: PA0-2, PA8, PA9, PB0, PB10, PB14, PC0-3 |

**Energia (igual à lição do PS1):** o VBUS do cabo alimenta o trilho de 5 V do cartucho. Com o Saturn desligado e
um host mandando 5 V, essa tensão volta para o console pelo slot. Regra: ESP32 com o pad `USB-OTG` **aberto**
(não manda 5 V) e o SAROO alimentado só pelo Saturn. Como não há leitura de VBUS, o USB funciona sem os 5 V
do cabo **[I]** — o firmware de teste já força a sessão válida (`CFG_TUD_VBUS_DETECT_HW 0`).

## 3. Boot e instalação — tudo pelo cartão SD

1. **[O]** Bootloader (flash interna) sobe relógios (CPU 400 MHz), FMC, SD, espera o FPGA e copia
   `/SAROO/mcuapp.bin` para `0x00000000` (ITCM) **sem checar tamanho**; pula para lá.
2. **[O]** O app copia `/SAROO/ssfirm.bin` para a SDRAM (`0x61000000` = `0x02000000` no Saturn). O Saturn dá boot
   nele como cartucho (cabeçalho "SEGA SEGASATURN", entrada `0x02000F00`).
3. **[O]** Atualizações: `/SAROO/update/mcuboot.bin` regrava o bootloader; `/SAROO/update/SSMaster.rbf` regrava a
   flash do FPGA (o MCU escreve por bit-bang no registrador `0x60000016`, **através do FPGA em execução**).

Consequências:
- Trocar `mcuapp.bin`/`ssfirm.bin` é reversível (basta copiar o original de volta).
- **O app oficial usa 62.528 de 65.536 bytes do ITCM.** USB serial (~12 KB) não cabe. Solução já usada por
  terceiros (`mcura.bin`, seção 6): o app carrega um segundo binário do SD para outra RAM e chama por uma tabela.
  RAM livre nos fontes **[I]**: D3 SRAM `0x38000000` (64 KB) e D2 acima de `0x30020000`.
- Bitstream ruim só volta por JTAG. FPGA fica por último.

## 4. Mapa visto pelo Saturn

| Endereço | O quê |
|---|---|
| `0x02000000`–`0x02FFFFFF` (CS0) | SDRAM, sempre. Firmware+fonte até ~`0x02074400`; IMGINFO `0x02080000`; SYSINFO `0x020A3000`; SAVINFO `0x020A4000`; TMPBUFF `0x020C7000` |
| `0x02400000`–`0x027FFFFF` | RAM cart do jogo (1M/4M) |
| `0x02800000`–`0x02FFFFFF` | 8 MB livres ("Free Space" no FPGA) — lugar para caixas de correio e código residente |
| `0x04000000` (CS1) | SDRAM alta (commit de 05/12); ID de RAM cart em `0x04FFFFFE` |
| `0x05800000`+ (CS2, A14:12=`000`) | CD block emulado: FIFO, HIRQ, HMSK, CR1-4/RESP1-4 |
| `0x05807000`+ (CS2, A14:12=`111`) | Registradores SAROO: ID "SR", versão, `SS_CTRL` +04, status +08, timer 1 MHz +0C, **`SS_CMD` +10, `SS_ARG` +14** |
| `0x05895000` (CS2, A14:12=`101`) | **Livre** — é onde fica o UART do NetLink. O FPGA só compara 3 bits de endereço |

(Somar `0x20000000` para os espelhos sem cache usados no código.)

### Canal Saturn → MCU que já existe

`SS_ARG = x; SS_CMD = n; while(SS_CMD);` → IRQ no MCU → `ss_cmd_handle()` → resposta em `SS_ARG`, `SS_CMD = 0`.
Dados grandes passam pelo TMPBUFF (SDRAM compartilhada). Comandos atuais: 01 printf, 02/03 listar/montar imagem,
04/05 atualização, **06/07 ler/gravar qualquer arquivo do SD**, 08 binários, 09-0C saves, 0D/0E menu, 40/41 ST-V.
Números de `0x20` a `0x3F` estão livres para a rede. **Não precisa mexer no FPGA para ter um canal de bytes.**

Não existe o caminho inverso (MCU acordar o Saturn): só pelo HIRQ emulado. O Saturn tem de perguntar.

## 5. Firmware do lado Saturn (SH-2)

- **[O]** Fica mapeado e chamável em `0x0200xxxx` durante o jogo, mas **nada roda por frame**.
- **[O]** Início do jogo: lê o IP.BIN, imita o boot da BIOS, intercepta o "first read" (`read_1st`) e aplica
  `patch_game()` com o jogo já na RAM e antes de executar. É o ponto de instalação de qualquer gancho.
- **[O]** Residentes hoje: biblioteca de save (BUP) redirecionada, troca de relógio, vetor do CD player.
- **[O]** Existe um gancho de interrupção pronto e **sem uso**: `CHEAT_patch()` troca o código da BIOS em
  `0x0600090C` por um salto para `RUN_CHEAT()`. Base natural para cheats e para o amostrador de RAM.
- **[O]** Debug: shell pelo SCI do SH-2 e ponte de console pelo MCU (`to_stm32`), com breakpoint UBR que para o jogo.
- **[O]** Identificação: o MCU lê o ID do jogo da imagem (`get_gameid`) e tem o arquivo inteiro → calcula o hash.
- **[O]** Nada desenha na tela durante o jogo (texto/VDP2 só no menu).

## 6. O que já existe por aí (verificado no GitHub em 12/12/2026)

| Projeto | O que faz | Serve para nós |
|---|---|---|
| `liquid-wq/raw-turn` 1.0.0 | RA no Saturn real: patch no v0.9, lê a RAM por frame, manda pela UART J2 (solda) para um programa Windows. Softcore. Tem save state. Fonte legível, **não é livre** | Prova que funciona; não copiar código |
| `Zach-Houston/SAROO-custom` (11/12/2026, **GPL-3**) | Gancho nos vetores de VBlank (0x40/0x41) lê uma lista de endereços e grava só o que mudou num anel na SDRAM; `mcura.bin` roda o rcheevos no MCU. **Offline**: nada vai para o site | Gancho + formato lista/log + truque do módulo: reaproveitáveis |
| `martinx72/SAROO_Firmware` (05/2026) | Motor de cheats `.scht` com código residente | Referência para cheats |
| NetLink | Emuladores (Kronos/Yabause) fazem modem Hayes sobre TCP. No console real só com modem de verdade + DreamPi. **Ninguém emulou no cartucho** | Referência do UART e dos comandos AT |

Ninguém usa a micro-USB, Wi-Fi ou envia conquistas para o site sem solda. É exatamente o espaço do Link.

## 7. RetroAchievements — dados que o cliente precisa

- Console 39. Endereço RA `0x000000–0x0FFFFF` = RAM baixa (`0x00200000`); `0x100000–0x1FFFFF` = RAM alta (`0x06000000`).
- Hash = MD5 dos primeiros 512 bytes do setor 0 da trilha 1 (começa com "SEGA SEGASATURN ").
- Cliente: `rc_client` + HTTP próprio + User-Agent único. Hardcore só depois de aprovação; começa em softcore.
- **[?]** Ordem dos bytes dos conjuntos frente à memória big-endian real: conferir com um conjunto de verdade.

## 8. Arquitetura proposta: SAROO Link (mesmo padrão do SC64 Link / PS1 Link)

```
Saturn ──A-bus── FPGA ──FMC── STM32 (SAROO) ──micro-USB (CDC)── ESP32-S3 (host, pad aberto) ── Wi-Fi
  │  gancho de VBlank: lista de endereços → log na SDRAM           │ rc_client, web, MQTT/HA, NetLink TCP
  └─ SS_CMD 0x20+: rede para o menu/homebrew
```

| Fatia | Entrega | Mexe em | Risco |
|---|---|---|---|
| 0 | USB vivo: SAROO vira serial no Mac; monitor `rd/wr/dump` extrai o bootloader e lê o FPGA ao vivo | `mcuapp.bin` de teste (pronto, 18,8 KB) | baixo, reversível |
| 1 | Firmware real + módulo `mculink.bin` (TinyUSB CDC + protocolo em quadros): estado, jogo atual, arquivos do SD (jogos, capas, saves), log do `printk`, reinício, atualização do firmware pelo Wi-Fi | MCU (porta para GCC: fontes já são estilo GNU; falta RTX5/startup/linker) | médio |
| 2 | ESP32: host USB, página web, MQTT/Home Assistant, backup de saves (`SS_SAVE.BIN`, `SS_MEMS.BIN`) | ESP32 (base do sc64-link) | baixo |
| 3 | **RetroAchievements online**: gancho de VBlank + lista/log na SDRAM; o MCU repassa pela USB; `rc_client` no ESP32 fala com o site. Aviso de conquista: som por cima do CD e celular/web | `ssfirm.bin` + MCU + ESP32 | médio (jogos que trocam o VBR ficam de fora) |
| 4 | Rede para o lado Saturn: `SS_CMD` de socket (abrir/enviar/receber) → menu com hora por NTP, saves na nuvem, download de capas; base para homebrew online | `ssfirm.bin` + MCU | baixo |
| 5 | **NetLink**: UART 16550 em `0x25895000` no FPGA (FIFO em M9K, IRQ somada ao AIRQ); MCU faz o modem Hayes; `ATD` vira conexão TCP pelo ESP32 (compatível em ideia com Kronos/Yabause) | FPGA + MCU + ESP32 | **alto** |
| 6 | **Emuladores no cartucho** (o "RetroArch" possível): núcleos NES/GB/SMS/PCE rodando no STM32, Saturn como tela, controle e som | MCU + `ssfirm.bin` | médio-alto |
| extra | Cheats, save state, depurador remoto (breakpoint + memória pelo Wi-Fi), lançar jogo pelo navegador | vários | — |

Vazão: USB full-speed dá ~1 MB/s; o log do gancho tem no máximo 1.500 registros × 8 bytes por frame. Sobra.

### Peça por peça contra o PS1 Link (o padrão)

| PS1 Link | No Saturn com SAROO |
|---|---|
| `patcher/` grava um instalador em cada imagem de disco | **Não precisa.** O firmware do SAROO já intercepta o first-read (`read_1st`) de todo jogo; o agente entra ali, sem tocar nas imagens |
| Instalador diz ao Link qual é o jogo (hash) | O MCU lê os 512 bytes do setor 0 da imagem e manda pela USB; o ESP32 faz o MD5 |
| Agente de 3 KB na memória do kernel, 1×/frame, manda só os bytes que mudaram | Agente em SDRAM do cartucho (`0x02800000+`, 8 MB livres), chamado pelos vetores de VBlank; log de mudanças num anel na SDRAM |
| Cartão de memória repassa (1 comando novo no sd2psXtd) | Módulo `mculink.bin` no STM32 repassa anel ↔ USB CDC |
| Link (ESP32) espelha a memória, roda rcheevos, envia a conquista | Igual: `firmware/` do ps1-link (`link_core.h`, `live.cpp`, `ra.cpp`) com console 39 e o mapa da seção 7 |
| Balão desenhado na TV pelo agente | **[?]** Pesquisa: sprite extra na lista do VDP1 ou camada do VDP2 durante o VBlank. Plano B certo: som + página/celular |
| Saves pelo navegador | Mais fácil: o MCU tem FatFS; `SS_SAVE.BIN`/`SS_MEMS.BIN` saem por um comando de arquivo |
| Página web pixel art, 8 idiomas, MQTT/HA, case, site com instalador | Mesmo kit, com a identidade do Saturn |
| Pad `USB-OTG` aberto | Igual (seção 2) |

### "RetroArch" e "mentir" no pedido

Confirmado por ele em 12/12: era ditado de **RetroAchievements** e **NetLink**. Mesmo assim, explorei a leitura literal.

**RetroArch em si não roda no Saturn** (não existe port; SH-2 de 28 MHz e 2 MB de RAM não sustentam o frontend).
Mas o cartucho tem um processador muito mais forte que o console, e isso abre um caminho real:

- **[O]** O STM32H750 é um Cortex-M7 a 400 MHz com 1 MB de RAM interna e 64 MB de SDRAM.
- **[O]** O `SAROO-custom` já faz o MCU decodificar vídeo AVI 320×240 e o Saturn só exibir, com o som saindo pela
  fila de CD-áudio (`fill_audio_buffer`). O módulo de vídeo é um binário à parte (`mcuvideo.bin`) em AXI SRAM.
- **[I]** O mesmo caminho serve para **emuladores rodando no MCU**: o núcleo desenha na SDRAM, o Saturn copia para o
  VDP2, o controle vai do SMPC para a caixa de correio, o som pela fila de CD-áudio. O Game & Watch da Nintendo
  (STM32H7B0, mais fraco) roda NES, Game Boy/Color, PC Engine e Mega Drive pelo projeto retro-go, então NES/GB/
  Master System/PC Engine no SAROO é plausível. **[?]** Custo da cópia de quadro pelo barramento e latência do som.
- Vira a **fatia 6**: "núcleos" como módulos `mcu<nome>.bin` + um app Saturn de exibição, ROMs em `/SAROO/ROMS/`.
  As conquistas desses núcleos também passam pelo Link (a memória emulada já está no MCU, sem gancho).

**Cheats** (o que o RetroArch chama de cheats): o gancho `0x0600090C` já está no `ssfirm.bin` v0.9, sem uso. Com o
Link, os códigos entram pela página web por jogo, vão para a SDRAM e o gancho aplica a cada interrupção. O formato
`.scht` do `martinx72/SAROO_Firmware` é a referência. Em modo hardcore do RetroAchievements, cheats ficam desligados.

**Save state**: o `raw-turn` prova que dá (L+R+Baixo, pausa de alguns segundos, sem som/CD no estado). Extra.

## 9. Pontos em aberto

1. ~~V1.37B × esquema V1.3~~ resolvido em 12/12: liga pela micro-USB, enumera, FPGA `0x1205` (seção 1).
   Novo: decidir se atualizamos o FPGA dele para `0x1207` (gravação passa pelo FPGA vivo; se falhar, só JTAG).
2. USB funcionando com o cartucho **dentro do Saturn ligado** e host sem 5 V (no PS1 funcionou).
3. Interrupção do NetLink: **o pino não escolhe o número** (pesquisado em 12/12, ver seção 10). O SCU tem uma só
   entrada de interrupção do barramento A (AIRQ, pino B53 do cartucho), dividida com o bloco de CD, e descobre
   qual das 16 externas é num "ciclo de reconhecimento" em que o dispositivo põe 16 bits no barramento. O NetLink
   quer a externa 12 (vetor `0x5C`); o HIRQ do CD é a externa 0 (`0x50`). O FPGA do SAROO não responde a esse ciclo.
   Programa de NetLink que lê o UART por consulta funciona sem isso; o que depende da interrupção só com o FPGA
   respondendo ao ciclo, e a forma desse ciclo não está documentada (precisa de captura com analisador lógico).
4. Ocupação real do FPGA e folga de tempo: precisa compilar no Quartus (x86; no Mac só por VM/Docker).
5. Bitstream novo carrega sem desligar? E o barramento em `0x25895xxx` — hoje o cartucho solta lixo ali nas leituras.
6. `0x02800000+` livre de fato com jogos de RAM cart/ROM cart.
7. Latência tolerada pelos jogos NetLink sobre TCP.

## 10. Fatia 2 (12/12/2026): RetroAchievements — identificação online feita, agente e cliente prontos

Tudo abaixo foi feito com o firmware original + módulo rodando, cartucho fora do Saturn, cabo no Mac.

**Jogos do cartão identificados no RetroAchievements pelo cabo** (`tools/saroo.py ra`): o módulo ganhou `ls <pasta>`
e `fread <off> <len> <arquivo>` (FatFs original: `f_opendir 0x3DC4`, `f_readdir 0x3FCE`, `f_closedir 0x3892`,
`DIR` = 0x50 bytes, `FILINFO` = 0x120 bytes com tamanho em +0, atributo em +12, nome em +26). O Mac lê os 512
primeiros bytes de dados do setor 0 da trilha 1 de cada jogo (deslocamento 16 em imagem de 2352 bytes), tira o MD5
e pergunta ao servidor (`dorequest.php?r=gameid&m=<md5>`, sem conta). Resultado no cartão dele: 35 pastas,
34 imagens lidas, **23 reconhecidas** (ex.: NiGHTS = RA 14527, Sonic R = 14549, Daytona USA = 14555,
Virtua Fighter 2 = 14565, Castlevania SotN = 14514). As 11 não reconhecidas têm cabeçalho diferente do cadastrado
(o MD5 inclui o código de região, então imagem com região trocada não bate). `KOF '95` tem só a ROM do cartucho.
`.cue` apontando arquivo que não existe na pasta (aconteceu) cai para a primeira imagem da pasta.

**Agente do lado Saturn sem tocar no `ssfirm.bin` do cartão** (`ss-agent/`):
- O `ssfirm` v0.9 roda no lugar, na SDRAM (`0x02000000` = MCU `0x61000000`), e o MCU escreve nessa SDRAM.
- Endereços do v0.9 (conferidos no desmonte): `read_1st` `0x020062B4` chama `patch_game` `0x020073CC` por um literal
  em **`0x02006344`**; `CHEAT_patch` `0x020065D8` instala o desvio da BIOS em `0x0600090C` → `RUN_CHEAT`
  `0x020065A8`, que chama o ponteiro `CHEAT_ADDRES` (`0x0201731C`) a cada interrupção despachada pela BIOS.
- O agente (152 bytes de SH-2, `ss-agent/agent.S`) vai para a SDRAM livre em `0x02F00000` (MCU `0x61F00000`; o mapa
  do FPGA dá `0x02800000–0x02FFFFFF` como livre). O literal passa a apontar para `launch`, que chama o
  `patch_game` verdadeiro, guarda o tratador que o jogo já tivesse, põe o agente em `CHEAT_ADDRES` e chama
  `CHEAT_patch`. Só RAM: some ao desligar.
- Protocolo (bloco de controle em `+0x400`, tudo big-endian): o lado MCU escreve a lista `(endereço, tamanho)` em
  `+0x1000` e incrementa `REQ`; na interrupção seguinte o agente copia as faixas para `+0x2000` e responde
  `DONE = REQ`. Parado custa 7 instruções por interrupção. `BUSY` evita cópia dentro de cópia (interrupção aninhada).
- Teste: `make -C ss-agent` monta com binutils SH num contêiner e **roda o código de máquina real** no `qemu-sh4eb`
  com rotinas falsas nos endereços do ssfirm (18 conferências: cópia, pedido repetido, ocupado, instalação com e
  sem tratador anterior). Passa; trocando um valor esperado, falha na conferência certa.
- Na placa real: `saroo.py agent` gravou o agente e o literal na SDRAM e releu igual; o firmware original seguiu
  rodando. **Não conferido:** execução no Saturn (precisa do console).
- Limites conhecidos: jogo que troca os vetores e não usa o despacho da BIOS não chama o agente; o literal volta ao
  original quando o MCU recarrega o `ssfirm` (o cliente repõe a cada volta).

**Cliente RetroAchievements no Mac** (`tools/ra.py`, o que o ESP32 vai fazer): rcheevos (mesmo commit do SC64 Link)
compilado como biblioteca, `rc_client` pelo ctypes, memória por um espelho (`tools/ra/shim.c`) no mesmo esquema do
SC64 Link: o que o rcheevos lê vira a lista vigiada, e quadro que lê memória ainda não espelhada é abandonado.
Identifica o jogo pelo IP.BIN que a BIOS deixa em `0x06002000`. Softcore.
- Endereço do RA → Saturn: `0x000000` = `0x00200000`, `0x100000` = `0x06000000`, e byte em `A ^ 1` (os emuladores
  guardam a RAM em palavras de 16 bits na ordem do PC). **A confirmar no console** (`RA_SWAP=0` desliga).
- Teste: `tools/ra.py test` (sem SAROO, sem conta) passa: Saturn de mentira falando o protocolo do agente →
  espelho → rcheevos dispara a conquista só depois do valor certo. Ida e volta ao servidor conferida com login
  inválido de propósito (resposta "Invalid user/password"). **Não conferido:** login real, conquista real.

Pegadinha: o `uptime` do `info` no módulo conta só tempo de CPU acordada (o RTX dorme em WFI e o contador de
ciclos para); não é sinal de reset.

`saroo.py wrboot` agora salta para outra imagem a partir de qualquer monitor, inclusive do firmware original +
módulo (interrupção vaga 100 → modo thread → pilha principal → USB desligada → NVIC limpo → cópia → salto). Foi
assim que o módulo novo foi testado pela RAM antes de ir para o cartão, sem tirar o cartão.

**Firmware do ESP32-S3** (`firmware/`, SAROO Link 0.1.0): mesma base do SC64 Link (pioarduino, rcheevos no mesmo
commit, pilha USB host crua). Abre a porta CDC do módulo (interface de dados + `SET_CONTROL_LINE_STATE` com DTR, sem
o qual o monitor não fala), fala o monitor (`dump`/`load`), serve página de estado, ponte TCP 9039 e roda o
RetroAchievements igual ao `tools/ra.py` (agente embutido, espelho de 2 MB na PSRAM, no máximo 256 blocos de
16 bytes vigiados). Compila (1,33 MB). **Nunca rodou numa placa**: falta ligar um ESP32-S3 ao SAROO no Saturn.
Pad USB-OTG aberto (sem 5 V na porta), pelo mesmo motivo do cabo: VBUS → D7 → trilho de 5 V do cartucho.

**Noite de 12/12/2026 — o módulo assume o lado Saturn** (instalado no cartão, 21.412 bytes, build 18:58:09):
- Injeção automática: `agent_tick` na thread do módulo, 4×/s depois dos primeiros 2 s, só com host USB montado
  (`tud_mounted()`; sem cabo o SAROO fica igual ao original). O firmware original só carrega o `ssfirm` uma vez, no
  boot do MCU (`saturn_main.c`), então na prática injeta uma vez. Conferido após reboot pelo bootloader:
  `info` → `agent : in place (1)`.
- `snap <len> [ms]`: incrementa `REQ`, espera `DONE` (ocupado, até `ms`), devolve a foto como `dump`; sem resposta
  devolve `DUMP 0` e **retira o pedido** (`REQ = DONE`), para a lista poder ser reescrita. Na bancada: `DUMP 0`
  e `REQ == DONE` depois. O caminho com resposta só roda no console.
- `tv <texto>`: até 40 letras na linha de baixo do menu do SAROO. O menu monta essa linha com
  `sprintf(ver_buf, "MCU:%06x        SS:%06x        FPGA:%02x", …)` ao iniciar; o formato está em `0x02009500` e o
  `ver_buf` em `0x02011770` (v0.9). O comando escreve nos dois (`%` vira espaço). Na bancada: os dois relidos com
  o texto. **Não conferido:** a linha na TV.
- Firmware do ESP32 passou a usar `snap`, guarda cópia do `SS_SAVE.BIN` (atual + anterior) e manda o endereço
  dele para a TV. `firmware/src/monitor_proto.h` (a camada do protocolo) roda no Mac contra o SAROO de verdade
  (`tools/proto_test.cpp`): comando, leitura, escrita + releitura na SDRAM, foto sem resposta, arquivo do cartão,
  arquivo que não existe e `tv`, 12 conferências, passa. A parte de USB host, Wi-Fi e rcheevos na placa segue sem rodar.
- MQTT no firmware (`firmware/src/mqtt.cpp`, cliente do ESP-IDF como no SC64 Link): `saroolink/status`, `/state`
  (JSON a cada 5 s), `/unlock` (uma mensagem por conquista), `/set/tv` (linha do menu), `/set/restart`, e o anúncio
  para o Home Assistant (14 entidades). Os textos saem de `firmware/src/mqtt_payload.h`, que compila no Mac:
  `tools/mqtt_test.py` confere JSON válido e que cada entidade lê uma chave que o estado tem (e falha se eu troco
  uma chave). **Não conferido:** a conexão com um broker (o cliente MQTT só existe na placa).
- Lista de jogos na placa (`firmware/src/games.h` + `games.cpp`): para cada pasta de `/SAROO/ISO` lê o `.cue`,
  escolhe a imagem, lê os 512 bytes do IP.BIN (`fread`) e pergunta o MD5 ao RetroAchievements uma vez (guarda em
  `/games.tsv`). A leitura do cartão roda no Mac pelo mesmo código (`proto_test <porta> games`): 35 pastas em 3,2 s,
  34 discos, cabeçalhos idênticos aos que o `saroo.py` lê. **Não conferido:** a consulta HTTPS e o cache (só na placa).
- Página do Link (`firmware/web/index.html`, embutida gzip por `scripts/embed_ui.py`, 20,7 KB): pixel art no kit do
  PS1 Link redesenhado para o Saturn por `tools/pixel_art.py` (plástico preto, A/B/C verde/amarelo/azul, planeta com
  anel como marca). APIs `/api/status` e `/api/games`. Vista no Chrome com `firmware/tools/dev_server.py` (API de
  mentira; `tools/mqtt_test.py` confere que a de mentira tem o formato da de verdade). Prévia: `docs/ui-preview.png`.
- NetLink, conferido no fonte do FPGA e do MCU: o FPGA se configura sozinho pela flash EPCS (modo AS); o MCU só
  controla nCONFIG (PA4) e lê CONF_DONE/INIT_DONE, e só alcança a flash **através do próprio FPGA** (registro
  `0x60000016`, SPI por bit). Não existe caminho para carregar um bitstream só na RAM do FPGA: um bitstream que
  quebre o barramento do MCU tira o acesso à flash, e aí só JTAG. Continua sendo decisão dele e fica por último.
  Onde o UART entraria no `SSMaster.v`: um `ss_net_cs = (SS_CS2==0 && SS_ADDR[14:12]==3'b101)` ao lado de
  `ss_reg_cs`/`ss_cdc_cs`, mais uma entrada no mux de `SS_DATA`, registros para o MCU a partir de `0x30` e um bit
  novo em `ST_IRQ`.
- **Byte do RetroAchievements = endereço real ^ 1: confirmado nos fontes** (não mais suposição; falta só ver no
  console). Beetle Saturn (`mednafen/ss/ss.c`): `uint16_t* WorkRAML = (uint16_t*)(WorkRAM + ...)`, escrita de byte
  em `((uint8_t*)WorkRAML)[boff_ ^ 1]` em máquina little-endian, e `retro_get_memory_data` devolve `WorkRAM` cru.
  Yabause/Kronos (`memory.h`): `T2ReadByte` = `mem[addr ^ 1]`, e o mapa libretro expõe `LowWram`/`HighWram` crus.
  BizHawk (`RetroAchievements.Memory.cs`), que guarda a memória na ordem do console, aplica `^ 1` só para o Saturn
  ("let's *not* correct internal core byteswapping"). Consequência: valor de 16 bits big-endian do console = `16-bit`
  normal do RA no mesmo endereço par. O rcheevos em si não troca nada (`memcpy`).
- **NetLink: caminho inteiro escrito e testado fora do hardware; o FPGA dele continua o original.**
  - `fpga/netuart.v`: o UART 16550 do modem em `0x25895001` (um registro a cada 4 bytes) como bloco do FPGA, sem
    linha serial: duas filas de **256 bytes em RAM de bloco** entre o Saturn e o STM32 (`0x60000030` dado,
    `0x60000032` espaço livre + RTS/DTR na leitura, liga/desliga + linhas do modem na escrita). Desligado depois do
    reset: o cartucho se comporta como antes até o STM32 ligar. Teste em Icarus Verilog (`make -C fpga`, docker):
    656 conferências, passa; falha quando quebro o THRE, o delta do RI, o desvio da fila (byte lido no relógio
    seguinte ao da escrita), o ponteiro de leitura ou a conta do espaço.
  - Por que 256 e não 16 como num 16550 de verdade: **medido no SAROO**, o módulo atende um comando por tick do
    RTOS do firmware original (10 ms). Com 16 bytes por visita o teto seria 1.600 bytes/s; com 255, 25 kB/s (uma
    linha de 28.800 bit/s leva 2.880).
  - `fpga/patch_ssmaster.py`: encaixa o bloco no `SSMaster.v` do upstream (mux de leitura do Saturn, linha de IRQ
    junto com o HIRQ, dois registros no mux do STM32).
  - **Compilado no Quartus** (22.1 Lite em docker, `make -C fpga rbf UPSTREAM=…`; imagem de 18,6 GB):
    original do upstream 1.467 de 6.272 elementos lógicos (23 %); com NetLink **1.721 (27 %)**, 1.026 registradores,
    memória de bloco de 32.768 para 36.864 bits (as duas filas viraram RAM M9K, inferidas pelo Quartus: "Inferred
    altsyncram … netfifo:rx / netfifo:tx"). Tempo fecha (pior setup 0,978 ns, no relógio da SDRAM, igual ao
    original; pior hold 0,148 ns), 0 erros, o mesmo conjunto de 14 avisos. O `.rbf` do original que eu compilei tem
    122.534 bytes; o do cartão dele, 122.527: o ambiente reproduz o do autor.
    Bitstream com NetLink: `fpga/build/SSMaster-netlink.rbf` (124.677 bytes, sha256 `4388a4cc4b0e8db4…`), base
    upstream 0.7 (`0x1207`). O que foi simulado é o RTL; a RAM inferida não passou por simulação pós-síntese.
    **Não gravado.**
  - Projeto inteiro simulado (`make -C fpga top`, `fpga/top_tb.v`, com os modelos de simulação da Altera): ciclos
    do barramento A do Saturn em CS2 e do FSMC do STM32 contra o `SSMaster.v` remendado. 24 conferências: id do
    cartucho nos dois barramentos, UART mudo e sem interrupção enquanto desligado, byte nas duas metades do
    barramento, uma leitura = um byte, IRQ na linha do cartucho, registros do bloco de CD no lugar. É simulação RTL
    com tempos de barramento que eu escolhi, não os do console.
  - `fw-link/src/net.h` + comando `net <ctl> [hex]` do módulo: uma visita ao UART (liga, linhas do modem, até 255
    bytes para o Saturn conforme o espaço, até 255 de volta). **Rodado no SAROO de verdade pela RAM** (sem gravar
    no cartão): com o FPGA original responde `err: no netlink` (os registros leem `0xffff`), que é como o Link
    descobre que o cartucho não tem o modem. O caminho "tem modem" só roda contra o modelo, no teste abaixo.
  - `firmware/src/modem.h`: o modem Hayes (E Q V &x Sn I Z H O A D, `+++` com 1 s de silêncio, RING/RI, DTR,
    S0/S7) como lógica pura; `tools/modem_test.cpp`, 41 conferências, passa. Número no formato do Yabause/Kronos
    (`*192,168,1,10*1337`) vira endereço, para falar com emulador.
  - `firmware/src/netlink.h`: a linha telefônica. Liga = conexão TCP (sockets BSD, não bloqueante) para o endereço
    discado, ou para o "outro jogador" configurado na página quando o número não diz nada; atende na porta 1337;
    ocupado = recusa; controle de fluxo nos dois sentidos. No firmware do ESP32: tarefa própria, painel NetLink na
    página (estado, outro jogador, porta), `POST /netlink`. Como nos emuladores, quem liga ouve CONNECT quando o
    TCP sobe, antes de o outro lado atender.
  - `tools/netlink_test.cpp`: **dois "Saturns" se ligando no Mac**, pelo código de verdade de ponta a ponta
    (roteiro de jogo → modelo do UART → `net.h` → texto do monitor → `cart_net` → `netlink.h` + `modem.h` → TCP
    local, e a volta). 26 conferências: discar, RING, atender, 9.000 bytes num sentido e 2.500 no outro com o jogo
    lento para ler (filas cheias, nada perdido, na ordem), ritmo das filas de 256, terceiro encontra ocupado,
    `+++`/ATH e o outro lado perde a portadora, ninguém atende, número sem endereço usa o "outro jogador", S0=1
    atende sozinho, DTR baixo derruba, quem liga desiste e a campainha para. Falha em cada uma das 5 quebras que
    testei (módulo ignora o espaço, sem controle de fluxo, RI não desce, linhas não enviadas, posição do espaço).
  - Decisão de projeto: **nenhuma fonte nova de interrupção para o STM32**. O tratador do firmware original não
    conhece o bit novo e nunca o limparia (tempestade de IRQ); o módulo lê as filas na thread dele.
  - **Risco aberto, a interrupção do lado do Saturn** (pesquisa de 12/12, fontes: manual do SCU ST-097-R5 p. 61,
    Mednafen `cdb.cpp`, Ymir `ygr.cpp`, Yabause `netlink.c`/`scu.c`, MiSTer `SCU.sv`, post do autor do NetLink do
    Yabause no SegaXtreme): a linha AIRQ do cartucho é a mesma do bloco de CD; o número da interrupção externa vem
    de um ciclo de reconhecimento ("the interrupt classification data (16 bit) is fetched"). CD = externa 0,
    NetLink = externa 12 (`SendInterrupt(0x5C, 0x1, 0x8000, 0x10000000)`). O FPGA do SAROO não responde a esse
    ciclo (`SS_DATA_OE = ~SS_FC1 | …`), e a forma do ciclo não aparece em nenhum fonte (o MiSTer nem implementa).
    Então: programa que **consulta** o UART deve funcionar; programa que espera a interrupção no vetor `0x5C`
    só com mais um pedaço de FPGA que hoje ninguém sabe escrever sem medir um console. Não achei afirmação sobre
    qual dos dois cada jogo faz. O mesmo autor diz que o software escreve `0xFF` em `0x2582503D` depois de cada
    acesso ao modem; no meu decodificador isso cai no registro de rascunho (inofensivo).
    Conferido depois no manual (ST-097-R5, registro AIACK `0x25FE00A8`): descreve a busca dos 16 bits e que o
    programa tem de rearmar o AIACK, mas não os sinais do ciclo. O autor do SAROO também não sabe: as notas dele
    (`doc/SAROO技术点滴.txt`) só dizem que FC0/FC1 ficam altos em leitura/escrita normal e que FC1 pulsa a cada
    14,32 µs ("parece ciclo de refresh"). **Caminho sem analisador lógico:** o FPGA do SAROO já recebe FC0/FC1,
    TIM0–2 e AAS; um registro de captura no próprio bitstream (estado do barramento quando FC ≠ 11 com a nossa
    IRQ ativa, lido pelo STM32 com `rd`) mostraria o ciclo no console dele. Não escrevi: só faz sentido se ele
    decidir gravar um bitstream, e aí vale ir junto no primeiro.
  - Tentei tirar a dúvida "consulta ou interrupção" num jogo de verdade: li pelo cabo o `0KRNL.BIN` e o
    `PROGRAM.BIN` do Saturn Bomberman do cartão (T-14302G, japonês). Nenhum literal `0x258950xx`, nenhum registro
    do SCU de interrupção do barramento A, nenhum texto de modem: essa versão não fala com o UART do NetLink (no
    Japão era XBAND). Dos 35 jogos do cartão nenhum é edição NetLink; para responder precisa da imagem de um
    (Saturn Bomberman americano, Duke Nukem 3D, Sega Rally/Virtual On/Daytona CCE NetLink Edition).
  - Nenhum jogo NetLink foi testado; nada disso roda no console sem gravar o bitstream (ruim = JTAG).
- **Módulo mais rápido e um defeito achado (12/12, noite), só na RAM, cartão intacto:**
  - Cada comando do monitor levava 20 ms (o eco saía num pacote e a resposta esperava o tick seguinte) e uma linha
    de 500 caracteres, 90 ms (um pacote USB por tick). Agora **10 ms nos dois casos, medido** (300 comandos de cada:
    `rd`, `net` com 255 bytes, `snap`). Vale para o RetroAchievements também: 100 fotos/s no lugar de 50.
  - Com um vetor novo de 258 bytes, os que o firmware original preenche (`info` do `readdir`, `buf` do `f_read`)
    caíram em endereço ímpar e o primeiro `ls` derrubava o SAROO inteiro. Alinhados na marra
    (`__attribute__((aligned))`). O módulo instalado no cartão (18:58) só funciona porque a posição calhou par.
  - Testado primeiro pela RAM (`wrboot` + `chain`), depois **instalado no cartão** (20:00): `/SAROO/mculink.bin` =
    21.812 bytes (sha256 `4cfd6d85…`), o anterior ficou ao lado como `/SAROO/mculink.prev.bin` (21.412 bytes).
    Depois do reboot pelo cartão: `proto_test` passa, lista de jogos igual (35 linhas), saves copiam, 10 ms por
    comando. `mcuapp.bin` (original + gancho) não mudou.
- Nome: **SAROO Link** (`saroolink.local`).

### Primeira noite dentro do Saturn (12/12/2026, 21h–22h30) — cartucho no console ligado, cabo no Mac

- **[O] A porta USB sobe com o SAROO alimentado pelo Saturn** e o módulo responde igual à bancada. Reiniciar só o
  MCU pela RAM (`wrboot` + `chain`) funciona com o Saturn ligado; o jogo em andamento perde o CD.
- **[O] O agente rodou no console (22:09:25):** partida contada pelo desvio do `patch_game` e a primeira foto da
  RAM do Saturn veio certa: `SEGA SEGASATURN ` / `T-3111G   V1.002` / `METAL SLUG` (cabeçalho em `0x06002000`).
- **[O] Depois dessa foto o agente ficou mudo e o jogo, parado** (Metal Slug 22:09 e Daytona USA 22:33: pedidos
  seguidos sem resposta, `COPIES` em 1, CD em pausa no mesmo FAD por minutos, nenhum comando).
  **Causa:** o gancho do firmware original (`RUN_CHEAT`, `0x020065A8`, chamado de dentro do despacho de
  interrupções da BIOS em `0x0600090C`) chama o tratador e volta direto para a BIOS em `0x0600091A`. A minha cópia
  usava `r0` e `r4`–`r7` à vontade ("como um tratador em C"); a BIOS ainda tinha valores vivos neles. O caminho
  ocioso só tocava `r1`–`r3` e passava; a primeira cópia derrubava o console. No código aberto `CHEAT_patch` não
  tem quem chame, então ninguém tinha exercitado esse gancho.
- **Correção, conferida no console (22:39, Daytona USA rodando):** o agente guarda e repõe `r0`–`r7`.
  Em 3 minutos de jogo: **0 pedidos sem resposta** (442 fotos no primeiro minuto a ~8/s, depois 1/s), contador
  de entradas `CALLS` (+44) subindo ~365/s, música do jogo tocando (CD em PLAY, faixa 3).
  Também ficou: `launch` troca o ponteiro de `SYS_SETUINT` (`0x06000300`, rotina da BIOS em `0x06000794`) por um
  embrulho; quando o jogo registra o vetor `0x40`/`0x41`, entra um trampolim que chama o agente e passa ao
  tratador do jogo com tudo como estava. O Daytona registrou os dois (`GAME40 = 0x06006F3C`,
  `GAME41 = 0x06007268`); a tabela de vetores continuou apontando para a BIOS (`0x06000840`/`0x06000846`), ou
  seja, a BIOS guarda o tratador do jogo em outro lugar e chama por dentro do despacho. Qual dos dois caminhos
  alimenta o agente nesse jogo não foi separado. Autoteste no qemu: 44 checagens. Bloco de controle: `BIOS_SET`
  (+32), `GAME40` (+36), `GAME41` (+40), `CALLS` (+44).
- **[O] Ritmo com o jogo rodando** (150 fotos de cada, cabo no Mac): 64 faixas de 16 bytes (o formato do cliente
  de conquistas) 15,3 ms por foto, 4.096 bytes de uma vez 16,9 ms, **nenhuma sem resposta**. 32 KB de uma vez não
  cabe na espera de 100 ms do `snap` (13 de 150) e a cópia roda dentro da interrupção do jogo: foto grande = jogo
  engasgando. Limite prático: fotos de até uns 4 KB.
  O teste de 32 KB **travou o Daytona** (contador `CALLS` parado). Por isso o `snap` do módulo agora recusa lista
  acima de 4 KB (`err: list over 4 KB`, conferido no cartucho) e o `saroo.py` também.
- **Cartão (22:50):** `/SAROO/mculink.bin` = 21.932 bytes, build 22:47:46, sha256 `5a9df67a…` (agente que preserva
  registradores + limite de 4 KB), gravado pelo cabo com o Saturn parado e relido igual. O de 19:56 ficou em
  `/SAROO/mculink.prev.bin`: **não usar com host**, o agente dele trava o jogo na primeira foto. Esse build rodou no
  console pela RAM; a partida pelo cartão (desligar e ligar) ainda não foi vista.
- **[O] Login real no RetroAchievements pelo cabo (23:04):** `tools/ra.py` com a conta dele entrou
  (`conta: hudsonbrendon`), identificou o jogo aberto e abriu a sessão. Achados do caminho:
  - O cabeçalho em `0x06002000` só vale **na partida**: o Metal Slug reusa essa RAM depois (294 dos 512 bytes
    diferentes com o jogo rodando). Cliente que liga com o jogo já aberto não identifica; o ESP32 fica sempre
    ligado, então pega a partida. ponytail: o agente guardar os 512 bytes na SDRAM ao partir resolve de vez.
  - "Reconhecido" não é "tem conquistas". Dos 35 jogos do cartão, 23 têm o hash cadastrado e 19 têm conquistas
    publicadas (`r=officialgameslist&c=39`). KOF '97 carrega como `0/0`; Metal Slug (Japão, V1.002, hash
    `c5027872…`) não é a imagem cadastrada (`689ee891…`). A lista de jogos da página precisa dessa diferença.
  - Com conjunto vazio (KOF '97) o cliente rodou 9 minutos sem falha, jogo normal.
  - `ra.py` agora reparte o pedido em fotos de 1 KB e lista as conquistas ao carregar o jogo.
- **[O] Primeira conquista de verdade (13/12/2026, 00:40):** Daytona USA aberto pelo menu, cliente carregou
  `0/41`, passou a vigiar 384 bytes da RAM do Saturn em 17 faixas e disparou **`Beginner Lap Time Standard`**
  (5 pontos, "volta em 20 s ou menos no Beginner"). O servidor registrou: `startsession` da conta devolve
  `Unlocks: [{ID: 291807, When: 1797133230}]` (softcore). Caminho inteiro: Saturn → agente → SAROO → USB → rcheevos
  → retroachievements.org. **Não conferido:** se a volta foi mesmo abaixo de 20 s (perguntar a ele); o site está
  atrás de desafio do Cloudflare, a confirmação veio pela API do cliente. O cliente avaliava ~72 quadros/s (uma
  foto leva 14 ms); `ra.py` agora segura em 60/s para a próxima vez.
- **[O] O Saturn não recarrega o ssfirm no RESET:** o literal trocado e o texto do menu sobreviveram a três
  RESETs; só reiniciar o MCU repõe.
- **[O] Jogo identificado pela RAM do console:** os 512 bytes de `0x06002000` dão MD5
  `fd304d329f53fd9ee0009869daab43da` = jogo 14555 do RetroAchievements (Daytona USA, `MK-81200 V1.000`).
- **[O] Byte do RetroAchievements = endereço ^ 1, visto no console** com as notas públicas do jogo: nota de
  8 bits em endereço par do RA aparece no endereço **ímpar** do Saturn. `0x186026` ("00 demo / 01 em jogo") →
  `0x06086026` = `00`, `0x06086027` = `01`; câmera `0x163E22` → `00.02` (visão padrão); posição `0x178B26` →
  `00.08`; tela `0x15AD12` → `00.07`. E "música carregada" `0x178648` = `3` enquanto o CD emulado tocava a faixa 3.
- **Engano meu desfeito:** eu tinha lido "CD em PLAY com FAD andando" como jogo aberto. Era a **música do menu**
  (`/SAROO/bgsound.pcm`, faixa de áudio em repetição, `RESP2 = 0x0101`); `SS_CMD = 0x000E` é `SSCMD_SELECT`
  (cursor na lista, `SS_ARG` = item). Jogo carregado mostra faixa de dados (`0x41`) e `SS_CMD = 0`. A "falha do
  cache" que deduzi dali nunca foi observada; a leitura pelo espelho `| 0x20000000` e a palavra `ENABLED` ficam
  porque são corretas por construção, não porque consertaram algo visto.
- **Linha de baixo do menu:** `menu_status()` só desenha a versão quando a tela **principal** é montada
  (`draw_menu_frame`), e qualquer movimento do cursor apaga (`menu_update` termina em `menu_status(menu, NULL)`).
  A lista de jogos não tem essa linha. Caixa de 36 caracteres em x=16, y=219. Por isso o `tv` não apareceu da
  primeira vez: ele escreveu no texto, ninguém redesenhou. **[O] Visto na TV por ele às 22:59:** depois de um RESET,
  a primeira tela do menu mostrou `SAROO Link no ar` (texto gravado pelo cabo no formato em `0x02009500`).

### Primeira ESP32-S3 (13/12/2026, 00:50–01:20) — placa dele, só a porta USB nativa no Mac

- **Placa:** ESP32-S3 QFN56 rev v0.2, 16 MB de flash, 8 MB de PSRAM octal (N16R8), MAC `c4:9e:7e:13:2b:2c`. Vinha
  com uma demo de LED RGB (USB `303a:4001`). Cópia inteira do flash antes de gravar:
  `~/Documents/Backups/esp32-s3-c49e7e132b2c/flash-2026-12-13.bin` (16.777.216 bytes).
- **Entrar em modo de gravação:** nem DTR/RTS nem toque a 1200 baud funcionaram com a demo; BOOT+RESET também
  não. Funciona: tirar o cabo, segurar BOOT, pôr o cabo, soltar depois de 2 s (aparece `303a:1001`,
  "USB JTAG/serial debug unit"). `--baud 921600` derruba a leitura; na velocidade padrão a cópia leva 142 s.
- **Sair do modo de gravação:** o "hard reset" do esptool deixa a placa no bootloader (o BOOT ficou travado na
  partida). `esptool --after watchdog-reset flash-id` reinicia de verdade.
- **Com o firmware normal a placa some da USB** (a porta nativa vira host) e o log vai para a UART0, que nesta
  bancada não está ligada: sem rede no ar não há como saber o que houve. Por isso existe `env:diag`
  (`pio run -e diag -t upload`): sem host USB, log e pânico saem pela própria porta nativa.
- **[O] 1ª gravação (01:01): reinício em loop.** Nenhuma rede "SAROO Link" em 6 varreduras. Com o `diag` (01:10):
  `SAROO Link 0.1.0, reset reason 4, PSRAM 8388608`, depois `Guru Meditation… InstructionFetchError`, PC
  `0x3fca839c` (endereço de dados, início do heap), chamado de `NetworkEvents::_checkForEvent()`
  (NetworkEvents.cpp:137, a volta pela lista de callbacks), a cada ~6 s.
- **[H] Causa:** a lista de callbacks de rede do core 3.3.7 (`std::vector`, `onSysEvent` insere no começo) não tem
  trava. Sem rede salva o firmware fazia `WiFi.mode(WIFI_STA)` e logo `WiFi.mode(WIFI_AP_STA)`: o segundo insere
  na lista enquanto a tarefa de eventos ainda percorre os eventos do primeiro. SC64 Link e PS1 Link fazem a mesma
  sequência, mas esperam 15 s entre as duas. Correção: `-D NETWORK_EVENTS_MUTEX` (trava do próprio core).
  **[O] Conferido 01:39:** `diag` com a trava: `reset reason 1`, `wifi: no network, access point "SAROO Link"`,
  sem queda em 30 s, rede vista pelo Mac. 01:41: firmware normal gravado por cima (reset automático pela USB
  funciona a partir de um firmware são), placa sai da USB e a rede "SAROO Link" aparece (canal 1, −21 dBm).
- **[O] Na rede de casa (01:46):** Wi-Fi posto por ele pelo celular na página do AP; `saroolink.local` =
  192.168.31.187, `/api/status` e a página (21.452 bytes) respondem; login do RetroAchievements feito **pela
  placa** (`ra: logged in as …`, TLS da placa até o servidor) e mantido depois de reiniciar; atualização pelo
  Wi-Fi (`pio run -e ota -t upload`) conferida em 51 s. Falta: a placa ligada ao SAROO.
- **Portas da placa:** só a porta **USB** (nativa) faz o papel de host; a **COM** é o chip serial e entrada de
  energia. A COM não liga com cabo USB-C↔USB-C do Mac (sem LED nenhum); com carregador e cabo USB-A→USB-C liga.
  Arranjo que funciona: carregador na COM, SAROO na USB.
- **[O] Placa ligada ao SAROO (02:05), Saturn ligado, menu do SAROO na TV:** `cart: SAROO connected`; `info` lido
  pela placa mostra o módulo do cartão `build: Dec 12 2026 22:47:46`, `agent : in place (1)`, com o MCU do
  cartucho recém-partido (uptime 3,9 s): **o módulo de 22:47 parte do cartão**. Ponte pelo Wi-Fi conferida
  (`SAROO_PORT=socket://192.168.31.187:9039 saroo.py info`, FPGA `1205`). A placa sozinha listou as 35 pastas e
  perguntou ao RetroAchievements: 23 reconhecidos, 19 com conquistas — igual à conta feita pelo Mac.
  `netlink: no modem in this SAROO` (FPGA original), como esperado. O SAROO responde na USB **sem** os 5 V do
  cabo (confirma o [I] da seção de energia), e o medidor novo marca D+ = 1 com ele ligado, 0 sem.
- **[O] Uma queda na primeira partida com o SAROO já no cabo:** `reset reason 4`. O firmware agora lê o resumo
  do core dump que o ESP-IDF guarda no flash: tarefa `attach`, `games_scan()` → `xQueueGenericSend` num semáforo
  ainda não criado (`games_begin()` roda no fim do `setup()`, depois do Wi-Fi). Correção: a tarefa `attach` só
  é criada no fim do `setup()`. Depois disso, duas partidas com o SAROO no cabo (02:09 e 02:15), sem queda.
- Diagnóstico que ficou no firmware: `usb` (níveis de D+/D−, nº de dispositivos) e `uptime` em `/api/status`;
  erros do ESP-IDF no log da página; resumo da última queda (uma vez); contador de partidas e motivo do último
  reinício pedido (memória RTC). `WiFi.setSleep(false)`: ping médio caiu de ~150 ms para ~45 ms.
- **[O] "Erro ao inicializar o jogo! 65531" (02:17):** ele escolheu um jogo com a placa recém-conectada. 65531 = −5
  = `parse_cue`: o tipo depois de `FILE` não era `BINARY`. **[H]** A placa lia o cartão (lista de jogos: `ls` +
  `fget` de 35 pastas, ~40 s a cada conexão) ao mesmo tempo que o `load_disc` do firmware original. O FatFs dele é
  não reentrante e `FF_FS_TINY` (uma janela de setor para tudo); o `fs_lock` original só cobre o leitor de CD e os
  saves, **não** `list_disc`/`load_disc`/`parse_cue`. O módulo trava cada chamada com `fs_lock`, o que não protege
  contra essas. Pelo Mac nunca houve leitura de arquivo com ele no menu. Paliativo na placa (02:23): arquivos do
  cartão só depois que um jogo roda (contador `CALLS` do agente andando), lista guardada em `/games.json`.
  Depois disso o Daytona abriu (02:24) e a placa leu saves e lista durante o jogo. **Cura pendente, no módulo:**
  fazer os comandos de arquivo se revezarem com a thread de comandos do firmware original (`sirq_task`), p. ex.
  trocando o `bl osSemaphoreAcquire` do laço dela por um desvio que segura um portão enquanto ela trabalha.
- **[O] Jogo reconhecido pela placa (02:25):** `ra: Daytona USA: 1/41 achievements`, `tracking: true` (a 1 é a de
  ontem pelo Mac). Falta ver uma conquista nova sair pela placa.
- **Não explicado:** entre 02:09:40 e 02:13 a placa não respondeu a ping nem HTTP (o nome mDNS sumiu e voltou);
  depois respondia normal, com uma só partida no log. Sem contador de partidas na hora, não dá para dizer se
  reiniciou. O contador existe agora.
  Repetiu 02:25–02:27 **sem** reinício (uptime contínuo) e voltou com sinal mais fraco (−62 dBm, antes −37): a
  rede é uma malha com dois nós de mesmo nome (canais 1 e 6). **[H]** troca de nó. O firmware passa a registrar
  queda de enlace e o nó em que voltou (compilado, ainda não enviado à placa).
- Depois do loop de quedas a placa ficou muda na USB (enumera, não manda nada, não atende esptool nem reset por
  RTS): só voltou tirando o cabo.
- A linha de partida do log passou a dizer o motivo do reset e o tamanho da PSRAM.

### Madrugada e manhã de 13/12/2026: o portão, a escrita no lugar e o aviso na tela

- **[O] Daytona USA achado travado** (~02:43): o contador de chamadas do agente parado, nenhuma cópia em curso
  (`BUSY 0`), o drive emulado em STANDBY (`cdc.h` `STAT_STANDBY`, que só o comando Seek com posição 0 põe) e nenhum
  comando do Saturn em 40 s de observação. Travou entre 02:39:33 e 02:43:16, depois de a placa reiniciar (OTA),
  reidentificar o jogo e ler o cartão (cópia dos saves, varredura das 35 pastas). **Causa não estabelecida.** Não é
  a cópia do agente (BUSY 0). Daí a regra nova: com jogo rodando a placa não toca no cartão.
- **[O, fonte] Causa do "Erro ao inicializar o jogo! 65531":** o FatFs do firmware original (`ffconf.h`:
  `FF_USE_LFN 1`, `FF_FS_TINY 1`, `FF_FS_REENTRANT 0`) tem **um buffer de nome longo e uma janela de setor para todos**.
  O leitor de CD (`disk_task`, prioridade 24) usa `fs_lock`; a tarefa de comandos do Saturn (`sirq_task`, prioridade
  31: listas do menu, `load_disc`, `parse_cue`) **não usa**. Uma busca de arquivo do módulo (thread em 16) no meio
  de uma busca dela troca o nome procurado: ela abre outro arquivo ou nenhum. O `-5` é o `parse_cue` lendo o que
  não era o .cue. A trava por chamada que o módulo já tinha não protege contra quem não trava.
- **Cura, no módulo (`fw-link/src/link.c`, `gate()`):** cada chamada de arquivo só roda com a `sirq_task` dormindo
  no semáforo dela e com a interrupção que a acorda (EXTI1, linha do FPGA) segura no NVIC; comando do Saturn que
  chega no meio fica pendente e é atendido quando a chamada acaba. Depois a trava original. Endereços do v0.9:
  `sem_wait_irq` em `0x2000ce88` (tirado do `EXTI1_IRQHandler` em `0x806`); semáforo do RTX5 com a primeira thread
  em espera em +8 e as fichas em +12. **[O] lido no SAROO vivo:** objeto `F6 … e86a0020 0000 0100`, thread em
  espera `F1 63`, prioridade 31. Sem resposta em 3 s o comando devolve `err 98`. `info` ganhou a linha `gate`.
- **`fwrite <desl> <tam> <caminho>`:** escreve dentro do arquivo como ele está (cria se faltar, nunca trunca). O
  firmware original abre `SS_SAVE.BIN` e `SS_MEMS.BIN` no boot e nunca fecha (`saturn_utils.c`): recriar o arquivo
  (`fput`) o deixaria escrevendo em clusters que já não são do arquivo. Então saves só por `fwrite` e **dentro do
  tamanho atual**: um slot novo além do fim o `ss_fp` dele não enxerga (o `f_lseek` estica o tamanho que ele
  conhece e o `f_read` seguinte lê 0 bytes). Jogo sem slot: abrir uma vez pelo SAROO, que cria.
  Formato conferido no fonte: bloco 0 de 64 KB com "Saroo Save File" e a entrada i em `i*16` (id do jogo), slot i
  em `i*0x10000`.
- **O FatFs original não tem `f_mkdir` nem `f_rename` ligados** (só o que o firmware usa). O módulo não cria pasta
  nem renomeia.
- **Agente com gancho:** `HOOK_ON` (+48) e `HOOK` (+52) no bloco de controle; com `HOOK_ON` ≠ 0 o agente chama
  `HOOK` a cada entrada (pode usar r0–r3). O endereço vai primeiro e a palavra 0/1 depois: as duas metades de 16
  bits que o barramento leva só diferem numa, então nunca se lê meio endereço. Auto-teste: 46 conferências.
- **[O] Instalado:** módulo `Dec 13 2026 03:00:02` (22.392 bytes, sha256 `eadecca8d97c6cbd…`) testado pela RAM
  (`wrboot` + `chain` pela ponte Wi-Fi, cartão intacto), depois gravado em `/SAROO/mculink.bin`, relido, e o SAROO
  reiniciado a partir dele (10:07). Antigo guardado em
  `~/Documents/Backups/saroo-sd-2026-12-12/installed/mculink-2026-12-12-2247.bin`. Com ele: `ls`, `fget`
  (`saroocfg.txt` igual ao backup), `fput` de 10.000 bytes, `fwrite` de 3.000 no meio (tamanho mantido, CRC certo),
  `frm`; a placa copiou os saves e varreu as 35 pastas no menu; `gate: waited 0, refused 0` (Saturn parado: o caso
  "comando chegando no meio" nunca aconteceu de verdade).
- **Watchdog do `saroo.py wdt` não vale 32 s:** `IWDG_PR` não aceita o 6 (relido 0 com `SR` 0), fica em 512 ms.
  Pela ponte isso reiniciou o SAROO duas vezes no meio de um `load` (`RCC_RSR = 0x04fe0000`, bit do IWDG1).
  Sem dano (volta do cartão; o reset limpa o watchdog). Não usar até entender.
- **Ponte da placa:** parava 200 ms para ouvir depois de cada pedaço enviado; um `load` de 20 KB levava 5 s, a
  ferramenta desistia aos 3 e o monitor ficava esperando o resto, surdo (cada consulta da placa virava dado).
  Agora não para enquanto há mais chegando: 20 KB em 0,5 s.
- **Aviso na tela (`ss-agent/popup.S`, `firmware/src/popup.cpp`):** um pintor na SDRAM livre (`0x02F10000`) que o
  gancho do agente chama; escreve uma caixa de 224×20 em duas cores direto no frame buffer do VDP1
  (`0x25C80000`, palavras `0x8000`/`0xFFFF`) uma vez por quadro, logo depois de o VDP1 terminar a lista do jogo
  (`EDSR.CEF`), só no modo de 16 bits simples (`MODR` TVM 0). A placa desenha duas linhas de texto (fonte 5×7),
  grava pintor + bitmap com o gancho desligado e liga por 5 s: a cada conquista e em `POST /popup`.
  Auto-teste no qemu: 22 conferências, falha em cada uma de 4 quebras. **[O]** pela ponte: pintor na SDRAM igual
  ao montado, bitmap legível, `HOOK_ON` 1 e de volta a 0 depois de 5 s. **Nunca visto numa TV**: precisa de um
  jogo rodando. Custo estimado, não medido: ~2 ms por quadro enquanto a caixa está na tela.
- **Rede:** depois de cada reinício a placa fica de 2 a 4 min sem responder ao Mac e volta sozinha, em outro nó da
  malha (`9C:9D:7E:46:DA:7E` canal 1 em vez de `64:64:4A:86:17:F6`); o log dela não mostra queda. É a malha
  aprendendo o cliente, não o firmware.
- **Pista para o Daytona travado:** o `saroocfg.txt` do próprio autor traz `[MK-81200  V1.000] sector_delay=500`
  com o comentário "Fixes advanced and export routes booting to system": o Daytona USA volta para a BIOS quando o
  ritmo do CD sai do esperado. Drive em STANDBY e Saturn mudo é o retrato de "voltou para a BIOS". Leitura do
  cartão pela placa no meio do jogo atrasa o CD: combina, não está provado.
- **[O] Tudo junto na placa (10:26, firmware com saves, Drive, arquivos, config e aviso), SAROO no menu/parado:**
  `/api/saves` lista o arquivo real (Metal Slug, Dracula X, Daytona…); `/api/ls`, `/api/config` e
  `GET /card/SAROO/saroocfg.txt` (igual ao backup); `PUT`/`GET`/`DELETE /card/SAROO/linktest.tmp` de 5.000 bytes
  (volta igual, some depois); `DELETE` de `SS_SAVE.BIN` e `mculink.bin` recusado (403). Save: exportei o do
  Daytona (.BUP, 2.527 bytes), importei na área de outro jogo (slot 4): o arquivo do cartão mudou só nesse slot
  (1.364 bytes), o save aparece na lista e sai igual; apaguei e devolvi o slot com `fwrite`: `SS_SAVE.BIN` do
  cartão **idêntico byte a byte** ao de antes (cópia em `~/Documents/Backups/saroo-sd-2026-12-12/
  SS_SAVE-2026-12-13-antes-do-teste.BIN`). Drive: `do=connect` devolve um código do Google pelo relay; o resto
  (entrar, enviar, listar, restaurar) depende de ele digitar o código e **não foi visto**.
  **Não conferido:** nenhum save importado foi lido por um jogo; fundo do menu e música nunca vistos/ouvidos no
  Saturn; edição do `saroocfg.txt` pela página (só a leitura); nada disso com o menu do SAROO ativo de verdade
  (o Saturn estava parado, o portão nunca precisou esperar).
- **Não aconteceu de madrugada:** o limite de uso da conta parou tudo das ~03:10 às 10:05.

### Saves: o `SS_SAVE.BIN`, o `.BUP` e como a página mexe neles (13/12/2026)

Conferido no fonte do SAROO (`Firm_MCU/Saturn/saturn_utils.c`: `open_savefile`, `load_savefile`, `flush_savefile`;
`Firm_Saturn/game_save.c`: `sro_bup_*`; `tools/savetool/sr_bup.c` e `bup_format.h`) e no arquivo real do cartão
(393216 bytes = índice + 5 jogos). Código: `firmware/src/saves_format.h` (sem Arduino), `saves.cpp`, `drive.cpp`.

- **Arquivo**: bloco 0 (64 KB) = `"Saroo Save File\0"` e depois uma entrada de 16 bytes por jogo, a entrada *i* em
  `i*16` (produto + versão do IP.BIN, ex. `MK-81200  V1.000`; o SAROO compara só as 8 primeiras letras; a lista
  acaba em 4 zeros). A área do jogo *i* fica em `i*0x10000`, 64 KB cada.
- **Área**: formato do próprio SAROO, **não** o da BIOS do Saturn. 512 blocos de 128 bytes, big-endian. Bloco 0:
  `"SaroSave"`, +0x08 tamanho (0x10000), +0x0C tamanho do bloco (0x80), +0x0E blocos livres, +0x20 id do jogo (zeros
  em áreas reais), +0x3E primeiro save, +0x40 mapa de 512 bits (LSB primeiro). Bloco inicial de cada save: +0x00
  nome (11), +0x0C tamanho, +0x10 comentário (10), +0x1B idioma, +0x1C data (minutos desde 1980), +0x3E próximo
  save, +0x40 mapa de 512 bits com os blocos de dados dele (em ordem crescente).
- **Área nova** é toda zeros até o jogo chamar `BUP_Init` (o lado Saturn do SAROO formata nessa hora). O SAROO
  só cria a área (e a entrada do índice) quando o jogo é aberto por ele.
- **`.BUP`** ("Vmem", o dos sites de saves e do Pseudo Saturn Kai): cabeçalho de 64 bytes big-endian (+0x00 `Vmem`,
  +0x10 nome[12], +0x1C comentário[11], +0x27 idioma, +0x28 data, +0x2C tamanho, +0x34 data de novo) + os dados.
- **Quando o SAROO lê e grava**: ao abrir um jogo (`LSAVE`, SSCMD 0x0A) a área vai inteira para a SDRAM (MCU
  0x610A4000 = Saturn 0x020A4000); a cada save/apagar/formatar do jogo (`SSAVE`, 0x09) a área inteira volta da SDRAM
  para o arquivo. Ou seja: com o jogo aberto, o que estiver no arquivo é regravado por cima.
- **O arquivo fica aberto para sempre** (`ss_fp`, e `sm_fp` do `SS_MEMS.BIN`), com FatFs sem trava (`FF_FS_LOCK 0`).
  Recriar o arquivo por baixo (`fput` = `FA_CREATE_ALWAYS`) solta e realoca os clusters: o SAROO continuaria gravando
  em clusters que já não são do arquivo, ou perderia o handle e pararia de salvar sem avisar.

Regras que o Link segue por causa disso (`saves.cpp`):

1. `SS_SAVE.BIN` só por `cart_patch` (`fwrite` do módulo), uma área de 64 KB por vez, nunca o índice, nunca além
   do tamanho atual. Cada área escrita é lida de volta (`fread`) e comparada.
2. Só no menu do SAROO (`cart_files_ok()`); com jogo rodando a API responde 409 `no-game`.
3. Jogo sem área: nada é criado; a página diz para abrir o jogo uma vez pelo SAROO e voltar ao menu.
4. Devolver uma cópia inteira (do Link, de um arquivo, do Drive) é uma **mescla por jogo** (`ss_restore`): cada jogo
   que a cópia e o cartão têm (pela regra das 8 letras) recebe a área da cópia; jogo que o cartão não tem fica de
   fora e a página conta quantos. Assim uma cópia maior ou com o índice em outra ordem nunca cresce o arquivo nem
   troca saves entre jogos.
5. Antes de qualquer mudança o arquivo do cartão vira a "cópia atual" do Link (a anterior vira "previous").

Conferido no computador (`tools/saves_test.sh [SS_SAVE.BIN]`): os `.BUP` exportados saem idênticos aos do `savetool`
do SAROO, e importar em cada área dá o mesmo arquivo que o `savetool`, byte a byte. **Nunca rodou na placa**: a API,
o caminho `cart_patch` + leitura de volta e o Google Drive depois do código de acesso. Não feito: imagens cruas de
emulador (Mednafen/Yabause, sem amostra real para testar) e o `SS_MEMS.BIN` (8 MiB, maior que a flash do Link).

**Google Drive**: mesmo desenho do SC64 Link (código de aparelho pelo relay, escopo `drive.file`). Cada cópia nova
vira um arquivo `SS_SAVE.BIN` separado na pasta "SAROO Link" (ficam os 30 mais novos), em vez de revisões do Drive,
que somem depois de 30 dias/100 revisões. A tela de consentimento do Google mostra o nome do app do relay.

### Manhã de 13/12/2026: configuração, fundo do menu e o NetLink contra o emulador

**Configuração (`PUT /api/config`) no cartão de verdade.** A primeira tentativa recusou toda gravação
("could not read the file as it is now"): `config_put()` guardava a cópia do arquivo atual no LittleFS e
conferia `keep.size()` com o arquivo ainda aberto para escrita, que no LittleFS do ESP32 lê 0. Corrigido
(conta depois de fechar, commit `6013bcd`). Depois: gravar o mesmo conteúdo, gravar com uma linha de
comentário a mais (3299 bytes, lido de volta igual, `/cfg/previous.txt` na placa = o anterior), devolver o
original; vazio e 70 KB recusados com 400. O cartão terminou com o `saroocfg.txt` idêntico ao backup
(sha256 `956aa2ac…`).

**Fundo do menu.** `PUT /card/SAROO/mainmenu_bg.gif` com um GIF de teste 320×240 (1286 bytes, 0,1 s), lido de
volta igual, e o original (64164 bytes, 0,5 s) devolvido: idêntico ao backup (`73176f72…`). O cartão já tinha
`bgsound_r.pcm`, que ficou intocado. O menu mostrando um fundo novo **não foi visto** (precisa reiniciar o Saturn).

**NetLink contra o emulador, sem console.** `tools/emu_netlink_test.sh` baixa o `netlink.c` do Kronos (com as
camadas de socket e thread, revisão fixa `e21fe2f`; o Yabause tem o mesmo código) e liga ele, pelo TCP, ao
caminho inteiro do Link (o mesmo `Side` de `tools/netlink_test.cpp`: UART, `net.h`, `monitor_proto.h`,
`netlink.h`, `modem.h`). O "jogo" do lado do emulador escreve no THR, olha o bit 0 do LSR e lê o RBR, no ritmo
de 28800 bit/s. O que se viu:

- Protocolo bate: discar `ATDT*127,0,0,1*porta` (vírgulas no lugar dos pontos, porta depois do segundo `*`;
  porta padrão 1337) nos dois sentidos, `RING`/`CONNECT` e depois bytes crus. O emulador quer uma letra depois
  do `D`: `ATD*…` ele lê errado (pega a porta como endereço). O Link aceita os dois.
- **O Link mandava um segmento TCP por byte** (900 `send()` para 900 bytes). Não estragava nada, mas é
  desperdício grande no Wi-Fi e dispara a corrida do emulador (abaixo). `modem.h` agora manda o que veio
  numa visita de uma vez (commit `f21d970`); `modem_test` (41) e `netlink_test` (26) passam.
- **O próprio `netlink.c` do emulador estraga dados**, sem o Link no meio: um socket simples mandando bytes
  um a um, ou o jogo emulado mandando mais de ~1 KB, sai com bytes faltando, sobrando ou trocados
  (`EMU_FIX=0 tools/emu_netlink_test.sh`). Causas no fonte: duas threads mexem nos buffers sem trava, e o
  buffer de envio só volta ao começo quando um `send()` leva tudo desde o índice 0 (`if (inbufferend > bytes)`),
  então anda para frente e, em 1024, volta por cima do que falta mandar. `tools/emu/netlink-fix.py` corrige
  (um mutex nos buffers, `send`/`recv` sobre cópia, compactar em vez de embrulhar). Com ela: Link → emulador e
  emulador → Link passam (9 e 8 checagens, 6 rodadas cada), e o socket simples recebe 3000 de 3000 intactos.
- Quem quiser jogar um Saturn com Link contra o emulador precisa compilar Kronos ou Yabause (versão desktop,
  com `USESOCKET`) com essa correção. O Ymir não emula NetLink (o código só cita a faixa de endereço).

Nada disso põe o NetLink num console: o bitstream novo continua sem gravar (decisão do dono, recuperação só por
JTAG) e nenhum jogo de NetLink foi aberto.

**13/12 manhã, Daytona aberto pelo dono (console reiniciado).** A placa dizia "RetroAchievements does not know
this game (fd304d…)" com o mesmo hash que deu o jogo 14555 na primeira noite. Log: `mbedtls_ssl_setup returned
-0x7F00` (sem memória para o TLS): o framework põe o mbedtls na RAM interna (`CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC`)
e as tarefas novas a deixaram curta. Correção: `mbedtls_platform_set_calloc_free` com PSRAM primeiro (o
`esp_config.h` do framework define `MBEDTLS_PLATFORM_MEMORY` sem macro fixa, então dá em tempo de execução), e
falha de rede no `rc_client_begin_load_game` (qualquer resultado que não seja `RC_NO_GAME_LOADED`) agora tenta de
novo em vez de concluir "jogo desconhecido". Depois do OTA (só a placa reiniciou, o jogo seguiu): "Daytona USA:
1/41 achievements" em 12 s. Aviso de teste com o jogo rodando: o desenhista rodou no console (357 entradas do agente
por segundo, "quadro pintado" em 28 de 55 amostras em 4,6 s); se apareceu na TV, depende da confirmação do dono.

### Tarde de 13/12/2026: custo do pop-up medido no console (Daytona USA)

Medido com o contador de linhas do VDP2 (VCNT em 0x25F8000A conta meia-linha: 2 por linha) lido antes e depois do desenho, dentro do pintor:

| Operação | Custo |
|---|---|
| escrita de 16 bits no framebuffer do VDP1 | ~2 µs (4480 escritas = 140 linhas, 9 ms) |
| escrita de 32 bits no framebuffer do VDP1 | ~0,25 µs (2240 escritas = 9 linhas) |
| leitura de 32 bits da SDRAM do cartucho (sem cache) | ~4,6 µs (2240 leituras ≈ 161 linhas) |

- Leitura de 2240 longs do cartucho + 2240 escritas no framebuffer passou de um quadro dentro da interrupção e **travou o jogo** (o agente parou de ser chamado). O FRC do SH-2 não serve de relógio: o jogo o zera por comparação.
- Daytona roda a 20 quadros/s (o pintor desenhou ~20 vezes por segundo).
- O pintor novo (popup.S) lê ~362 longs e faz 4800 escritas de 32 bits por quadro (~3 ms): caixa 240×40, insígnia 32×32 em 16 cores (paleta copiada para a pilha), texto 1 bit por pixel com uma cor por linha.
- A caixa ficava por trás do HUD porque o HUD do Daytona está nas camadas do VDP2. Agora o pintor mantém a janela 0 do VDP2 sobre a caixa (WPSX0..WPEY0; X em bits 9-1 na resolução normal) com W0E=1/W0A=0 em NBG0-3 e RBG0 (WCTLA=WCTLB=0x0202, WCTLC=0x0002): essas camadas ficam transparentes só dentro da caixa (conferido em vdp2_render.cpp do Mednafen). Os registradores do VDP2 não se leem; ao fechar, o pintor escreve 0 nos WCTL por alguns quadros (`closing`) antes de o Link desligar o gancho.

## 11. Próximo passo

Precisa do **cartucho dentro do Saturn ligado**, com o cabo no Mac fazendo o papel do ESP32.
Ordem segura: Saturn ligado primeiro, cabo USB depois; tirar o cabo antes de desligar o Saturn.

1. Menu e jogos seguem normais com o módulo instalado? A porta USB sobe com o SAROO alimentado pelo Saturn?
2. `saroo.py info` (deve dizer `agent : in place`), `saroo.py "tv teste"` (linha de baixo do menu), abrir um jogo,
   `saroo.py peek 06002020 10` (deve devolver o código do jogo). `tools/console_check.py` faz isso sozinho.
3. `RA_USER=… RA_PASSWORD=… tools/ra.py` com um jogo reconhecido e conferir uma conquista (e o `A ^ 1`).
4. ESP32-S3 com `firmware/` no lugar do Mac (pad USB-OTG aberto). Depois: aviso de conquista na TV, rede no
   menu do SAROO, saves pela rede; por último NetLink (FPGA).

### Tarde de 13/12/2026: o Saturn sem ninguém no controle

- **Travamento do pintor**: o agente chama o hook *antes* do handler do jogo, nas duas VBlanks (Daytona registra as duas por SYS_SETUINT). Pintando na VBlank-out (nível 14), a VBlank-in (nível 15) entrava no meio: o handler de VBlank-in do jogo rodava antes do de VBlank-out daquele quadro (ordem invertida) e a medição de 165 linhas incluía o handler do jogo. Agora o pintor só pinta com IMASK 15 (`stc sr`); a janela VDP2 continua em toda entrada.
- **Controle remoto** (`ss-agent/control.S` em 0x02F20000, `firmware/src/saturn.cpp`): `POST /saturn action=reset` (num jogo: hook → SMPC SYSRES 0x0D; no menu: bit 31 do controle virtual), `action=launch&name=Daytona` (linha do IMGINFO 0x61080000: contagem LE, offsets LE em +4; reset, A, RT por página de 12, DOWN, A; espera LAUNCHES mudar), `action=press&buttons=0x0400`.
- O controle virtual: o literal de `pad_read` (0x020010E2) em 0x0200301C passa a apontar pra `vpad` (0x02F20040), que soma os bits de +0x100 e conta chamadas em +0x104 (menu vivo). Só vale depois do próximo reset (o Saturn guarda o literal em cache).
- Limite: jogo travado com interrupções desligadas (CALLS do agente parado) não é alcançável pelo cartucho. Só o botão de reset do console, ou tomada inteligente com Saturn **e** placa juntos (USB nunca ligado com o Saturn desligado).

### 15/12/2026: jogar online sem regravar o FPGA (NetLink por software) e o contador dentro do buffer

- **Decisão dele**: nada de gravar o bitstream, nada de "player 2 pelo navegador + tela compartilhada". Sobrou o
  que a comunidade já joga online hoje: homebrew com servidor próprio (Coup, Disasteroids, Flicky's Flock, Utenyaa…),
  que no console real exige cartucho NetLink + modem USB + DreamPi/PC com o túnel `eaudunord/Netlink`. Com o SAROO
  no slot o modem não cabe; o Link faz o papel dos três.
- **Como**: o driver de modem desses jogos é consulta pura (sem IRQ) e todo acesso passa por duas funções de
  registrador. `firmware/src/softuart.h` é um 16550 em RAM: bloco na SDRAM em `0x22F60000` (MCU `0x61F60000`), dois
  anéis de 256 bytes com índices de 1 byte, cada byte com um dono só (metade do Link em 0x000–0x107, do Saturn em
  0x108–0x213). O jogo é compilado com as duas funções apontadas pra lá (`homebrew/coup.sh`: busca o fonte, troca
  três corpos de função, compila no Docker; o fonte do Coup não tem licença e não entra no repositório). O Link
  visita o bloco com `dump`/`load` (um `dump` de 276 bytes por visita, um `load` quando há bytes) e dali pra cima
  é o mesmo `modem.h`/`netlink.h` do NetLink do FPGA.
- **Agenda e servidor** (protocolo do túnel, reimplementado; nada copiado): o jogo disca um código (`199401` = Coup);
  o Link lê `tunnel/netlink_config.ini` do GitHub na hora da discagem (`[server:199401]` → host, porta,
  `shared_secret`), abre TCP, manda `AUTH` + 1 byte de tamanho + o segredo, espera 1 byte `0x01` e só então diz
  `CONNECT`. Os primeiros bytes do servidor esperam 500 ms: o jogo joga fora o que recebeu logo depois do `CONNECT`.
- **[O] No hardware, 15/12 05:45**: com a placa (FPGA original) no Saturn ligado, fazendo o papel do jogo pela bridge
  (escrevendo o anel TX e lendo o RX na SDRAM): `AT`→`OK`, `ATE0`, `ATX3`, `ATDT199401` → log `netlink: 199401 is
  saturncoup.duckdns.org:4821` → `CONNECT 28800`, DCD sobe; DTR baixo → `NO CARRIER`. Falta o jogo de verdade
  rodando no console (depende de ele ligar/desligar e abrir o Coup).
- `tools/softuart_test.cpp`: o mesmo caminho num computador (27 checagens; servidor de mentira com AUTH, eco de
  1500 bytes com o jogo sem ler, bloco apagado no meio, servidor que recusa).
- **Bug achado no caminho — módulo de 14/12 23:49 corrompia arquivo**: os "breadcrumbs" de diagnóstico moram em
  endereço fixo `0x3800B000..0F` (o `hook.S`, que está no patch do `mcuapp.bin`, escreve [0] e [1]; `link.c` conta
  interrupções em [3]). O módulo cresceu com mkdir/mv e o `buf[4096]` de arquivo passou a cobrir esse endereço:
  **bytes 3916–3917 de cada pedaço de 4096 mudavam** enquanto o pedaço esperava no buffer (escrita *e* leitura:
  `fput`, `fwrite`, `fget`, `fread`). Sintoma: `PUT /card/...` de 1,5 MB → "the upload did not arrive whole";
  pela bridge, `crc` do monitor diferente do enviado com `err 0`. Arquivos até 3904 bytes passam ilesos (foi como o
  módulo novo foi instalado: `fput` do primeiro pedaço + `fwrite` em pedaços de 3904, conferido com `fread` igual).
  Correção em `fw-link/link.ld`: a pilha da thread antes do buraco, `.bss` começa em `0x3800B010`; módulo que
  crescer até lá deixa de linkar em vez de pisar. Nada no cartão foi estragado (só `saroocfg.txt`, pequeno, foi
  escrito nesse intervalo; Drive desligado); a cópia dos saves que o Link guarda pode ter saído com bytes trocados
  e é refeita a cada volta ao menu.
- Com a música do menu tocando, o cartão está sempre ocupado: gravação longa pela bridge leva `err 99`/`usb:
  transfer timeout` de vez em quando; `fwrite` no mesmo offset pode repetir.

### 15/12/2026, manhã: Coup online no console de verdade, e os quatro defeitos no caminho

- **[O] 07:40–07:55, placa com FPGA original no Saturn ligado**: Coup iniciado, nome digitado, Z no lobby →
  `AT`, `ATZ`, `ATE0`, `ATX3`, `ATV1`, `ATDT199401` pelo driver do próprio jogo → log `netlink: 199401 is
  saturncoup.duckdns.org:4821` → `connect_stage 3`, "Connected! Waiting for players...", lobby com os nomes que o
  servidor mandou (DANTE, RANDAL, JAY) e o nosso. Bytes nos dois sentidos em dia (índices dos anéis iguais), 40 s
  com o keepalive do jogo (3 bytes a cada 10 s). Depois de 5 min parado o servidor expulsa ("Kicked for inactivity
  (5 min idle)", mensagem dele). Botões por `action=p2` (o gancho do controle); ninguém jogou uma partida ainda.
- **1. Seek pra lugar nenhum = standby no SAROO.** O Coup para a música com `CDC_CdSeek` posição `PTYPE_DFL`; o
  firmware original do SAROO faz disso `STAT_STANDBY, fad = 0xffffffff` e a leitura de arquivo seguinte (a imagem
  da tela "Connecting") nunca entrega setor: o jogo fica em `saturn_cd_load` mandando só comando 0x00 e 0x51.
  Era o "travou ao entrar online". `homebrew/coup.sh` troca o seek por `PTYPE_NOCHG` (3), que é pausa.
  Suspeito do congelamento sem explicação do Daytona (13/12) também, não conferido.
- **2. Agente: interrupção antes da primeira instrução do `deferred`.** Com o gancho ligado (adiamento a cada
  interrupção) uma interrupção que entra logo depois do `rte` que caiu no `deferred` achava "mesma pilha" (regra de
  14/12) e gravava o endereço do próprio `deferred` como PC de volta: `deferred` voltava pra si, não achava lugar e
  parava no `bra 0b`. Visto no console: `pend[0]` PC = 0x02f00176, jogo parado depois do `ATE0`. `agent.S` rótulo
  7 não toma o lugar quando o PC interrompido é o `deferred`; `test.S` 68/69 (o agente velho não passa: fica preso).
- **3. O Link mexia no cartão com um jogo carregando.** `playing` vinha só do contador do agente, que só anda
  depois do primeiro arquivo do jogo. Logo depois de um jogo (ou do Link reiniciar) o Link copia os saves e lista
  os jogos; um jogo iniciado nessa janela morreu na chegada duas vezes (CALLS parado em 98, `GAME40` nunca posto,
  último comando de CD o `0401` da BIOS, FAD = fim do `0.BIN`): era o "o jogo tá travado" dele. Agora, com o
  nosso menu, o cartão só é nosso com os quadros do menu andando (`cart_files_ok`), a primeira olhada no menu não
  vale como "andou", e quem inicia jogo pela página avisa antes (`cart_files_pause`). **Como** a carga quebra não
  foi estabelecido; o mesmo cenário (volta ao menu + jogo 2 s depois; Link reiniciando com jogo rodando) passou
  depois da mudança, uma vez cada. Sobra até ~1 s de sobreposição num jogo iniciado pelo controle.
- **4. Modem: lixo antes do `AT`.** Expulso pelo servidor, o Coup continua mandando keepalive (sem fim de linha)
  pro modem em modo comando; o `AT` da discagem seguinte vinha atrás disso e não era comando: sem `OK`, preso em
  "Connecting...". `modem.h`: a linha começa no `AT` (como num modem Hayes). Refeito no console com 9 bytes de
  lixo postos no anel antes: conectou.
- **Cache do FPGA (lido no Verilog, nunca medido)**: `cacheblk.v` tem uma linha de 8 bytes por lado, remendada
  quando o outro lado escreve nela; um remendo no mesmo clock em que chega uma palavra da SDRAM ganha dela e a
  palavra conta como lida (fica o que a linha anterior tinha ali). Visto de um lado: um byte que o outro escreve,
  lido errado uma vez. `softuart.h` só acredita em byte do outro lado com duas leituras iguais (no Saturn
  `soft_get`, com outra linha buscada no meio; no Link, duas visitas quando algo mudou, e DTR nunca baixa por uma
  olhada só). O teste injeta isso; sem a segunda olhada a chamada cai.
- A placa reinicia com `assert` em `hcd_dwc.c:_buffer_parse` (pilha USB host do ESP-IDF) quando se pede um
  snapshot a um Saturn travado: visto uma vez, não tratado.
- Pendente: música inteira do Coup no cartão (hoje 60 s; 70 MB pela bridge ≈ 40 min com o console no menu); o
  módulo `fw-link` ainda embute o agente velho (só vale com o ssfirm original); o menu avisar o Link antes do
  `LOADDISC` fecharia a janela do item 3.
