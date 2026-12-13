#!/usr/bin/env python3
"""RetroAchievements no Saturn de verdade, protótipo no Mac (o ESP32 fará o mesmo depois, sem computador).

  Saturn <-> SAROO <-USB-> Mac: agente no Saturn copia a memória pedida -> rcheevos avalia -> retroachievements.org

  RA_USER=... RA_PASSWORD=... uv run --with pyserial tools/ra.py     # ou RA_TOKEN no lugar da senha
  uv run --with pyserial tools/ra.py test                            # autoteste, sem SAROO e sem conta

Ordem no console: Saturn ligado no menu do SAROO -> cabo USB -> este programa -> abrir o jogo pelo menu.
Conquistas em softcore (hardware real não é verificado pelo RetroAchievements).
"""
import ctypes, hashlib, io, json, os, struct, subprocess, sys, time, urllib.request, zipfile
from ctypes import CFUNCTYPE, POINTER, Structure, c_char, c_char_p, c_float, c_int, c_size_t, c_uint8, c_uint32, c_void_p

import saroo

HERE = os.path.dirname(os.path.abspath(__file__))
RCHEEVOS = HERE + "/../third_party/rcheevos"
COMMIT = "eea6461f172d37d36b0d56568f13a505e0a9fd86"  # o mesmo rcheevos do SC64 Link
LIB = HERE + "/ra/build/librcheevos.dylib"
RAM, BLOCK = 0x200000, 16
# RetroAchievements enxerga a RAM do Saturn como os emuladores a guardam: palavras de 16 bits na ordem do PC.
# O console é big-endian, então o byte do endereço A do RA está em A ^ 1 no Saturn. Conferir no console
# com um valor conhecido; se as conquistas não baterem, SWAP = 0 é o primeiro botão a girar.
SWAP = int(os.environ.get("RA_SWAP", "1"))


def build():
    if not os.path.exists(RCHEEVOS + "/include/rc_client.h"):
        print("baixando rcheevos", COMMIT[:7])
        data = urllib.request.urlopen(f"https://github.com/RetroAchievements/rcheevos/archive/{COMMIT}.zip", timeout=60).read()
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            root = z.namelist()[0]
            for name in z.namelist():
                rel = name[len(root):]
                if rel.startswith(("src/", "include/", "LICENSE")) and not name.endswith("/"):
                    os.makedirs(os.path.dirname(f"{RCHEEVOS}/{rel}"), exist_ok=True)
                    open(f"{RCHEEVOS}/{rel}", "wb").write(z.read(name))
    shim = HERE + "/ra/shim.c"
    if not os.path.exists(LIB) or os.path.getmtime(LIB) < os.path.getmtime(shim):
        os.makedirs(os.path.dirname(LIB), exist_ok=True)
        src = [f"{RCHEEVOS}/src/{d}/{f}" for d in ("client", "runtime", "api", "util") for f in sorted(os.listdir(f"{RCHEEVOS}/src/{d}"))
               if f.endswith(".c") and f != "rc_client_raintegration.c"]
        subprocess.check_call(["cc", "-shared", "-O2", "-w", "-DRC_DISABLE_LUA", "-DRC_NO_THREADS", f"-I{RCHEEVOS}/include",
                               f"-I{RCHEEVOS}/src", "-o", LIB, shim, *src])
    return ctypes.CDLL(LIB)


def real(a):  # endereço do RA -> endereço no Saturn
    return 0x00200000 + a if a < 0x100000 else 0x06000000 + a - 0x100000


PHOTO = 1024  # bytes por foto: a cópia roda dentro da interrupção do jogo a ~3 µs por byte (medido no console)


def groups(ranges, limit):
    """Reparte as faixas em fotos de até limit bytes, na mesma ordem. ponytail: conjunto maior que uma foto deixa
    de ser do mesmo instante; se uma conquista depender disso, juntar as faixas dela na mesma foto."""
    out, size = [], 0
    for a, n in ranges:
        while n:
            k = min(n, limit - size)
            out.append((a, k))
            a, n, size = a + k, n - k, size + k
            if size == limit:
                yield out
                out, size = [], 0
    if out:
        yield out


