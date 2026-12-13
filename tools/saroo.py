#!/usr/bin/env python3
"""Fala com o monitor USB do SAROO (fw-usbtest ou módulo fw-link).   uv run --with pyserial tools/saroo.py ...

  saroo.py info
  saroo.py rd 60000004 8 2              # 8 registradores de 16 bits do FPGA
  saroo.py wr 61000000 12345678
  saroo.py dump 08000000 20000 boot.bin # memória -> arquivo
  saroo.py load 24010000 arquivo.bin    # arquivo -> memória (confere CRC)
  saroo.py boot fw-usbtest/build/mcuapp.bin          # roda outra imagem de ITCM sem trocar o cartão
  saroo.py wrboot fw-usbtest/build/mcuapp.bin        # idem a partir de qualquer monitor (até do módulo fw-link)
  saroo.py chain mcuapp.orig.bin        # firmware ORIGINAL + porta USB ao lado, tudo pela RAM (bancada)
  saroo.py patch mcuapp.orig.bin mcuapp.bin   # gera o mcuapp.bin para o cartão (instalação permanente)
  saroo.py put arquivo /SAROO/x.bin     # grava no cartão SD pelo cabo (só com o módulo fw-link rodando)
  saroo.py get /SAROO/saroocfg.txt cfg.txt
  saroo.py ls /SAROO/ISO                # lista uma pasta do cartão
  saroo.py saves ~/Backups              # copia os saves do Saturn (SS_SAVE.BIN) com data e lista os jogos
  saroo.py "tv SAROO Link 192.168.0.50" # texto na linha de baixo do menu do SAROO na TV (até 40 letras)
  saroo.py agent                        # injeta o agente do Saturn na SDRAM (antes de abrir o jogo) e mostra o estado
  saroo.py peek 06002020 10             # lê memória do Saturn com o jogo rodando (pelo agente)
  saroo.py ra [/SAROO/ISO]              # identifica os jogos do cartão no RetroAchievements (hash do disco pelo cabo)
  saroo.py install mcuapp.orig.bin      # instala no cartão: mculink.bin + mcuapp.bin (original + gancho)
  SAROO_PORT=socket://saroolink.local:9039 saroo.py info   # o mesmo pela rede, com o ESP32 (firmware/) no lugar do cabo
  saroo.py wdt                          # arma o watchdog (~32 s): sem conversa pela USB, o SAROO reinicia do cartão
"""
import glob, hashlib, json, re, struct, sys, time, urllib.request, zlib
import serial  # pip install pyserial

STAGE = 0x24010000  # AXI SRAM: onde uma imagem de ITCM espera o "boot"
LINK = 0x38000000   # D3 SRAM: onde o módulo fw-link mora
PROMPT = b"SAROO> "
HERE = __import__("os").path.dirname(__import__("os").path.abspath(__file__))
MODULE, HOOK = HERE + "/../fw-link/build/mculink.bin", HERE + "/../fw-link/build/hook.bin"
# Agente do lado do Saturn (ss-agent/): mora na SDRAM do cartucho, Saturn 0x02F00000 = MCU 0x61F00000.
AGENT, AGENT_SS, AGENT_MCU = HERE + "/../ss-agent/build/agent.bin", 0x02F00000, 0x61F00000
SS_LITERAL = 0x61006344  # ssfirm v0.9: literal de read_1st com o endereço de patch_game (0x020073CC)
# Tratador de uma interrupção vaga: volta em modo thread (pilha principal), copia STAGE para o ITCM e salta.
# Serve tanto no monitor antigo (sem RTOS) quanto com o firmware original rodando (thread em PSP).
WRBOOT_STUB = bytes.fromhex(
    "72b61ef0040f0cbfeff30881eff3098103a0013088614ff08070c861704700bf002080f31488bff36f8f1448016841f00201016012480021016012484ff0ff310822c0f80011"
    "40f8041b013af9d10e480949002250f8043b42f8043b0439f9dcbff34f8fbff36f8f0022136883f30888536862b6184700bf443322110408084010e000e080e100e000000124")


