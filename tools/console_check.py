#!/usr/bin/env python3
"""Primeira conferida com o SAROO dentro do Saturn, sem ninguém digitando: espera a porta USB sumir (cartucho saiu
do Mac) e voltar (Saturn ligado, cabo de novo no Mac), confere o módulo, injeta o agente, espera um jogo abrir pelo
menu e lê a memória do Saturn por ele.   uv run --with pyserial tools/console_check.py [minutos de espera]

Ordem no console: Saturn ligado no menu do SAROO -> cabo USB -> abrir um jogo. Tirar o cabo antes de desligar.
"""
import glob, hashlib, sys, time

import saroo

PORT = "/dev/cu.usbmodem*"
limit = time.time() + 60 * float(sys.argv[1] if len(sys.argv) > 1 else 110)


def say(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def wait(present):
    while bool(glob.glob(PORT)) != present:
        if time.time() > limit:
            say("tempo esgotado esperando a porta", "voltar" if present else "sumir")
            sys.exit(2)
        time.sleep(0.5)


say("esperando o SAROO sair do Mac…")
wait(False)
say("porta sumiu; esperando voltar (Saturn ligado primeiro, cabo depois)…")
wait(True)
time.sleep(2)
s = saroo.Saroo()
say("porta de volta:", " | ".join(l.strip() for l in s.cmd("info").splitlines() if "link" in l or "usb " in l))
say("FPGA id/versão:", s.dump(0x60000000, 4).hex(), "migalhas:", s.dump(0x3800B000, 16).hex())
say("ssfirm na SDRAM começa com:", s.dump(0x61000000, 16).hex())
ctl = saroo.agent_install(s)
say("agente:", ctl)
start = ctl["launches"]
say("abra um jogo pelo menu do SAROO…")
while True:
    if time.time() > limit:
        say("tempo esgotado esperando um jogo abrir")
        sys.exit(3)
    try:
        ctl = saroo.agent_install(s)  # repõe o desvio se o MCU recarregou o ssfirm
    except Exception as e:
        say("porta caiu:", e)
        sys.exit(4)
    if ctl["launches"] != start:
        break
    time.sleep(1)
say("jogo iniciado:", ctl)
for attempt in range(30):
    ip = saroo.agent_read(s, [(0x06002000, 512)], 2.0)
    if ip:
        break
    time.sleep(1)
if not ip:
    say("o agente NÃO respondeu em 30 tentativas (o jogo não usa o despacho de interrupção da BIOS?)", saroo.agent_install(s))
    sys.exit(5)
md5 = hashlib.md5(ip).hexdigest()
say("agente respondeu. cabeçalho:", ip[:16], ip[0x20:0x30], ip[0x60:0x80])
if ip.startswith(b"SEGA SEGASATURN "):
    try:
        say("md5", md5, "-> RetroAchievements:", saroo.ra_get("r=gameid&m=" + md5))
    except Exception as e:
        say("consulta ao RetroAchievements falhou:", e)
t, n = time.time(), 0
while time.time() - t < 5:  # ritmo: quantas fotos de 256 bytes por segundo pelo cabo
    n += bool(saroo.agent_read(s, [(0x06000000, 256)], 0.5))
say(f"{n / 5:.1f} fotos/s de 256 bytes; estado final:", saroo.agent_install(s))
say("OK: memória do Saturn lida pelo agente")
