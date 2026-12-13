# SAROO cartridge shell with the micro-USB (J1) open on the side - runs INSIDE Blender (1 unit = 1 mm): Blender -b -P make_all.py
# Two halves split at the PCB's bottom face: "back" (the side with the two recessed strips, towards the micro-USB / microSD
# side of the board) and "front" (flat face, over the FPGA/STM32 side). Four M3 screws from the back.
# Axes: x across (centred), y along the insertion (y = 0 at the connector end), z through the thickness (z = 0 back face).
# Seen from the front with the connector down, x and y are those of the PCB's top view.
# SOURCE of each number:  [PCB] = HW/ssmaster.PcbDoc (SAROO V1.3, extract_pcb.py -> pcb.json)
#                         [WEB] = measured on / read from published models of the Saturn cartridge (see README)   [EST] = estimate
import bpy, bmesh, json, math, os
OUT = os.path.expanduser("~/3D/saroo_cart_case")
PCB = json.load(open(os.path.join(OUT, "pcb.json")))

# ---- board ---------------------------------------------------------------------------------
PCB_W, PCB_H = 103.0, 75.0     # [PCB] outline bounding box
PCB_T = 1.6                    # [WEB] 1.6 mm (PCBWay listing of the board); official Sega boards are 1.2
NOTCH_Y, NOTCH_D = (40.5, 48.5), 2.5      # [PCB] side notches (both edges), from the finger edge / depth
J1_Y, J1_FACE, J1_H = 58.65, 0.61, 3.0    # [PCB] micro-USB centre from the finger edge, shell past the PCB edge, height (bottom side)
SD_X, SD_OUT = 66.6, 2.85      # [PCB] microSD socket centre from the left edge (top view), card past the top edge (bottom side)
S1 = (71.12, 66.04)            # [PCB] reset button (top side)
LEDS = [(52.0, 66.0), (50.5, 66.0), (84.58, 57.84)]   # [PCB] D2, D3, D1 (top side)
TOP_H, BOT_H = 3.0, 3.0        # [PCB]/[EST] tallest part: top = inductors L2/L3 (CDRH5D28, 3.0), bottom = micro-USB. Headers J2/J3/J5 NOT fitted
# ---- Saturn cartridge (outside) ---------------------------------------------------------------
W, H, T = 113.0, 80.0, 17.0    # [WEB] official shell 113.0 x 80.0 x 17.0, exactly
R_END, R_TOP = 1.0, 7.0        # [WEB] plan corner radii: connector end / top
KEY_W, KEY_D, KEY_L = 11.0, 3.0, 54.0     # [WEB] recessed strips on the back face, both sides: width, depth, length from the connector end
MOUTH_W, MOUTH_L = 87.6, 11.0  # [WEB] opening for the console's connector: inner width 87.4 (+0.1 per side), depth to the cross wall
FINGER_IN = 0.7                # [WEB] PCB finger edge this far inside the shell's connector end
Z_PCB = T / 2 - PCB_T / 2      # [EST] back face to the PCB's bottom face: PCB centred in the thickness (models disagree by +-0.7)
INSERT = 54.0                  # [EST] how deep the shell goes into the console (= end of the recessed strips); report only
# ---- shell ---------------------------------------------------------------------------------
WALL = 2.0
C_PCB = 0.3                    # lugs to PCB notches, per side
C_Z = 0.15                     # hold-down ribs of the front half to the PCB's top face
USB_W, USB_T = 12.5, 8.0       # opening for the micro-USB plug overmould: along the cartridge (y) x through the thickness (z)
USB_DZ = 1.3                   # [EST] plug centre below the PCB's bottom face (receptacle 2.7 high)
SD_W, SD_Z = 16.0, 2.9         # microSD slot in the top edge: width, height below the PCB's bottom face
SD_SCOOP = 9.0                 # radius of the finger scoop around the card (back half)
HOLE_BTN, HOLE_LED = 3.2, 2.2  # hole over the reset button (press it with a toothpick), light holes over the LEDs
SCREW_CLR, SCREW_PILOT, SCREW_HEAD, HEAD_DEPTH = 3.4, 2.7, 6.4, 2.4   # M3 x 10 pan head, self-tapping into the front half
SCREWS = [(50.0, 6.5), (PCB_W / 2 - NOTCH_D + 2.9, FINGER_IN + sum(NOTCH_Y) / 2)]   # x (mirrored), y: connector-end corners [WEB] (the only screws, as on a Sega cartridge), PCB notches (lugs and bosses, no screw)
FONT = os.path.join(OUT, "font_dl", "SEGA.TTF")   # [WEB] dafont "SEGA" (2008): the Sega logotype as a font
INLAY = 1.0                    # depth of the coloured mark in the front face (5 layers: white over black needs 1 mm)
RIM = 0.8                      # white rim around the blue SAROO letters, as on the Sega logo
LOGO_W, LOGO_Y = 92.0, 36.0    # SAROO: width, centre (y from the connector end)
NAME_W, NAME_Y = 66.0, 73.5    # "SAROO LINK": width, centre: the band above the reset/LED holes, outside the console
SEGA_W, SEGA_Y, PANEL_D, PANEL_M = 56.0, 40.0, 0.8, 3.0   # back: SEGA letters standing in a recessed panel (depth, margin)
LIP_T, LIP_H, C_LIP = 0.8, 1.2, 0.15   # alignment lip of the front half inside the back half's wall (top edge and upper sides)
BEAD = 0.35                    # snap beads on the lip (top edge and upper sides): with screws only at the connector end, they hold the top shut
NSEG = 16

