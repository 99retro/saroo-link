# 2D outlines of the shell's marks -> marks.json (read by build_case.py). Run: uv run --with shapely --with matplotlib python marks.py
# Blender's text offset self-intersects in the letters' stripes and breaks the booleans: shapely's buffer does not.
import json, os
from functools import reduce
from matplotlib.textpath import TextPath
from matplotlib.font_manager import FontProperties
from shapely.geometry import Polygon, MultiPolygon
from shapely.geometry.polygon import orient
from shapely import affinity
from shapely.ops import unary_union
D = os.path.dirname(os.path.abspath(__file__))
FONT = FontProperties(fname=os.path.join(D, "font_dl", "SEGA.TTF"))
P = json.load(open(os.path.join(D, "marks_in.json")))          # sizes and places, written by build_case.py
def text(body, width, cx, cy):
    rings = [Polygon(r) for r in TextPath((0, 0), body, size=100, prop=FONT).to_polygons(closed_only=True) if len(r) > 2]
    g = reduce(lambda a, b: a.symmetric_difference(b), rings)                     # even-odd: the stripes are holes
    x0, y0, x1, y1 = g.bounds; k = width / (x1 - x0)
    return affinity.translate(affinity.scale(g, k, k, origin=(0, 0)), cx - k * (x0 + x1) / 2, cy - k * (y0 + y1) / 2).buffer(0)
logo = text("SAROO", P["LOGO_W"], 0, P["LOGO_Y"])
rim = logo.buffer(P["RIM"], quad_segs=6)
name = text("SAROO LINK", P["NAME_W"], 0, P["NAME_Y"])
sega = affinity.scale(text("SEGA", P["SEGA_W"], 0, P["SEGA_Y"]), -1, 1, origin=(0, 0))     # read from behind (-z): mirror x
x0, y0, x1, y1 = sega.bounds; m, r = P["PANEL_M"], 2.0
panel = Polygon([(x0 - m + r, y0 - m + r), (x1 + m - r, y0 - m + r), (x1 + m - r, y1 + m - r), (x0 - m + r, y1 + m - r)]).buffer(r, quad_segs=8)
def out(g):
    g = g.simplify(0.01)
    ps = [orient(p) for p in (g.geoms if isinstance(g, MultiPolygon) else [g])]
    return [[list(p.exterior.coords)[:-1], [list(h.coords)[:-1] for h in p.interiors]] for p in ps if p.area > 0.05]
def thin(g, w):  # parts narrower than w (they would not print): area lost to an opening of w/2
    return round(g.area - g.buffer(-w / 2).buffer(w / 2).area, 2)
res = {"blue": out(logo), "white": out(unary_union([rim.difference(logo), name])), "pocket": out(unary_union([rim, name])),
       "panel": out(panel.difference(sega)),
       "size": {k: [round(b[2] - b[0], 1), round(b[3] - b[1], 1)] for k, b in (("logo", logo.bounds), ("rim", rim.bounds), ("name", name.bounds), ("sega", sega.bounds), ("panel", panel.bounds))},
       "thin_0.5mm2": {"logo": thin(logo, 0.5), "logo_gaps": thin(rim.difference(logo), 0.5), "name": thin(name, 0.5), "name_gaps": thin(panel.difference(sega), 0.5)}}
json.dump(res, open(os.path.join(D, "marks.json"), "w")); print(res["size"], res["thin_0.5mm2"])
