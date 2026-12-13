#!/usr/bin/env python3
"""The firmware's MQTT payloads (firmware/src/mqtt_payload.h), built on this computer and checked:
valid JSON, and every entity announced to Home Assistant reads a key the state really has."""
import json, pathlib, re, subprocess, sys

here = pathlib.Path(__file__).resolve().parent
exe = here / "ra/build/mqtt_test"
exe.parent.mkdir(parents=True, exist_ok=True)
src = r'''
#include <cstdio>
#include "mqtt_payload.h"
int main() {
    RaState ra;
    ra.status = "Game \"X\": 1/2"; ra.user = "someone"; ra.game = "Game \"X\"\\"; ra.tracking = true;
    ra.unlocked = 1; ra.total = 2; ra.points = 5; ra.unlocks = 1;
    ra.unlock_title = "First\nsteps"; ra.unlock_description = "Do \"it\""; ra.unlock_points = 5;
    puts(discovery_json("abc123", "saroolink", "0.1.0", "192.168.1.2").c_str());
    puts(link_state_json("0.1.0", true, "192.168.1.2", "-60", 123, "SAROO Link  http://192.168.1.2", ra_state_json(ra)).c_str());
    puts(link_state_json("0.1.0", false, "0.0.0.0", "null", 123, "", ra_state_json(RaState())).c_str());
    puts(unlock_json(ra).c_str());
}
'''
subprocess.run(["c++", "-std=c++17", "-Wall", "-Werror", "-I", here / "shim", "-I", here / "../firmware/src", "-x", "c++", "-", "-o", exe],
               input=src.encode(), check=True)
discovery, state, idle, unlock = (json.loads(line) for line in subprocess.run([exe], capture_output=True, check=True).stdout.decode().splitlines())

assert state["ra"]["game"] == 'Game "X"\\' and state["ra"]["unlock"]["title"] == "First\nsteps"   # quotes, backslash and newline survive
assert unlock["event_type"] in discovery["cmps"]["unlock"]["evt_typ"]
parts = discovery["cmps"]
ids = [part["uniq_id"] for part in parts.values()]
assert len(set(ids)) == len(ids) and all(part["p"] and part["name"] for part in parts.values())
for key, part in parts.items():
    for path in re.findall(r"value_json((?:\.\w+)+)", part.get("val_tpl", "")):
        for sample in (state, idle):
            node = sample
            for name in path[1:].split("."):
                assert name in node, f"{key}: the state has no {path[1:]}"
                node = node[name]
    if "cmd_t" in part:
        assert part["cmd_t"].rsplit("/", 1)[1] in ("tv", "restart"), key  # the two the firmware handles (mqtt.cpp)
# The page's stand-in (firmware/tools/dev_server.py) must have the shape the firmware really sends.
sys.path.insert(0, str(here / "../firmware/tools"))
import dev_server
def shape(node):
    return {key: shape(value) for key, value in node.items()} if isinstance(node, dict) else None
assert shape(dev_server.STATUS["link"]) == shape(state), "dev_server.py's fake state differs from link_state_json"
size = len(json.dumps(discovery, separators=(",", ":")))
assert size < 4096, f"discovery is {size} bytes, mqtt.cpp's out buffer is 4096"
print(f"mqtt payload test: pass ({len(parts)} entities, discovery {size} bytes)")
