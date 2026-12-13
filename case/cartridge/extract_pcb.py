# Reads ~/Github/SAROO/HW/ssmaster.PcbDoc (Altium, OLE compound file; read only) -> pcb.json
#   uv run --with olefile python3 extract_pcb.py
# Board outline, components (designator, footprint, position, side, rotation), pads (with holes), component
# courtyard/silk tracks and 3D body heights. Lengths in mm, relative to the lower-left corner of the outline bbox.
import olefile, os, re, struct, json, sys
SRC = os.path.expanduser("~/Github/SAROO/HW/ssmaster.PcbDoc")
o = olefile.OleFileIO(SRC)
rd = lambda n: o.openstream(n).read()
MIL = 0.0254
def mil(s): return float(s.replace("mil", "")) * MIL
def text_records(buf):
    i = 0
    while i + 4 <= len(buf):
        n = struct.unpack_from("<I", buf, i)[0]; i += 4
        rec = buf[i:i + n]; i += n
        yield dict(kv.split("=", 1) for kv in rec.rstrip(b"\0").decode("latin1").split("|") if "=" in kv)

board = next(text_records(rd("Board6/Data")))
n = 0; outline = []
while f"VX{n}" in board:
    outline.append({"x": mil(board[f"VX{n}"]), "y": mil(board[f"VY{n}"]), "kind": int(board.get(f"KIND{n}", 0)),
                    "cx": mil(board.get(f"CX{n}", "0")), "cy": mil(board.get(f"CY{n}", "0")), "r": mil(board.get(f"R{n}", "0")),
                    "sa": float(board.get(f"SA{n}", 0)), "ea": float(board.get(f"EA{n}", 0))}); n += 1
X0 = min(v["x"] for v in outline); Y0 = min(v["y"] for v in outline)
for v in outline:
    v["x"] -= X0; v["y"] -= Y0; v["cx"] -= X0; v["cy"] -= Y0
layers = {}
for k, v in board.items():
    m = re.match(r"LAYER(\d+)NAME", k)
    if m: layers[int(m.group(1))] = v
V7 = {k: v for k, v in board.items() if k.startswith("LAYERSTACK") or "THICK" in k.upper() or "DIEL" in k.upper()}

comps = []
for r in text_records(rd("Components6/Data")):
    comps.append({"ref": r.get("SOURCEDESIGNATOR", "?"), "pattern": r.get("PATTERN"), "x": mil(r["X"]) - X0, "y": mil(r["Y"]) - Y0,
                  "layer": r.get("LAYER"), "rot": float(r.get("ROTATION", 0)), "height": mil(r.get("HEIGHT", "0mil")),
                  "comment": r.get("SOURCEDESCRIPTION", ""), "lib": r.get("SOURCELIBREFERENCE", "")})

def c32(buf, i): return struct.unpack_from("<i", buf, i)[0] / 10000 * MIL
pads = []; buf = rd("Pads6/Data"); i = 0
while i < len(buf):
    assert buf[i] == 2, (i, buf[i]); i += 1
    subs = []
    for _ in range(6):
        n = struct.unpack_from("<I", buf, i)[0]; i += 4; subs.append(buf[i:i + n]); i += n
    name = subs[0][1:1 + subs[0][0]].decode("latin1"); s = subs[4]
    layer, net, comp = s[0], struct.unpack_from("<H", s, 3)[0], struct.unpack_from("<H", s, 7)[0]
    pads.append({"name": name, "layer": layer, "comp": comp if comp != 0xFFFF else None,
                 "x": c32(s, 13) - X0, "y": c32(s, 17) - Y0, "sx": c32(s, 21), "sy": c32(s, 25),
                 "hole": c32(s, 45), "shape": s[49], "rot": struct.unpack_from("<d", s, 52)[0]})

tracks = []; buf = rd("Tracks6/Data"); i = 0
while i < len(buf):
    assert buf[i] == 4; i += 1
    n = struct.unpack_from("<I", buf, i)[0]; i += 4; s = buf[i:i + n]; i += n
    comp = struct.unpack_from("<H", s, 7)[0]
    tracks.append({"layer": s[0], "comp": comp if comp != 0xFFFF else None, "x1": c32(s, 13) - X0, "y1": c32(s, 17) - Y0,
                   "x2": c32(s, 21) - X0, "y2": c32(s, 25) - Y0, "w": c32(s, 29)})
arcs = []; buf = rd("Arcs6/Data"); i = 0
while i < len(buf):
    assert buf[i] == 1; i += 1
    n = struct.unpack_from("<I", buf, i)[0]; i += 4; s = buf[i:i + n]; i += n
    comp = struct.unpack_from("<H", s, 7)[0]
    arcs.append({"layer": s[0], "comp": comp if comp != 0xFFFF else None, "cx": c32(s, 13) - X0, "cy": c32(s, 17) - Y0, "r": c32(s, 21),
                 "sa": struct.unpack_from("<d", s, 25)[0], "ea": struct.unpack_from("<d", s, 33)[0], "w": c32(s, 41)})

# 3D bodies: binary header then a text record with heights
bodies = []
for stream in ("ComponentBodies6/Data", "ShapeBasedComponentBodies6/Data"):
    buf = rd(stream)
    for m in re.finditer(rb"V7_LAYER=[^\0]*", buf):
        d = dict(kv.split("=", 1) for kv in m.group(0).decode("latin1").split("|") if "=" in kv)
        comp = struct.unpack_from("<H", buf, m.start() - 4 - 18 + 7)[0] if m.start() > 22 else None
        bodies.append({"stream": stream.split("/")[0], "comp": comp, "layer": d.get("V7_LAYER"), "name": d.get("NAME"), "model": d.get("MODEL.NAME"),
                       "standoff": mil(d.get("STANDOFFHEIGHT", "0mil")), "overall": mil(d.get("OVERALLHEIGHT", "0mil")),
                       "mx": mil(d["MODEL.2D.X"]) - X0 if "MODEL.2D.X" in d else None, "my": mil(d["MODEL.2D.Y"]) - Y0 if "MODEL.2D.Y" in d else None,
                       "dz": mil(d.get("MODEL.3D.DZ", "0mil")), "bodyproj": d.get("BODYPROJECTION")})
json.dump({"origin_mil": [X0 / MIL, Y0 / MIL], "outline": outline, "layers": layers, "stack": V7, "components": comps, "pads": pads,
           "tracks": tracks, "arcs": arcs, "bodies": bodies}, open("pcb.json", "w"), indent=0)
W = max(v["x"] for v in outline); H = max(v["y"] for v in outline)
print(f"outline bbox {W:.3f} x {H:.3f} mm, {len(outline)} vertices; {len(comps)} components, {len(pads)} pads, {len(tracks)} tracks, {len(arcs)} arcs, {len(bodies)} bodies")
for v in outline: print("  v %8.3f %8.3f kind %d" % (v["x"], v["y"], v["kind"]) + (f" arc c=({v['cx']:.3f},{v['cy']:.3f}) r={v['r']:.3f} {v['sa']:.0f}..{v['ea']:.0f}" if v["kind"] else ""))
print("free pads (mounting holes?):", [(p["name"], round(p["x"], 2), round(p["y"], 2), round(p["hole"], 2), round(p["sx"], 2)) for p in pads if p["comp"] is None])
print({k: v for k, v in board.items() if "THICK" in k.upper() or "HEIGHT" in k.upper()} if "-v" in sys.argv else "")
