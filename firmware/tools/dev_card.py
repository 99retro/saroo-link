"""The SAROO's SD card for dev_server.py: a folder of this computer behind the Link's file API
(firmware/src/files.cpp), with the same answers and the same refusals.

    python3 tools/dev_server.py                   a made-up card, a game running, a module without fmkdir (today's)
    python3 tools/dev_server.py --menu            no game running: the card cannot be reached (409)
    python3 tools/dev_server.py --mkdir           as if the SAROO's module had fmkdir
    python3 tools/dev_server.py --slow 200        uploads at 200 KB/s, to watch the progress
    python3 tools/dev_server.py --card DIR        DIR stands in for the card (it holds the SAROO folder)
"""
import json
import os
import shutil
import sys
import tempfile
import time
import urllib.parse

NOT_NOW = "the card can only be reached while a game is running"
KEEP = ["", "/iso", "/mcuapp.bin", "/mcuapp.orig.bin", "/mculink.bin", "/ssfirm.bin", "/ss_save.bin", "/ss_mems.bin", "/update"]
CONFIG = """# SAROO config file
[global]
lang_id = 1
sort_mode = 1


# Final Fight Revenge
[T-1248G   V1.004]
sector_delay = 2000


# DAYTONA USA (U)
# Fixes advanced and export routes booting to system
[MK-81200  V1.000]
sector_delay=500


# NiGHTS Into Dreams
[MK-81020  V1.000]
exmem_1M
M_06012345=0063
"""
GAMES = {"NiGHTS Into Dreams": 540 << 20, "Guardian Heroes": 380 << 20, "Radiant Silvergun": 610 << 20, "Sonic R": 470 << 20, "The King of Fighters '95": 0}


def option(name, default=""):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default


MENU, MKDIR, SLOW, CARD = "--menu" in sys.argv, "--mkdir" in sys.argv, int(option("--slow", 0)), option("--card")


def sample():
    """A card like the real one, without its gigabytes: the images are sparse files."""
    root = tempfile.mkdtemp(prefix="saroo-card-")
    base = os.path.join(root, "SAROO")
    for name, size in GAMES.items():
        folder = os.path.join(base, "ISO", name)
        os.makedirs(folder)
        if size:
            open(os.path.join(folder, name + ".cue"), "w").write('FILE "%s.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n' % name)
            open(os.path.join(folder, name + ".bin"), "wb").truncate(size)
            open(os.path.join(folder, "._" + name + ".cue"), "wb").write(b"\0" * 4096)  # what a Mac leaves behind
    for name, size in {"mcuapp.bin": 131072, "mcuapp.orig.bin": 131072, "mculink.bin": 30208, "ssfirm.bin": 98304, "SS_SAVE.BIN": 327680, "SS_MEMS.BIN": 8388608,
                       "cover.bin": 3 << 20}.items():
        open(os.path.join(base, name), "wb").truncate(size)
    open(os.path.join(base, "saroocfg.txt"), "w").write(CONFIG)
    for folder in ("BIN", "update"):
        os.makedirs(os.path.join(base, folder))
    return root


def path_ok(path):
    """card_path_ok of firmware/src/card_path.h."""
    parts = path.split("/")
    return (6 <= len(path.encode()) <= 250 and parts[0] == "" and parts[1].upper() == "SAROO" and "\\" not in path
            and all(31 < ord(c) != 127 for c in path) and not path.endswith(" ")
            and all(part and part not in (".", "..") and not part.startswith(" ") for part in parts[1:]))


def protected(path):
    rest = path[6:].lower()
    return rest in KEEP or rest.startswith("/update/")