class Saroo:
    def __init__(self, fresh=False):
        if url := __import__("os").environ.get("SAROO_PORT"):  # pelo Saturn Link na rede: socket://saroolink.local:9039
            self.s = serial.serial_for_url(url, timeout=3)
            self.s.write(b"\r")
            self.s.read_until(PROMPT)
            return
        t = time.time()
        while fresh and glob.glob("/dev/cu.usbmodem*") and time.time() - t < 3:  # a porta antiga ainda não sumiu
            time.sleep(0.05)
        while not (p := glob.glob("/dev/cu.usbmodem*")):  # o macOS pode levar ~25 s para recriar a porta
            if time.time() - t > 45:
                sys.exit("SAROO não apareceu em /dev/cu.usbmodem*")
            time.sleep(0.2)
        time.sleep(0.5)
        self.s = serial.Serial(p[0], 115200, timeout=3)
        time.sleep(0.3)
        self.s.reset_input_buffer()

    def cmd(self, line):
        self.s.write(line.encode() + b"\r")
        return self.s.read_until(PROMPT).decode(errors="replace")

    def dump(self, addr, n):
        self.s.write(b"dump %x %x\r" % (addr, n))
        while not (line := self.s.readline()).startswith(b"DUMP "):
            if not line:
                sys.exit("sem resposta")
        data = b""
        while len(data) < n and (chunk := self.s.read(n - len(data))):
            data += chunk
        self.s.read_until(PROMPT)
        return data

    def load(self, addr, data):
        self.s.write(b"load %x %x\r" % (addr, len(data)))
        while not (line := self.s.readline()).startswith(b"LOAD"):
            if not line:
                sys.exit("monitor sem comando load (use wrboot)")
        self.s.write(data)
        r = self.s.read_until(PROMPT).decode(errors="replace")
        if "crc %08x" % zlib.crc32(data) not in r:
            sys.exit(f"CRC não bateu em {addr:08x}: {r!r}")

    def fput(self, path, data):  # só no módulo fw-link (usa o FatFs do firmware original)
        self.s.write(b"fput %x %s\r" % (len(data), path.encode()))
        while not (line := self.s.readline()).startswith(b"FPUT"):
            if not line or line.startswith(b"err"):
                sys.exit(f"fput {path}: {line!r}")
        self.s.write(data)
        self.s.timeout = 30
        r = self.s.read_until(PROMPT).decode(errors="replace")
        self.s.timeout = 3
        if "crc %08x err 0" % zlib.crc32(data) not in r:
            sys.exit(f"fput {path}: {r!r}")

    def fget(self, path):
        self.s.write(b"fget %s\r" % path.encode())
        while not (line := self.s.readline()).startswith(b"DUMP "):
            if not line or line.startswith(b"err"):
                sys.exit(f"fget {path}: {line!r}")
        n, data = int(line.split()[1]), b""
        while len(data) < n and (chunk := self.s.read(n - len(data))):
            data += chunk
        self.s.read_until(PROMPT)
        return data

    def fread(self, path, off, n):
        self.s.write(b"fread %x %x %s\r" % (off, n, path.encode()))
        while not (line := self.s.readline()).startswith(b"DUMP "):
            if not line or line.startswith(b"err"):
                sys.exit(f"fread {path}: {line!r}")
        n, data = int(line.split()[1]), b""
        while len(data) < n and (chunk := self.s.read(n - len(data))):
            data += chunk
        self.s.read_until(PROMPT)
        return data

    def snap(self, n, ms):  # módulo fw-link: uma foto da lista do agente numa ida e volta; None = Saturn não respondeu
        self.s.write(b"snap %x %d\r" % (n, ms))
        while not (line := self.s.readline()).startswith(b"DUMP "):
            if not line:
                sys.exit("sem resposta")
        got, data = int(line.split()[1]), b""
        while len(data) < got and (chunk := self.s.read(got - len(data))):
            data += chunk
        self.s.read_until(PROMPT)
        return data if got == n else None

    def ls(self, path):  # [(é_pasta, tamanho, nome)]
        out = []
        for line in self.cmd("ls " + path).splitlines():
            if line[:2] in ("d ", "f "):
                out.append((line[0] == "d", int(line[2:12]), line[13:]))
        return out

    def put_checked(self, path, data):
        self.fput(path, data)
        if self.fget(path) != data:
            sys.exit(f"{path}: releitura do cartão não bateu")
        print(f"{path}: {len(data)} bytes gravados e conferidos")

    def boot(self, image):
        image += b"\0" * (-len(image) % 4)
        self.load(STAGE, image)
        self.s.write(b"boot %x %x 1\r" % (STAGE, len(image)))  # 1 = regulador USB ligado, como o bootloader entrega
        time.sleep(0.3)
        self.s.close()