HW = W / 2; PX0 = -PCB_W / 2; PY0 = FINGER_IN            # PCB (x, y) -> shell: (x + PX0, y + PY0)
ZB = Z_PCB; ZT = Z_PCB + PCB_T                           # PCB bottom / top face; the halves split at ZB
Z_USB = ZB - USB_DZ; Y_USB = PY0 + J1_Y
X_SD = PX0 + SD_X
Y_MAIN = MOUTH_L + 1.2                                   # cross wall y MOUTH_L..Y_MAIN
FLOOR_K = KEY_D + WALL                                   # cavity floor over the recessed strips
X_K = HW - KEY_W - 1.2                                   # inner edge of the raised floor

# ---- helpers (as in the SC64 Link case) -------------------------------------------------------
col = bpy.data.collections.get("saroo_cart_case")
if col:
    for o in list(col.objects): bpy.data.objects.remove(o, do_unlink=True)
else:
    col = bpy.data.collections.new("saroo_cart_case"); bpy.context.scene.collection.children.link(col)
bpy.context.scene.unit_settings.system = "METRIC"; bpy.context.scene.unit_settings.scale_length = 0.001
bpy.context.scene.unit_settings.length_unit = "MILLIMETERS"
def outline(off):
    pts = []; hw = HW - off; y0 = off; y1 = H - off; r0 = max(R_END - off, 0.02); r1 = max(R_TOP - off, 0.02)
    for cx, cy, r, a0 in ((hw - r0, y0 + r0, r0, -90), (hw - r1, y1 - r1, r1, 0), (-(hw - r1), y1 - r1, r1, 90), (-(hw - r0), y0 + r0, r0, 180)):
        for i in range(NSEG + 1):
            a = math.radians(a0 + 90 * i / NSEG); pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts
def obj_from_bm(name, bm):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = bpy.data.objects.new(name, me); col.objects.link(o); return o
def loft(name, rings):
    bm = bmesh.new(); vs = [[bm.verts.new((x, y, z)) for x, y in pts] for z, pts in rings]
    n = len(vs[0]); bm.faces.new(reversed(vs[0])); bm.faces.new(vs[-1])
    for a, b in zip(vs, vs[1:]):
        for i in range(n): bm.faces.new((a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]))
    return obj_from_bm(name, bm)