class Card:
    def __init__(self):
        self.root = CARD or sample()
        self.previous = None

    def local(self, path):
        return os.path.join(self.root, *path.split("/")[1:])

    def refusal(self, path, writing):
        """What files.cpp's allowed() answers, or None."""
        if not path_ok(path):
            return 400, "not a path of the card"
        if writing and protected(path):
            return 403, "the SAROO needs this one as it is"
        if MENU:
            return 409, NOT_NOW
        return None

    def handle(self, request, status):
        """True when the request was one of the card's."""
        url = urllib.parse.urlsplit(request.path)
        query = dict(urllib.parse.parse_qsl(url.query))
        method = request.command
        say = lambda code, text, kind="text/plain", headers=(): self.say(request, code, text, kind, headers)
        status["files"] = not MENU
        if url.path == "/api/ls" and method == "GET":
            path = query.get("dir", "")
            refused = self.refusal(path, False)
            if refused or not os.path.isdir(self.local(path)):
                return say(*(refused or (404, "not on the card")))
            entries = [{"name": name, "dir": os.path.isdir(os.path.join(self.local(path), name)), "size": os.path.getsize(os.path.join(self.local(path), name))}
                       for name in os.listdir(self.local(path))]
            for entry in entries:
                entry["size"] = 0 if entry["dir"] else entry["size"]
            return say(200, json.dumps({"dir": path, "mkdir": bool(MKDIR), "entries": entries}), "application/json")
        if url.path == "/api/mkdir" and method == "POST":
            path = query.get("path", "")
            refused = self.refusal(path, True)
            if refused or not MKDIR:
                return say(*(refused or (501, "the SAROO's module does not have this command yet")))
            if os.path.exists(self.local(path)):
                return say(400, "already there")
            os.mkdir(self.local(path))
            return say(200, "ok")
        if url.path == "/api/rescan" and method == "POST":
            return say(200, "ok")
        if url.path == "/cfg/previous.txt" and self.previous is not None:
            return say(200, self.previous, "text/plain")
        if url.path == "/api/config":
            name = self.local("/SAROO/saroocfg.txt")
            if method == "GET":
                if MENU:
                    return say(200, CONFIG, "application/octet-stream", [("X-From", "link")])
                if not os.path.exists(name):
                    return say(404, "not on the card")
                return say(200, open(name, "rb").read(), "application/octet-stream", [("X-From", "card")])
            if method == "PUT":
                body = request.rfile.read(int(request.headers.get("Content-Length", 0)))
                if not body or len(body) > 30000:
                    return say(400, "empty, or over 30000 bytes: the SAROO would not read it whole")
                if MENU:
                    return say(409, NOT_NOW)
                self.previous = open(name, "rb").read() if os.path.exists(name) else self.previous
                open(name, "wb").write(body)
                return say(200, "ok")
        if url.path.startswith("/card/"):
            path = urllib.parse.unquote(url.path[5:])
            name = self.local(path)
            length = int(request.headers.get("Content-Length", 0))
            refused = self.refusal(path, method != "GET")
            if refused:
                if method == "PUT" and length <= 300000:
                    request.rfile.read(length)
                return say(*refused)
            if method == "GET":
                if not os.path.isfile(name):
                    return say(404, "not on the card")
                request.send_response(200)
                request.send_header("Content-Type", "application/octet-stream")
                request.send_header("Content-Length", str(os.path.getsize(name)))
                request.send_header("Content-Disposition", "attachment")
                request.end_headers()
                shutil.copyfileobj(open(name, "rb"), request.wfile)
                return True
            if method == "PUT":
                if not os.path.isdir(os.path.dirname(name)):
                    request.rfile.read(length)
                    return say(500, "the upload did not arrive whole; nothing was left on the card")
                with open(name, "wb") as out:
                    while length:
                        piece = request.rfile.read(min(length, 16384))
                        if not piece:  # the browser gave up: no piece of a file is left
                            out.close()
                            os.remove(name)
                            return True
                        out.write(piece)
                        length -= len(piece)
                        if SLOW:
                            time.sleep(len(piece) / (SLOW * 1024))
                return say(200, "ok")
            if method == "DELETE":
                if not os.path.exists(name):
                    return say(404, "not on the card")
                if os.path.isdir(name) and os.listdir(name):
                    return say(400, "refused by the card: a folder that is not empty, or a read-only file")
                os.rmdir(name) if os.path.isdir(name) else os.remove(name)
                return say(200, "ok")
        return False

    @staticmethod
    def say(request, code, text, kind, headers):
        body = text if isinstance(text, bytes) else text.encode()
        request.send_response(code)
        request.send_header("Content-Type", kind)
        request.send_header("Content-Length", str(len(body)))
        for name, value in headers:
            request.send_header(name, value)
        request.end_headers()
        request.wfile.write(body)
        return True


def install(handler, status):
    """Puts the card's requests in front of handler's own."""
    card = Card()
    get, post = handler.do_GET, handler.do_POST
    handler.do_GET = lambda self: card.handle(self, status) or get(self)
    handler.do_POST = lambda self: card.handle(self, status) or post(self)
    handler.do_PUT = handler.do_DELETE = lambda self: card.handle(self, status) or Card.say(self, 405, "GET, PUT or DELETE", "text/plain", ())
    return card