def agent_install(s):
    """Põe o agente na SDRAM e desvia a partida de jogo do ssfirm para ele. Só RAM: some ao desligar, cartão intacto."""
    want, lit = struct.pack(">I", AGENT_SS), s.dump(SS_LITERAL, 4)
    if lit != want:
        if lit != struct.pack(">I", 0x020073CC) or s.dump(0x610065D8, 8) != bytes.fromhex("00026303cbf0400e"):
            sys.exit(f"o ssfirm na SDRAM não é o v0.9 esperado (literal = {lit.hex()}); nada alterado")
        blob = open(AGENT, "rb").read()
        s.load(AGENT_MCU, blob)
        assert s.dump(AGENT_MCU, len(blob)) == blob, "releitura do agente não bateu"
        s.load(SS_LITERAL, want)  # por último: até aqui o Saturn ainda chama o patch_game original
        assert s.dump(SS_LITERAL, 4) == want
    if not hasattr(s, "has_snap"):
        s.has_snap, s.agent_list = "DUMP" in s.cmd("snap 0 1"), None
    ctl = struct.unpack(">4s6I", s.dump(AGENT_MCU + 0x400, 28))
    return dict(zip(("magic", "req", "done", "busy", "old", "launches", "copies"), ctl))


def agent_read(s, ranges, timeout=1.0):
    """Lê memória do Saturn: [(endereço, tamanho)] -> bytes, tudo do mesmo instante. None se o agente não respondeu."""
    assert sum(n for _, n in ranges) <= 0x1000, "foto de mais de 4 KB trava o jogo (a cópia roda na interrupção dele)"
    if getattr(s, "has_snap", False):  # caminho rápido: o módulo pede, espera e devolve; ele retira o pedido se falhar
        lst = b"".join(struct.pack(">II", a, n) for a, n in ranges) + bytes(8)
        if lst != getattr(s, "agent_list", None):
            time.sleep(0.01)  # uma cópia de um pedido retirado ainda pode estar andando na lista antiga
            s.load(AGENT_MCU + 0x1000, lst)
            s.agent_list = lst
        end = time.time() + timeout
        while (data := s.snap(sum(n for _, n in ranges), 100)) is None and time.time() < end:
            pass
        return data
    done = s.dump(AGENT_MCU + 0x408, 4)
    if s.dump(AGENT_MCU + 0x404, 4) != done:  # pedido antigo sem resposta: retira antes de mexer na lista,
        s.load(AGENT_MCU + 0x404, done)       # o agente nunca pode andar numa lista escrita pela metade
        time.sleep(0.01)
    s.load(AGENT_MCU + 0x1000, b"".join(struct.pack(">II", a, n) for a, n in ranges) + bytes(8))
    req = struct.pack(">I", (struct.unpack(">I", done)[0] + 1) & 0xFFFFFFFF)
    s.load(AGENT_MCU + 0x404, req)  # pedido; o agente copia na próxima interrupção e responde DONE = REQ
    end = time.time() + timeout
    while s.dump(AGENT_MCU + 0x408, 4) != req:
        if time.time() > end:
            return None
    return s.dump(AGENT_MCU + 0x2000, sum(n for _, n in ranges))


