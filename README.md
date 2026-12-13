# saroo-net (SAROO Link)

Wi-Fi / RetroAchievements / NetLink para o SAROO (ODE do Sega Saturn) usando a micro-USB da placa + ESP32-S3.

Placa alvo: SAROO V1.37B (STM32H750 + EP4CE6 + 64 MB SDRAM). A micro-USB (J1) vai em PA11/PA12 (USB2 OTG_FS) e
o VBUS entra no 5V da placa pelo diodo D7 (B340A), então a placa liga só com o cabo USB.

Engenharia reversa, mapa de memória e plano em fatias: [docs/RE.md](docs/RE.md).

## Estado (12/12/2026)

Funcionando numa V1.37B real, sem solda e sem recompilar o firmware original:

- **fw-link**: o `mcuapp.bin` oficial v0.9 ganha um gancho de 132 bytes e passa a carregar `/SAROO/mculink.bin` do
  cartão. O módulo sobe uma porta serial USB (CDC) numa thread do próprio RTX do firmware original. O SAROO continua
  sendo o SAROO (menu, jogos, saves) e ganha o cabo.
- Pelo cabo: ler/escrever memória e registradores do FPGA, **ler e gravar arquivos do cartão SD** (pelo FatFs do
  firmware original, com a trava dele), reiniciar. Dá para atualizar o próprio módulo sem tirar o cartão.
- **fw-usbtest**: firmware de bancada independente (não roda jogos) com carregador por USB, usado para chegar aqui.

- **RetroAchievements, parte online**: `tools/saroo.py ra` lê o cabeçalho de cada jogo do cartão pelo cabo e
  pergunta ao RetroAchievements qual é (23 de 35 reconhecidos no cartão de teste).
- **ss-agent**: agente SH-2 de 152 bytes que o cabo injeta na SDRAM do cartucho e liga no gancho por interrupção
  que o firmware original já tem. Copia a memória pedida do Saturn para o MCU ler. Nada muda no cartão.
  Testado em emulador de SH e gravado/relido na placa; **falta rodar no console**.
- **tools/ra.py**: cliente RetroAchievements (rcheevos) no Mac em cima do agente. Autoteste passa; **falta o console**.

- **Saves pelo cabo**: `tools/saroo.py saves <pasta>` copia o `SS_SAVE.BIN` (saves internos de todos os jogos) com
  data no nome e lista os jogos; 320 KB em 1 s, idêntico à cópia feita pelo leitor de cartão.
- **O módulo faz o lado Saturn sozinho**: com um host na USB, injeta o agente poucos segundos depois de ligar
  (sem cabo, o SAROO fica igual ao original), tira foto da memória numa ida e volta (`snap`) e escreve na linha de
  baixo do menu do SAROO na TV (`tv <texto>`, é onde o Link mostra o endereço dele na rede).
- **NetLink (escrito e testado fora do hardware; o FPGA do cartucho continua o original)**: `fpga/netuart.v` é o
  UART 16550 do modem como bloco do FPGA (`make -C fpga`), `fpga/patch_ssmaster.py` encaixa no projeto do upstream,
  o módulo ganhou o comando `net` (`fw-link/src/net.h`), `firmware/src/modem.h` é o modem AT e
  `firmware/src/netlink.h` a linha telefônica por TCP (liga para outro Link ou para um emulador). O teste
  `tools/netlink_test.cpp` põe dois "Saturns" se ligando no computador por esse código todo. Só anda de verdade
  gravando um bitstream novo no FPGA, e bitstream ruim só volta por JTAG: decisão do dono do cartucho. Risco aberto:
  jogo que dependa da interrupção do modem (ver docs/RE.md, seção 9, ponto 3).
