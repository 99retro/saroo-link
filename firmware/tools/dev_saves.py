"""Made-up answers for the saves and Google Drive sections (src/saves.cpp, src/drive.cpp), for dev_server.py.

DRIVE=off|code|on python3 tools/dev_server.py   picks how the Drive starts (default on); the buttons move it on.
"""
import json
import os
from urllib.parse import parse_qs

SAVES = {"files": True, "previous": True, "games": [
    {"slot": 1, "id": "MK-81020  V1.000", "state": "ok", "free": 483, "saves": [
        {"block": 2, "name": "NIGHTS___01", "comment": "NiGHTS", "language": 1, "date": 24641280, "size": 3456, "blocks": 28}]},
    {"slot": 2, "id": "T-9527G   V1.400", "state": "ok", "free": 475, "saves": [
        {"block": 2, "name": "DRACULAX_01", "comment": "ﾄﾞﾗｷｭﾗX", "language": 0, "date": 24630000, "size": 4388, "blocks": 36}]},
    {"slot": 3, "id": "MK-81035  V1.000", "state": "empty", "free": 511, "saves": []},
    {"slot": 4, "id": "MK-81800  V1.001", "state": "ok", "free": 488, "saves": [
        {"block": 2, "name": "SONICR___00", "comment": "SONIC R", "language": 1, "date": 24600000, "size": 800, "blocks": 7},
        {"block": 9, "name": "SONICR___01", "comment": "GHOST", "language": 1, "date": 24600100, "size": 1900, "blocks": 16}]}]}
CODE = {"state": "code", "code": "ABC-DEF-GHJ", "url": "https://www.google.com/device", "expires": 1740}
ON = {"state": "on", "account": "someone@example.com", "last": "2026-12-13T06:41:02.123Z", "versions": [
    {"id": "1AbC", "time": "2026-12-13T06:41:02.123Z", "size": 393216}, {"id": "1dEf", "time": "2026-12-12T21:03:00.000Z", "size": 327680},
    {"id": "1gHi", "time": "2026-12-10T19:20:00.000Z", "size": 327680}]}
drive = {"state": os.environ.get("DRIVE", "on"), "result": None}


def drive_json():
    blank = {"code": "", "url": "", "expires": 0, "account": "", "folder": "SAROO Link", "busy": "", "last": "", "error": "", "versions": []}
    return json.dumps({**blank, **{"code": CODE, "on": ON}.get(drive["state"], {}), **drive})


def get(path):
    """The body of a GET this file answers, or None."""
    return json.dumps(SAVES) if path == "/api/saves" else drive_json() if path == "/api/drive" else None


def post(path, body):
    if path == "/api/drive":
        what = parse_qs(body.decode(errors="replace")).get("do", [""])[0]
        drive["state"] = {"connect": "on" if drive["state"] == "code" else "code", "disconnect": "off"}.get(what, drive["state"])
        if what == "restore":
            drive["result"] = {"ok": True, "why": "restored", "n": 2, "left": 1}
        return drive_json()
    if path.startswith("/api/saves/"):
        why = {"upload": "imported", "delete": "deleted", "restore": "restored"}.get(path.split("/")[-1].split("?")[0], "busy")
        return json.dumps({"ok": True, "why": why, "n": 3, "left": 1})
    return None