def ra_hash(s, folder):
    """Hash que o RetroAchievements usa no Saturn (console 39): MD5 dos 512 primeiros bytes de dados do setor 0 da trilha 1."""
    files = [n for d, _, n in s.ls(folder) if not d and not n.startswith("._")]
    cue, img = next((n for n in files if n.lower().endswith(".cue")), None), None
    if cue and (m := re.search(rb'FILE\s+"([^"]+)"', s.fget(f"{folder}/{cue}"))):
        img = m.group(1).decode(errors="replace")
    if not cue or img not in files:  # ponytail: sem .cue (ou .cue apontando arquivo que não existe) pega a primeira imagem da pasta; ler .ccd/.mds se aparecer disco com trilha 1 em outro arquivo
        img = next((n for n in files if n.lower().endswith((".iso", ".img", ".bin", ".mdf"))), None)
    if not img:
        return None
    head = s.fread(f"{folder}/{img}", 0, 16 + 512)
    data = head[16:] if head[:12] == b"\0" + b"\xff" * 10 + b"\0" else head[:512]  # setor de 2352 bytes começa com a sincronia
    if not data.startswith(b"SEGA SEGASATURN "):
        return None
    return hashlib.md5(data).hexdigest(), data[0x20:0x2A].decode("ascii", "replace").strip(), data[0x60:0xD0].decode("ascii", "replace").strip()


def ra_get(query):  # API de cliente do RetroAchievements; essas duas consultas não pedem conta
    req = urllib.request.Request("https://retroachievements.org/dorequest.php?" + query, headers={"User-Agent": "saroo-net/0.1"})
    return json.load(urllib.request.urlopen(req, timeout=20))


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


STOCK_SHA = "5dc0f912fda00011f1644f1d08d0f3d390e2dbd93b17afe4c5262a3575f29207"  # mcuapp.bin do firm_v0.9


def patch(stock, hook):
    """mcuapp.bin original + gancho (fw-link/hook.S): depois de montar o cartão ele carrega /SAROO/mculink.bin."""
    assert hashlib.sha256(stock).hexdigest() == STOCK_SHA, "só o mcuapp.bin do firm_v0.9 é suportado"
    assert len(stock) == 0xF440 and stock[0x8616:0x861A] == bytes.fromhex("02f0cffb")  # bl saturn_config
    return stock[:0x8616] + hook[0x8616:0x861A] + stock[0x861A:] + hook[0xF440:]


