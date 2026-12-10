# saroo-net

Wi-Fi / RetroAchievements / NetLink para o SAROO (ODE do Sega Saturn) usando a micro-USB da placa + ESP32-S3.

Placa alvo: SAROO V1.37B (STM32H750 + EP4CE6 + 64 MB SDRAM). A micro-USB (J1) vai em PA11/PA12 (USB2 OTG_FS) e
o VBUS entra no 5V da placa pelo diodo D7 (B340A), então a placa liga só com o cabo USB.

## fw-usbtest: o SAROO aparece como porta serial pela USB

App de teste que o bootloader original carrega do cartão (`/SAROO/mcuapp.bin` → ITCM 0x0). Não mexe na flash.
Enquanto ele estiver no cartão o SAROO **não roda jogos**; pra voltar é só restaurar o `mcuapp.bin` original.

```sh
./deps.sh                 # baixa TinyUSB 0.21.0, CMSIS 6.4.0, cmsis_device_h7 1.10.8
make -C fw-usbtest        # gera fw-usbtest/build/mcuapp.bin
```

Toolchain: Arm GNU 14.3.rel1 (darwin-arm64) em `~/toolchains` (ou `make TC=<prefixo>`).

### Teste
1. Cartão SD no Mac: salvar `/SAROO/mcuapp.bin` como `/SAROO/mcuapp.orig.bin`, copiar `fw-usbtest/build/mcuapp.bin` para `/SAROO/mcuapp.bin`.
2. Cartão de volta no SAROO, **SAROO fora do Saturn**, cabo micro-USB ↔ Mac.
3. LED: pisca rápido = esperando o host; pisca devagar (1 s) = USB enumerou.
4. `ls /dev/cu.usbmodem*` e `screen /dev/cu.usbmodem<...> 115200` → banner `*** SAROO USB OK ***`, comandos `info` e `reboot`.

Não ligar o cabo USB com o SAROO dentro de um Saturn **desligado** (o 5V da USB iria pro slot do cartucho).

### Restaurar
Copiar `/SAROO/mcuapp.orig.bin` de volta para `/SAROO/mcuapp.bin`.