class Mirror:
    """Mantém ra_mem (shim.c) igual à memória do Saturn nos blocos que o rcheevos pediu."""

    def __init__(self, lib, read):
        self.lib, self.read, self.ranges = lib, read, []  # read([(endereço, tamanho)]) -> bytes ou None
        self.mem = (c_uint8 * RAM).in_dll(lib, "ra_mem")
        self.state = (c_uint8 * (RAM // BLOCK)).in_dll(lib, "ra_state")
        self.changed = c_int.in_dll(lib, "ra_changed")

    def sync(self):
        if self.changed.value or not self.ranges:
            self.changed.value, self.ranges = 0, []
            for b in (i for i, v in enumerate(bytes(self.state)) if v):  # blocos vizinhos viram uma faixa só
                if self.ranges and self.ranges[-1][0] + self.ranges[-1][1] == b * BLOCK and b * BLOCK != 0x100000:
                    self.ranges[-1][1] += BLOCK
                else:
                    self.ranges.append([b * BLOCK, BLOCK])
        if not self.ranges:
            time.sleep(1 / 60)  # jogo sem nada vigiado (conjunto vazio): não girar em falso
            return True
        data = b""
        for group in groups(self.ranges, PHOTO):
            part = self.read([(real(a), n) for a, n in group])
            if part is None:
                return False
            data += part
        o = 0
        for a, n in self.ranges:
            chunk = bytearray(data[o:o + n])
            if SWAP:
                chunk[0::2], chunk[1::2] = chunk[1::2], chunk[0::2]
            ctypes.memmove(ctypes.addressof(self.mem) + a, bytes(chunk), n)
            ctypes.memset(ctypes.addressof(self.state) + a // BLOCK, 2, n // BLOCK)
            o += n
        return True


# ---------------------------------------------------------------- rc_client pelo ctypes

class Request(Structure):
    _fields_ = [("url", c_char_p), ("post_data", c_char_p), ("content_type", c_char_p)]


class Response(Structure):
    _fields_ = [("body", c_char_p), ("body_length", c_size_t), ("http_status_code", c_int)]


class Achievement(Structure):
    _fields_ = [("title", c_char_p), ("description", c_char_p), ("badge_name", c_char * 8), ("measured_progress", c_char * 24),
                ("measured_percent", c_float), ("id", c_uint32), ("points", c_uint32)]


class Bucket(Structure):
    _fields_ = [("achievements", POINTER(POINTER(Achievement))), ("num_achievements", c_uint32), ("label", c_char_p),
                ("subset_id", c_uint32), ("bucket_type", c_uint8)]


class AchievementList(Structure):
    _fields_ = [("buckets", POINTER(Bucket)), ("num_buckets", c_uint32)]


class Event(Structure):
    _fields_ = [("type", c_uint32), ("achievement", POINTER(Achievement))]


class User(Structure):
    _fields_ = [("display_name", c_char_p), ("username", c_char_p), ("token", c_char_p), ("score", c_uint32), ("score_casual", c_uint32)]


class Game(Structure):
    _fields_ = [("id", c_uint32), ("console_id", c_uint32), ("title", c_char_p), ("hash", c_char_p)]


class Summary(Structure):
    _fields_ = [("num_core_achievements", c_uint32), ("num_unofficial_achievements", c_uint32), ("num_unlocked_achievements", c_uint32),
                ("num_unsupported_achievements", c_uint32), ("points_core", c_uint32), ("points_unlocked", c_uint32),
                ("beaten_time", ctypes.c_int64), ("completed_time", ctypes.c_int64)]  # inteira: a biblioteca preenche tudo


SERVER_DONE = CFUNCTYPE(None, POINTER(Response), c_void_p)
SERVER_CALL = CFUNCTYPE(None, POINTER(Request), SERVER_DONE, c_void_p, c_void_p)
CALLBACK = CFUNCTYPE(None, c_int, c_char_p, c_void_p, c_void_p)
ON_EVENT = CFUNCTYPE(None, POINTER(Event), c_void_p)


@SERVER_CALL
def server_call(request, done, done_data, client):
    r = request.contents
    try:
        req = urllib.request.Request(r.url.decode(), data=r.post_data, headers={"User-Agent": "SarooLink/0.1 rcheevos/12"})
        with urllib.request.urlopen(req, timeout=30) as f:
            body, status = f.read(), f.status
    except urllib.error.HTTPError as e:
        body, status = e.read(), e.code
    except Exception as e:
        body, status = str(e).encode(), -1  # RC_API_SERVER_RESPONSE_CLIENT_ERROR
    done(ctypes.byref(Response(body, len(body), status)), done_data)


def notify(title, text):
    print(f"*** {title}: {text}")
    subprocess.run(["osascript", "-e", f"display notification {json.dumps(text)} with title {json.dumps(title)}"], capture_output=True)


@ON_EVENT
def on_event(event, client):
    e = event.contents
    if e.type == 1:  # RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED
        a = e.achievement.contents
        notify(f"Conquista: {a.title.decode()} ({a.points})", a.description.decode())
    elif e.type == 15:
        notify("RetroAchievements", "jogo zerado: todas as conquistas")
    elif e.type in (16, 17, 18):
        print("servidor:", {16: "erro", 17: "sem conexão, conquista pendente", 18: "reconectado"}[e.type])


def wait(lib, begin, *args):
    """Chama rc_client_begin_*(…, callback) e devolve o erro (None = deu certo). As chamadas ao servidor são síncronas."""
    out = []
    cb = CALLBACK(lambda result, error, client, data: out.append(None if result == 0 else (error or b"?").decode()))
    getattr(lib, begin)(*args, cb, None)
    return out[0] if out else "sem resposta"


def run():
    user, password, token = os.environ.get("RA_USER"), os.environ.get("RA_PASSWORD"), os.environ.get("RA_TOKEN")
    if not user or not (password or token):
        sys.exit("defina RA_USER e RA_PASSWORD (ou RA_TOKEN) no ambiente")
    lib = build()
    lib.rc_client_create.restype = c_void_p
    lib.rc_client_get_user_info.restype, lib.rc_client_get_game_info.restype = POINTER(User), POINTER(Game)
    for f in ("rc_client_begin_login_with_password", "rc_client_begin_login_with_token"):
        getattr(lib, f).argtypes = [c_void_p, c_char_p, c_char_p, CALLBACK, c_void_p]
    lib.rc_client_begin_load_game.argtypes = [c_void_p, c_char_p, CALLBACK, c_void_p]
    for f in ("rc_client_get_user_info", "rc_client_get_game_info", "rc_client_unload_game", "ra_frame", "rc_client_idle"):
        getattr(lib, f).argtypes = [c_void_p]
    lib.rc_client_set_hardcore_enabled.argtypes = [c_void_p, c_int]
    lib.rc_client_set_event_handler.argtypes = [c_void_p, ON_EVENT]
    lib.rc_client_get_user_game_summary.argtypes = [c_void_p, POINTER(Summary)]

    rc = lib.rc_client_create(ctypes.cast(lib.ra_read, c_void_p), server_call)
    lib.rc_client_set_hardcore_enabled(rc, 0)
    lib.rc_client_set_event_handler(rc, on_event)
    err = wait(lib, "rc_client_begin_login_with_token" if token else "rc_client_begin_login_with_password", rc, user.encode(),
               (token or password).encode())
    if err:
        sys.exit("login no RetroAchievements falhou: " + err)
    print("conta:", lib.rc_client_get_user_info(rc).contents.display_name.decode())

    s = saroo.Saroo()
    mirror = Mirror(lib, lambda ranges: saroo.agent_read(s, ranges, 0.5))
    launches, loaded, frames, aborted, last = None, False, 0, 0, time.time()
    while True:
        ctl = saroo.agent_install(s)  # o MCU recarrega o ssfirm ao voltar para o menu: repõe o desvio se sumiu
        if ctl["launches"] != launches:  # outro jogo abriu: identifica pela cópia do IP.BIN que a BIOS deixa na RAM
            launches = ctl["launches"]
            if loaded:
                lib.rc_client_unload_game(rc)
                loaded = False
            ctypes.memset(ctypes.addressof(mirror.state), 0, RAM // BLOCK)
            mirror.ranges = []
            ip = saroo.agent_read(s, [(0x06002000, 512)], 2.0) if launches else None
            if not ip or not ip.startswith(b"SEGA SEGASATURN "):
                print("esperando um jogo abrir pelo menu do SAROO…" if not ip else "RAM sem cabeçalho de jogo de Saturn")
                time.sleep(1)
                launches = None if launches and not ip else launches
                continue
            md5 = hashlib.md5(ip).hexdigest()
            print("jogo:", ip[0x20:0x2A].decode("ascii", "replace").strip(), ip[0x60:0xD0].decode("ascii", "replace").strip(), "md5", md5)
            err = wait(lib, "rc_client_begin_load_game", rc, md5.encode())
            if err:
                print("RetroAchievements não abriu esse jogo:", err)
                continue
            loaded, summary = True, Summary()
            lib.rc_client_get_user_game_summary(rc, ctypes.byref(summary))
            print(f"{lib.rc_client_get_game_info(rc).contents.title.decode()}: {summary.num_unlocked_achievements}/{summary.num_core_achievements} conquistas")
            lib.rc_client_create_achievement_list.restype = POINTER(AchievementList)
            lib.rc_client_create_achievement_list.argtypes = [c_void_p, c_int, c_int]
            got = lib.rc_client_create_achievement_list(rc, 1, 0).contents  # as oficiais, agrupadas por estado
            for b in (got.buckets[i] for i in range(got.num_buckets)):
                print(f"  [{b.label.decode()}]")
                for a in (b.achievements[i].contents for i in range(b.num_achievements)):
                    print(f"    {a.points:3d}  {a.title.decode()}: {a.description.decode()}")
        if not loaded:
            time.sleep(1)
            continue
        for _ in range(120):  # ~2 s de quadros entre uma conferida no agente e outra
            tick = time.time()
            if mirror.sync():
                frames += 1
                aborted += not lib.ra_frame(rc)
                # ponytail: 60 por segundo no relógio do Mac (uma foto leva ~14 ms, dava 72/s no console);
                # contar os VBlanks do próprio Saturn no agente se alguma conquista depender de tempo exato
                time.sleep(max(0, tick + 1 / 60 - time.time()))
            else:
                lib.rc_client_idle(rc)  # jogo parado (carregando, menu): mantém a sessão viva
                break
        if time.time() - last > 30:
            print(f"{frames} quadros avaliados ({aborted} refeitos), {sum(n for _, n in mirror.ranges)} bytes vigiados em {len(mirror.ranges)} faixas")
            last = time.time()


# ---------------------------------------------------------------- autoteste

class FakeSaroo:
    """SDRAM do cartucho + um Saturn de mentira que faz o que ss-agent/agent.S faz (pedido REQ -> cópia -> DONE)."""

    def __init__(self):
        self.sdram, self.ram = bytearray(0x10000), {}  # ram: endereço do Saturn -> byte

    def load(self, addr, data):
        o = addr - saroo.AGENT_MCU
        self.sdram[o:o + len(data)] = data
        if o == 0x404 and data != self.sdram[0x408:0x40C]:
            snap, p = 0x2000, 0x1000
            while (entry := struct.unpack_from(">II", self.sdram, p))[1]:
                for i in range(entry[1]):
                    self.sdram[snap] = self.ram.get(entry[0] + i, 0)
                    snap += 1
                p += 8
            self.sdram[0x408:0x40C] = data

    def dump(self, addr, n):
        o = addr - saroo.AGENT_MCU
        return bytes(self.sdram[o:o + n])


def test():
    lib, s = build(), FakeSaroo()
    lib.ra_test_load.argtypes = [c_char_p]
    mirror = Mirror(lib, lambda ranges: saroo.agent_read(s, ranges, 0.1))
    # No console o valor 0x1234 (16 bits, big-endian) mora em 0x06012340; o RA chama isso de 0x112340, 16 bits.
    s.ram[0x06012340], s.ram[0x06012341] = 0x12, 0x34
    assert lib.ra_test_load(b"0x 112340=4660_0xH000010=7") == 0  # 0x1234 = 4660; e um byte na RAM baixa
    assert mirror.sync() and lib.ra_test_frame() == -1, "sem a memória espelhada o quadro tem de ser abandonado"
    assert mirror.sync() and lib.ra_test_frame() == -1  # cada leitura nova abandona um quadro, até a lista fechar
    assert mirror.sync() and mirror.ranges == [[0x10, 16], [0x112340, 16]], mirror.ranges
    assert lib.ra_test_frame() == 0  # condição falsa (byte ainda 0)
    s.ram[0x00200011] = 7  # 0x000010 do RA = 0x00200010 ^ 1 no Saturn
    assert mirror.sync() and lib.ra_test_frame() == 1, "a conquista devia disparar"
    print("ra self-test: pass")


if __name__ == "__main__":
    test() if sys.argv[1:] == ["test"] else run()