def prism(name, pts, z0, z1): return loft(name, [(z0, pts), (z1, pts)])
def box(name, x0, x1, y0, y1, z0, z1):
    x0, x1 = sorted((x0, x1)); y0, y1 = sorted((y0, y1)); z0, z1 = sorted((z0, z1))
    return prism(name, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)], z0, z1)
def cyl(name, x, y, d, z0, z1, n=32): return prism(name, [(x + d / 2 * math.cos(2 * math.pi * i / n), y + d / 2 * math.sin(2 * math.pi * i / n)) for i in range(n)], z0, z1)
def boolean(a, b, op):
    m = a.modifiers.new("b", "BOOLEAN"); m.operation = op; m.object = b; m.solver = "EXACT"
    bpy.context.view_layer.update()
    me = bpy.data.meshes.new_from_object(a.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    a.modifiers.remove(m); old = a.data; a.data = me; me.name = a.name
    bpy.data.meshes.remove(old); bpy.data.objects.remove(b, do_unlink=True); return a
cut = lambda a, b: boolean(a, b, "DIFFERENCE")
add = lambda a, b: boolean(a, b, "UNION")
E = 0.01

# ---- back half (z 0..ZB): the PCB lies on it ---------------------------------------------------
back = loft("back", [(0, outline(0.6)), (0.6, outline(0)), (ZB, outline(0))])
cut(back, box("mouth", -MOUTH_W / 2, MOUTH_W / 2, -1, MOUTH_L, WALL, ZB + 1))
cut(back, prism("cav", [(x, max(y, Y_MAIN)) for x, y in outline(WALL)], WALL, ZB + 1))
for s in (-1, 1):
    cut(back, box("key", s * (HW - KEY_W), s * (HW + 1), -1, KEY_L, -1, KEY_D))                       # recessed strip (console keying)
    add(back, box("kfloor", s * X_K, s * (HW - WALL + E), Y_MAIN - E, KEY_L + 1.2, WALL - E, FLOOR_K))  # its floor inside
    for y0, y1 in ((24.0, 38.0),) + (((60.0, 73.0),) if s < 0 else ((67.0, 73.0),)):                 # ledges under the PCB's long edges
        add(back, box("ledge", s * (PCB_W / 2 - 1.2), s * (HW - WALL + E), y0, y1, WALL - E, ZB))
    for sx, sy in SCREWS[1:]:                                                                        # lug through the PCB notch + its base
        add(back, box("lugbase", s * (sx - 4.4), s * (HW - WALL + E), sy - 5.2, sy + 5.2, WALL - E, ZB))
        add(back, box("lug", s * (PCB_W / 2 - NOTCH_D + C_PCB), s * (HW - WALL + E), PY0 + NOTCH_Y[0] + C_PCB, PY0 + NOTCH_Y[1] - C_PCB, ZB - E, ZT))
    for sx, sy in SCREWS[:1]:
        cut(back, cyl("clr", s * sx, sy, SCREW_CLR, -1, T))
        cut(back, cyl("head", s * sx, sy, SCREW_HEAD, -1, KEY_D + HEAD_DEPTH))
add(back, box("cross", -MOUTH_W / 2 - E, MOUTH_W / 2 + E, MOUTH_L, Y_MAIN, WALL - E, ZB))                  # closes the mouth, carries the tongue
for x0, x1 in ((-43.0, -20.0), (42.5, 50.0)):                                                          # ledges under the PCB's top edge
    add(back, box("ledge", x0, x1, PY0 + PCB_H - 1.3, H - WALL + E, WALL - E, ZB))
# seat for the front half's lip: the wall is thinner over its last LIP_H, along the top edge and the upper sides
Y_LIP = KEY_L + 6.0
seat = prism("seat", [(x, max(y, Y_LIP)) for x, y in outline(WALL - LIP_T - C_LIP)], ZB - LIP_H - 0.1, ZB + 1)
cut(back, seat)
ZC = ZB - LIP_H / 2; YS = H - WALL + LIP_T; XS = HW - WALL + LIP_T                     # lip's outer faces
BEAD_X = ((-HW + R_TOP + 1, X_SD - SD_W / 2 - 3.0), (X_SD + SD_W / 2 + 3.0, HW - R_TOP - 1))   # along the top edge, clear of the microSD slot
BEAD_Y = (Y_LIP + 2.0, H - R_TOP - 1)                                                          # along the upper sides
for x0, x1 in BEAD_X: cut(back, box("bead", x0, x1, YS + C_LIP - E, YS + C_LIP + BEAD + 0.05, ZC - 0.3, ZC + 0.3))
for s in (-1, 1): cut(back, box("bead", s * (XS + C_LIP - E), s * (XS + C_LIP + BEAD + 0.05), *BEAD_Y, ZC - 0.3, ZC + 0.3))
# openings
usb = lambda n: box(n, PCB_W / 2 - 2.0 + PX0 + PCB_W / 2, HW + 1, Y_USB - USB_W / 2, Y_USB + USB_W / 2, Z_USB - USB_T / 2, Z_USB + USB_T / 2)
cut(back, usb("usb"))
cut(back, box("sd", X_SD - SD_W / 2, X_SD + SD_W / 2, PY0 + PCB_H - 1.0, H + 1, ZB - SD_Z, ZB + 1))
cut(back, cyl("scoop", X_SD, H + SD_SCOOP - 5.0, 2 * SD_SCOOP, -1, ZB + 1, 48))

# ---- front half (z ZB..T): flat face, holds the PCB down ---------------------------------------
front = loft("front", [(ZB, outline(0)), (T - 0.6, outline(0)), (T, outline(0.6))])
cut(front, box("mouth", -MOUTH_W / 2, MOUTH_W / 2, -1, MOUTH_L, ZB - 1, T - WALL))
cut(front, prism("cav", [(x, max(y, Y_MAIN)) for x, y in outline(WALL)], ZB - 1, T - WALL))
cut(front, box("tongue", -MOUTH_W / 2, MOUTH_W / 2, MOUTH_L - 1, Y_MAIN + 1, ZB - 1, ZT + C_Z))      # the cross wall stops above the PCB tongue
for s in (-1, 1):
    for sx, sy in SCREWS[1:]:                                                                        # boss over the notch: holds the PCB, takes the screw
        add(front, box("boss", s * (sx - 4.4), s * (HW - WALL + E), sy - 5.2, sy + 5.2, ZT + C_Z, T - WALL + E))
    for sx, sy in SCREWS[:1]: cut(front, cyl("pilot", s * sx, sy, SCREW_PILOT, ZB - 1, T - 1.2))
for x0, x1 in ((-43.0, -20.0), (42.5, 50.0)):                                                          # hold-down ribs at the PCB's top edge
    add(front, box("rib", x0, x1, PY0 + PCB_H - 1.3, H - WALL + E, ZT + C_Z, T - WALL + E))
lip = prism("lip", [(x, max(y, Y_LIP + 0.3)) for x, y in outline(WALL - LIP_T)], ZB - LIP_H, ZB + E)
cut(lip, prism("lipin", [(x, max(y, Y_LIP - 1)) for x, y in outline(WALL)], ZB - LIP_H - 1, ZB + 1))
for x0, x1 in BEAD_X: add(lip, box("bead", x0 + 0.3, x1 - 0.3, YS - E, YS + C_LIP + BEAD, ZC - 0.25, ZC + 0.25))
for s in (-1, 1): add(lip, box("bead", s * (XS - E), s * (XS + C_LIP + BEAD), BEAD_Y[0] + 0.3, BEAD_Y[1] - 0.3, ZC - 0.25, ZC + 0.25))
cut(lip, box("sdgap", X_SD - SD_W / 2 - 1.5, X_SD + SD_W / 2 + 1.5, H - 10, H + 1, 0, T))                   # no lip across the microSD slot
add(front, lip)
cut(front, usb("usb"))
bx, by = S1; cut(front, cyl("btn", bx + PX0, by + PY0, HOLE_BTN, ZT, T + 1))
(l2, l3, l1) = LEDS
cut(front, box("led23", l3[0] + PX0 - HOLE_LED / 2, l2[0] + PX0 + HOLE_LED / 2, l2[1] + PY0 - HOLE_LED / 2, l2[1] + PY0 + HOLE_LED / 2, ZT, T + 1))
cut(front, cyl("led1", l1[0] + PX0, l1[1] + PY0, HOLE_LED, ZT, T + 1))

# ---- marks: SAROO in Sega blue with a white rim and "SAROO LINK" in white, inlaid in the front face; SEGA standing in a panel on the back
import subprocess
json.dump(dict(LOGO_W=LOGO_W, LOGO_Y=LOGO_Y, RIM=RIM, NAME_W=NAME_W, NAME_Y=NAME_Y, SEGA_W=SEGA_W, SEGA_Y=SEGA_Y, PANEL_M=PANEL_M), open(os.path.join(OUT, "marks_in.json"), "w"))
subprocess.run(["uv", "run", "-q", "--with", "shapely", "--with", "matplotlib", "python", os.path.join(OUT, "marks.py")], check=True)
MK = json.load(open(os.path.join(OUT, "marks.json")))
from mathutils import Vector, geometry
def extrude(name, polys, z0, z1):     # polygons with holes -> one prism each
    bm = bmesh.new()
    for ext, holes in polys:
        rings = [ext] + holes; flat = [p for r in rings for p in r]
        vb = [bm.verts.new((x, y, z0)) for x, y in flat]; vt = [bm.verts.new((x, y, z1)) for x, y in flat]
        for a, b, c in geometry.tessellate_polygon([[Vector((x, y, 0)) for x, y in r] for r in rings]):
            bm.faces.new((vb[c], vb[b], vb[a])); bm.faces.new((vt[a], vt[b], vt[c]))
        o = 0
        for r in rings:
            n = len(r)
            for i in range(n): bm.faces.new((vb[o + i], vb[o + (i + 1) % n], vt[o + (i + 1) % n], vt[o + i]))
            o += n
    return obj_from_bm(name, bm)
blue = extrude("blue", MK["blue"], T - INLAY, T)
white = extrude("white", MK["white"], T - INLAY, T)
cut(front, extrude("pocket", MK["pocket"], T - INLAY, T + 1))
plain = back.copy(); plain.data = back.data.copy(); col.objects.link(plain); plain.name = "back_plain"   # for the site: no third-party mark
cut(back, extrude("panel", MK["panel"], -1, PANEL_D))
rim_sz, name_sz, (sw, sh) = MK["size"]["rim"], MK["size"]["name"], MK["size"]["sega"]
def size(o): return [max(v.co[i] for v in o.data.vertices) - min(v.co[i] for v in o.data.vertices) for i in range(2)]

# ---- board mock-up from the PCB file (fit check + renders): every component as a box -----------
HGT = {"C0603": 0.9, "R0603": 0.6, "C1206": 1.8, "SMA": 2.4, "CDRH5D28": 3.0, "OSC_5032": 1.3, "SMD3225": 0.8, "R0805": 1.0, "D0603": 0.9, "DGG048": 1.2,
       "TQFP-100": 1.6, "FBGA256": 2.2, "SOIC-8": 1.75, "sop-8_n": 1.75, "54_TSOP2_400AF_N": 1.2, "SW4_5X5": 2.0, "sot-23-xc6206": 1.1,
       "MICROSD-1": 1.85, "USB_MICRO_5S_B": J1_H, "HDR1X2": 0, "SIP5": 0, "HDR2X5": 0, "SATURN_CART": 0}
ov = PCB["outline"]; board = prism("board", [(v["x"] + PX0, v["y"] + PY0) for v in ov[:-1]][::-1], ZB, ZT)
parts = []
for i, c in enumerate(PCB["components"]):
    h = HGT[c["pattern"]]; ps = [p for p in PCB["pads"] if p["comp"] == i]
    if not h or not ps: continue
    x0 = min(p["x"] - max(p["sx"], p["sy"]) / 2 for p in ps); x1 = max(p["x"] + max(p["sx"], p["sy"]) / 2 for p in ps)
    y0 = min(p["y"] - max(p["sx"], p["sy"]) / 2 for p in ps); y1 = max(p["y"] + max(p["sx"], p["sy"]) / 2 for p in ps)
    if c["ref"] == "J1": x0, x1, y0, y1 = 98.81, PCB_W + J1_FACE, 55.02, 62.27                      # silk outline of the receptacle
    if c["ref"] == "J4": y1 = PCB_H
    z0, z1 = (ZT - E, ZT + h) if c["layer"] == "TOP" else (ZB - h, ZB + E)
    parts.append(box("c_" + c["ref"], x0 + PX0, x1 + PX0, y0 + PY0, y1 + PY0, z0, z1))
for p in parts: add(board, p)                       # one clean solid
card = box("card", X_SD - 5.5, X_SD + 5.5, PY0 + 63.2, PY0 + PCB_H + SD_OUT, ZB - 1.5, ZB - 0.5)       # microSD card in its socket
plug = box("plug", PCB_W / 2 + J1_FACE + 1.0, HW + 14, Y_USB - 5.4, Y_USB + 5.4, Z_USB - 3.2, Z_USB + 3.2)   # overmould 10.8 x 6.4 (Molex drawing)
add(plug, box("tip", PCB_W / 2 - 4.5, PCB_W / 2 + J1_FACE + 1.1, Y_USB - 3.45, Y_USB + 3.45, Z_USB - 0.9, Z_USB + 0.9))

# ---- checks --------------------------------------------------------------------------------
def stats(o):
    bm = bmesh.new(); bm.from_mesh(o.data); r = (bm.calc_volume(), sum(1 for e in bm.edges if not e.is_manifold)); bm.free(); return r
def overlap(a, b):
    t = a.copy(); t.data = a.data.copy(); col.objects.link(t); u = b.copy(); u.data = b.data.copy(); col.objects.link(u)
    boolean(t, u, "INTERSECT"); v = abs(stats(t)[0]) if len(t.data.polygons) else 0.0
    bpy.data.objects.remove(t, do_unlink=True); return v
def bb(o): return [(round(min(v.co[i] for v in o.data.vertices), 2), round(max(v.co[i] for v in o.data.vertices), 2)) for i in range(3)]
rep = []; P = lambda *a: rep.append(" ".join(str(x) for x in a))
P(f"outer size        {W} x {H} x {T} mm (official shell 113.0 x 80.0 x 17.0)")
P(f"board             {PCB_W} x {PCB_H} x {PCB_T}; finger edge at y={PY0}, top edge at y={PY0+PCB_H:.2f} ({H-WALL-PY0-PCB_H:.2f} to the top wall); side gap {HW-WALL-PCB_W/2:.2f}")
P(f"PCB in thickness  bottom face z={ZB:.2f}, top face z={ZT:.2f}; room behind {ZB-WALL:.2f} (tallest {BOT_H}), over the strips {ZB-FLOOR_K:.2f}; room in front {T-WALL-ZT:.2f} (tallest {TOP_H})")
P(f"console keying    strips {KEY_W} wide, {KEY_D} deep, {KEY_L} long on the back face; mouth {MOUTH_W} x {T-2*WALL:.2f} x {MOUTH_L} deep; PCB tongue 75.4 wide, fingers {MOUTH_L-PY0:.1f} mm exposed")
P(f"micro-USB opening y {Y_USB-USB_W/2:.2f}..{Y_USB+USB_W/2:.2f} ({USB_W}), z {Z_USB-USB_T/2:.2f}..{Z_USB+USB_T/2:.2f} ({USB_T}), on the +x side (right, seen from the front); "
  f"receptacle centre y={Y_USB:.2f} z={Z_USB:.2f}; its face {HW-PCB_W/2-J1_FACE:.2f} mm inside the outer wall")
P(f"  vs the console  lower edge of the opening is {Y_USB-USB_W/2-INSERT:+.2f} mm from the estimated console surface (y={INSERT}); a 10.8 mm plug: {Y_USB-5.4-INSERT:+.2f} mm")
P(f"microSD slot      x {X_SD-SD_W/2:.2f}..{X_SD+SD_W/2:.2f} ({SD_W}), z {ZB-SD_Z:.2f}..{ZB:.2f}, top edge; card end {H-PY0-PCB_H-SD_OUT:.2f} mm inside the edge, scoop {SD_SCOOP} radius, 5 deep")
P(f"front face holes  reset S1 dia {HOLE_BTN} at ({S1[0]+PX0:.2f}, {S1[1]+PY0:.2f}); LEDs D2+D3 slot at ({(l2[0]+l3[0])/2+PX0:.2f}, {l2[1]+PY0:.2f}), D1 dia {HOLE_LED} at ({l1[0]+PX0:.2f}, {l1[1]+PY0:.2f})")
P(f"screws            2 x M3 x 10 from the back at x=+-{SCREWS[0][0]} y={SCREWS[0][1]} (connector end); head seat z={KEY_D+HEAD_DEPTH}, pilot dia {SCREW_PILOT} to z={T-1.2:.1f}; top held by snap beads {BEAD} on the lip, top edge x {BEAD_X} and sides y {BEAD_Y[0]:.1f}..{BEAD_Y[1]:.1f}")
P(f"front marks       SAROO {size(blue)[0]:.1f} x {size(blue)[1]:.1f} at y={LOGO_Y} (blue; with the white rim {rim_sz[0]:.1f} x {rim_sz[1]:.1f}); SAROO LINK {name_sz[0]:.1f} x {name_sz[1]:.1f} at y={NAME_Y} (white); inlaid {INLAY}")
P(f"back mark         SEGA {sw:.1f} x {sh:.1f} at y={SEGA_Y}, letters flush with the face in a panel {sw+2*PANEL_M:.1f} x {sh+2*PANEL_M:.1f} x {PANEL_D} deep")
P(f"PCB located by    2 lugs in the side notches, {C_PCB} clearance per side; held between back ledges (z={ZB:.2f}) and front ribs ({C_Z} above the top face)")
for o in (back, front, blue, white, board, card, plug):
    v, nm = stats(o); P(f"mesh {o.name:6s} volume {v/1000:7.3f} cm3  non-manifold edges {nm}  bbox {bb(o)}")
for a, b in ((front, blue), (front, white), (blue, white), (back, front), (back, board), (front, board), (back, card), (front, card), (back, plug), (front, plug)):
    P(f"overlap {a.name}/{b.name:6s} {overlap(a, b):.4f} mm3")
open(os.path.join(OUT, "fit_check.txt"), "w").write("\n".join(rep) + "\n"); print("\n".join(rep))

# ---- export (print orientation: each half with its outer face on the bed) -----------------------
def export(name, objs):
    bm = bmesh.new()
    for o, flip, ox in objs:
        t = bmesh.new(); t.from_mesh(o.data)
        for v in t.verts: v.co = ((-v.co.x if flip else v.co.x) + ox, v.co.y, (T - v.co.z) if flip else v.co.z)
        if flip: bmesh.ops.reverse_faces(t, faces=t.faces)
        me = bpy.data.meshes.new("t"); t.to_mesh(me); t.free(); bm.from_mesh(me); bpy.data.meshes.remove(me)
    tmp = obj_from_bm("tmp_export", bm)
    for o in bpy.context.view_layer.objects: o.select_set(False)
    tmp.select_set(True); bpy.context.view_layer.objects.active = tmp
    bpy.ops.wm.stl_export(filepath=os.path.join(OUT, name), export_selected_objects=True, global_scale=1.0, forward_axis="Y", up_axis="Z")
    print("export", name, bb(tmp)); bpy.data.objects.remove(tmp, do_unlink=True)
export("back.stl", [(back, False, 0)])
export("front.stl", [(front, True, 0)])
export("back_plain.stl", [(plain, False, 0)])
export("front_blue.stl", [(blue, True, 0)])
export("front_white.stl", [(white, True, 0)])