def main():
    a = sys.argv[1:]
    if not a:
        sys.exit(__doc__)
    if a[0] == "patch":  # não precisa do SAROO conectado
        open(a[2], "wb").write(patch(open(a[1], "rb").read(), open(HOOK, "rb").read()))
        return print(f"{a[2]}: original + gancho. Copie junto {MODULE} como /SAROO/mculink.bin")
    s = Saroo()
    if a[0] == "dump":
        data = s.dump(int(a[1], 16), int(a[2], 16))
        open(a[3], "wb").write(data)
        print(f"{len(data)}/{int(a[2], 16)} bytes -> {a[3]}")
    elif a[0] == "load":
        s.load(int(a[1], 16), open(a[2], "rb").read())
        print("ok")
    elif a[0] == "boot":
        s.boot(open(a[1], "rb").read())
        print(Saroo(fresh=True).cmd("info"))
    elif a[0] == "wrboot":
        img = open(a[1], "rb").read()
        img += b"\0" * (-len(img) % 4)
        stub = WRBOOT_STUB.replace(struct.pack("<I", 0x11223344), struct.pack("<I", len(img)))
        for base, data in ((STAGE - 0x10000, stub), (STAGE, img)):
            if "eco:" in s.cmd("load 0 0"):  # monitor antigo: palavra por palavra
                for i in range(0, len(data), 4):
                    assert "ok" in s.cmd("wr %x %x" % (base + i, u32(data, i)))
                assert s.dump(base, len(data)) == data, "releitura não bateu"
            else:
                s.load(base, data)
        s.cmd("wr %x %x" % ((16 + 100) * 4, STAGE - 0x10000 + 1))  # vetor da interrupção 100 (vaga) -> stub
        s.cmd("wr e000e10c 10")  # habilita a 100
        s.s.write(b"wr e000e20c 10\r")  # e dispara
        time.sleep(0.3)
        s.s.close()
        print(Saroo(fresh=True).cmd("info"))
    elif a[0] == "put":
        s.put_checked(a[2], open(a[1], "rb").read())
    elif a[0] == "get":
        data = s.fget(a[1])
        open(a[2], "wb").write(data)
        print(f"{a[1]}: {len(data)} bytes -> {a[2]}")
    elif a[0] == "saves":  # cópia datada dos saves internos (todos os jogos ficam num arquivo só)
        data = s.fget("/SAROO/SS_SAVE.BIN")
        assert data.startswith(b"Saroo Save File"), "SS_SAVE.BIN com cabeçalho estranho"
        out = f"{a[1] if len(a) > 1 else '.'}/SS_SAVE-{time.strftime('%Y%m%d-%H%M%S')}.BIN"
        open(out, "wb").write(data)
        ids = [data[i:i + 16].decode("ascii", "replace").strip() for i in range(16, 0x4000, 16) if data[i] not in (0, 0xFF)]
        print(f"{len(data)} bytes -> {out}\njogos com save: " + ", ".join(ids))
    elif a[0] == "agent":
        print(agent_install(s))
    elif a[0] == "peek":  # memória do Saturn pelo agente (precisa de um jogo rodando)
        if agent_install(s)["launches"] == 0:
            print("agente instalado, mas nenhum jogo foi iniciado depois disso")
        data = agent_read(s, [(int(a[1], 16), int(a[2], 16) if len(a) > 2 else 16)])
        print(data.hex(" ") if data else "agente não respondeu (jogo rodando?)")
    elif a[0] == "ra":
        base = a[1] if len(a) > 1 else "/SAROO/ISO"
        titles = {}
        try:
            titles = {int(k): v for k, v in ra_get("r=gameslist&c=39").get("Response", {}).items()}
        except Exception as e:
            print("lista de títulos indisponível:", e)
        for is_dir, _, name in s.ls(base):
            if not is_dir:
                continue
            h = ra_hash(s, f"{base}/{name}")
            if not h:
                print(f"{name}: sem imagem de Saturn legível")
                continue
            gid = ra_get("r=gameid&m=" + h[0]).get("GameID", 0)
            print(f"{name}: {h[1]} md5 {h[0]} -> " + (f"RA {gid} {titles.get(gid, '')}" if gid else "não cadastrado no RA"))
    elif a[0] == "install":  # pelo módulo já rodando: grava no cartão o módulo e o mcuapp.bin original + gancho
        s.put_checked("/SAROO/mculink.bin", open(MODULE, "rb").read())
        s.put_checked("/SAROO/mcuapp.bin", patch(open(a[1], "rb").read(), open(HOOK, "rb").read()))
    elif a[0] == "chain":
        mod = bytearray(open(MODULE, "rb").read())
        if a[2:] != ["sd"]:  # "sd": não pré-carrega, o gancho tem de achar /SAROO/mculink.bin no cartão
            struct.pack_into("<I", mod, 12, 0xB007B007)  # arma: o gancho usa este módulo da RAM uma vez
            s.load(LINK, bytes(mod))
        else:
            s.cmd("wr %x 0" % LINK)  # apaga a marca do módulo antigo na RAM
        s.boot(patch(open(a[1], "rb").read(), open(HOOK, "rb").read()))
        print(Saroo(fresh=True).cmd("info"))
    elif a[0] == "wdt":
        for line in ("wr 58004800 cccc", "wr 58004800 5555", "wr 58004804 6", "wr 58004808 fff", "wr 58004800 aaaa"):
            s.cmd(line)
        print("watchdog armado (~32 s)")
    else:
        print(s.cmd(" ".join(a)))


if __name__ == "__main__":
    main()