- **firmware/**: SAROO Link 0.1.0 para ESP32-S3 (mesma base do SC64 Link): host USB do SAROO, Wi-Fi, página de
  estado, ponte TCP 9039 para o monitor (`SAROO_PORT=socket://saroolink.local:9039 tools/saroo.py info`) e
  RetroAchievements com o rcheevos na própria placa, cópia dos saves (atual + anterior) e endereço na TV.
  Página em pixel art com as cores do Saturn (`firmware/web/index.html`, inglês e português; prévia em
  `docs/ui-preview.png`, ou `python3 firmware/tools/dev_server.py` e abrir http://localhost:8766): o que está
  rodando, lista dos jogos do cartão com quais têm conquistas, contas, saves, NetLink, rede.
  MQTT com descoberta do Home Assistant (`saroolink/state`, `/unlock`, `/set/tv`, `/set/restart`; 14 entidades).
  **Roda numa ESP32-S3 N16R8 ligada ao SAROO (13/12/2026): ponte pelo Wi-Fi, lista de jogos e login do RetroAchievements conferidos; falta uma conquista destravada pela placa.** Os textos do MQTT são conferidos no Mac por `tools/mqtt_test.py`. A camada que fala com o SAROO (`firmware/src/monitor_proto.h`) roda no Mac
  contra o SAROO de verdade: `tools/proto_test.cpp`, passa.

Falta: validar no Saturn ligado, ligar um ESP32-S3 no lugar do Mac, rede no menu, NetLink (FPGA).
Plano em [docs/RE.md](docs/RE.md).

```sh
./deps.sh                       # baixa TinyUSB 0.21.0, CMSIS 6.4.0, cmsis_device_h7 1.10.8
make -C fw-usbtest              # fw-usbtest/build/mcuapp.bin (firmware de bancada)
make -C fw-link all             # fw-link/build/mculink.bin + hook.bin
make -C ss-agent                # agente do Saturn + autoteste (só precisa de docker)
uv run --with pyserial tools/saroo.py           # lista os comandos
uv run --with pyserial tools/ra.py test         # autoteste do cliente RetroAchievements
c++ -std=c++17 -o tools/ra/build/netlink_test tools/netlink_test.cpp && tools/ra/build/netlink_test   # NetLink
(cd firmware && pio run)        # firmware do ESP32-S3 (depois de make -C ss-agent)
```

## No Saturn (RetroAchievements pelo cabo)

1. SAROO no Saturn, **Saturn ligado primeiro**, no menu do SAROO. Só então o cabo USB no Mac.
2. `tools/saroo.py info` deve dizer `agent : in place` (o módulo injeta sozinho uns 2 s depois do cabo).
   `tools/saroo.py "tv SAROO Link ola"` troca a linha de baixo do menu na TV (aparece quando o menu redesenha).
3. Abrir o jogo pelo menu. `tools/saroo.py peek 06002020 10` deve mostrar o código do jogo.
   Ou tudo de uma vez, sem digitar: `tools/console_check.py` antes de tirar o cartucho do Mac.
4. `RA_USER=usuario RA_PASSWORD=senha uv run --with pyserial tools/ra.py`
5. **Tirar o cabo USB antes de desligar o Saturn.**

Toolchain: Arm GNU 14.3.rel1 (darwin-arm64) em `~/toolchains` (ou `make TC=<prefixo>`).

## fw-link: instalar

Só o `mcuapp.bin` do firm_v0.9 (sha256 `5dc0f912…`) é aceito: o gancho e o módulo usam endereços desse binário.

- **Pelo leitor de cartão:** `tools/saroo.py patch mcuapp.orig.bin mcuapp.bin`, copiar o resultado para `/SAROO/mcuapp.bin` e
  `fw-link/build/mculink.bin` para `/SAROO/mculink.bin`. Guardar o original como `/SAROO/mcuapp.orig.bin`.
- **Pelo cabo, com o módulo já rodando:** `tools/saroo.py install mcuapp.orig.bin` e depois `tools/saroo.py reboot`.
- **Desinstalar:** copiar `mcuapp.orig.bin` por cima de `mcuapp.bin` (ou só apagar `mculink.bin`: sem o arquivo o
  gancho não faz nada).

Um `mculink.bin` quebrado no cartão derruba a porta USB e aí só o leitor de cartão resolve. Para testar um módulo novo
sem esse risco, use o caminho pela RAM: `fw-usbtest` rodando → `saroo.py wdt` → `saroo.py chain mcuapp.orig.bin`.
O watchdog reinicia o SAROO do cartão se a porta ficar 32 s sem conversa.

Migalhas de diagnóstico em `0x3800B000` (sobrevivem a um reset): `[0]` gancho (1 entrou, 2 chamou o módulo,
3 voltou), `[1]` resultado do `f_open` do módulo (0 = achou no cartão), `[2]` módulo (3 = USB no ar, 4 = thread
criada), `[3]` interrupções USB atendidas.

## fw-usbtest: firmware de bancada

App de teste que o bootloader original carrega do cartão (`/SAROO/mcuapp.bin` → ITCM 0x0). Não mexe na flash.
Enquanto ele estiver no cartão o SAROO **não roda jogos**; pra voltar é só restaurar o `mcuapp.bin` original.

### Teste
1. Cartão SD no Mac: salvar `/SAROO/mcuapp.bin` como `/SAROO/mcuapp.orig.bin`, copiar `fw-usbtest/build/mcuapp.bin` para `/SAROO/mcuapp.bin`.
2. Cartão de volta no SAROO, **SAROO fora do Saturn**, cabo micro-USB ↔ Mac.
3. LED vermelho (PC13), duas leituras:
   - **Polaridade = cabo.** Quase sempre aceso, com apagadas = os fios de dados chegam a um host. Quase sempre
     apagado, com piscadas acesas = não chegam (cabo só de carga ou porta só de energia).
   - **Contagem a cada 3,5 s.** 1 = alimentação USB ok, esperando o host; 2 = alimentação USB não pronta;
     5 = host resetou o barramento mas não configurou; 6/7 = `tusb_init()` falhou/travou; 8 = HSI48 não pronto.
   - 1 s aceso / 1 s apagado = enumerou. Tremendo muito rápido = pânico (exceção).
   - Sem reset do host, o firmware liga/desliga o regulador USB a cada 10,5 s (a contagem pode mudar).
4. `ls /dev/cu.usbmodem*` e `screen /dev/cu.usbmodem<...> 115200` → banner `*** SAROO USB OK ***`.
5. Monitor pelo Mac (`uv run --with pyserial tools/saroo.py ...`): `info`, `rd 60000000 2 2` (ID/versão do FPGA),
   `dump 08000000 20000 bootloader.bin` (bootloader original da flash). Leitura em endereço inválido devolve `FAULT`, não trava.
6. Sem trocar cartão: `saroo.py boot outra_imagem.bin` roda outra imagem de ITCM pela RAM; num monitor antigo sem
   `load`, `saroo.py wrboot` faz o mesmo só com `wr` (escreve na RAM e dispara o PendSV).

Não ligar o cabo USB com o SAROO dentro de um Saturn **desligado** (o 5V da USB iria pro slot do cartucho).

### Restaurar
Copiar `/SAROO/mcuapp.orig.bin` de volta para `/SAROO/mcuapp.bin`.

## firmware: ESP32-S3 no lugar do Mac

Placa ESP32-S3 N16R8 (a mesma do SC64 Link). A porta USB nativa da placa vai na micro-USB do SAROO.
**O pad "USB-OTG" da placa fica ABERTO**: assim essa porta não põe 5 V no cabo. O VBUS da micro-USB do SAROO entra no
trilho de 5 V do cartucho; 5 V vindo do ESP alimentaria um Saturn desligado. Quem alimenta o SAROO é o Saturn, e o
ESP32 é alimentado pela outra porta USB dele. Nessa outra porta (COM) use carregador com cabo USB-A→USB-C: com cabo USB-C↔USB-C a placa testada não liga.

Primeira vez: rede "SAROO Link" → `http://192.168.4.1/` → Wi-Fi da casa. Depois `http://saroolink.local/`:
estado, conta do RetroAchievements (fica guardado só o token) e log. Atualização: `pio run -e ota -t upload`.
