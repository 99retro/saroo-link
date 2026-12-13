# Builds, checks, exports and renders the SAROO cartridge shell. Run: Blender -b -P make_all.py
import bpy, os, math
from mathutils import Vector
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
DIR = os.path.dirname(os.path.abspath(__file__))
exec(compile(open(os.path.join(DIR, "build_case.py")).read(), "build_case.py", "exec"))
D = bpy.data; sc = bpy.context.scene
def mat(name, rgb, rough=0.5, metal=0.0):
    m = D.materials.new(name); m.use_nodes = True; b = next(n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    b.inputs["Base Color"].default_value = (*rgb, 1); b.inputs["Roughness"].default_value = rough; b.inputs["Metallic"].default_value = metal
    m.diffuse_color = (*rgb, 1); return m
grey = mat("pla", (0.12, 0.12, 0.14), 0.45)
for o in (back, front): o.data.materials.clear(); o.data.materials.append(grey)
blue.data.materials.append(mat("sega_blue", (0.0, 0.14, 0.62), 0.45)); white.data.materials.append(mat("white", (0.9, 0.9, 0.9), 0.45))
for o in (blue, white): o.parent = front           # follow the front half in every shot
board.data.materials.append(mat("pcb", (0.01, 0.12, 0.04), 0.4)); board.data.materials.append(mat("metal", (0.5, 0.5, 0.52), 0.4, 1.0))
for p in board.data.polygons: p.material_index = 0 if ZB - 0.02 < p.center.z < ZT + 0.02 else 1
card.data.materials.append(mat("card", (0.02, 0.02, 0.02))); plug.data.materials.append(mat("plug", (0.75, 0.75, 0.78), 0.5))
bpy.ops.mesh.primitive_plane_add(size=4000, location=(0, 0, -40)); fl = bpy.context.object; fl.data.materials.append(mat("floor", (0.55, 0.55, 0.57), 0.9))
cam = D.objects.new("cam", D.cameras.new("cam")); sc.collection.objects.link(cam); sc.camera = cam; cam.data.lens = 85; cam.data.clip_start = 1; cam.data.clip_end = 5000
def light(name, energy, direction, ang):
    l = D.objects.new(name, D.lights.new(name, "SUN")); l.data.energy = energy; l.data.angle = math.radians(ang)
    l.rotation_euler = Vector(direction).to_track_quat("Z", "Y").to_euler(); sc.collection.objects.link(l)
light("sun", 2.2, (-0.6, -0.5, 1.0), 8); light("fill", 0.8, (0.9, 0.3, 0.6), 30); light("rim", 1.2, (1.0, -0.7, 0.2), 40); light("under", 0.8, (0.3, -0.3, -1.0), 40)
w = sc.world or D.worlds.new("w"); sc.world = w; w.use_nodes = True
bg = next(n for n in w.node_tree.nodes if n.type == "BACKGROUND"); bg.inputs[0].default_value = (1, 1, 1, 1); bg.inputs[1].default_value = 0.5
try: sc.render.engine = "BLENDER_EEVEE"
except TypeError as e: print(e)
sc.render.resolution_x, sc.render.resolution_y, sc.render.resolution_percentage = 1600, 1200, 100; sc.view_settings.view_transform = "Standard"
def shot(name, eye, dist, target, dz_front=0.0, dz_board=0.0, show_plug=True, hide_front=False):
    front.location.z = dz_front; board.location.z = dz_board; card.location.z = dz_board; plug.location.z = dz_board
    plug.hide_render = not show_plug; front.hide_render = hide_front
    t = Vector(target); cam.location = t + Vector(eye).normalized() * dist
    cam.rotation_euler = (t - cam.location).to_track_quat("-Z", "Y").to_euler()
    sc.render.filepath = os.path.join(DIR, name); bpy.ops.render.render(write_still=True); print("render", name)
# the cartridge stands as in the console: rotate everything so that y is up
for o in (back, front, board, card, plug): o.rotation_euler = (math.radians(90), 0, 0)   # y -> z, z -> -y (front face towards -y, the viewer)
def shot_up(name, eye, dist, target, ex=0.0, **kw):
    front.location.y = -ex; board.location.y = -ex * 0.45; card.location.y = -ex * 0.45; plug.location.y = -ex * 0.45
    plug.hide_render = not kw.get("show_plug", True); front.hide_render = kw.get("hide_front", False)
    t = Vector(target); cam.location = t + Vector(eye).normalized() * dist
    cam.rotation_euler = (t - cam.location).to_track_quat("-Z", "Y").to_euler()
    sc.render.filepath = os.path.join(DIR, name); bpy.ops.render.render(write_still=True); print("render", name)
fl.location.z = -0.01
shot_up("preview_front.png", (0.75, -1.0, 0.45), 420, (5, 8, 40))                       # front face + the USB side, cable plugged
shot_up("preview_back.png", (-0.75, 1.0, 0.55), 420, (-5, 8, 40))                       # back face: keying strips, screws, microSD scoop
shot_up("preview_usb.png", (1.0, -0.25, 0.15), 300, (56, 8, 58), show_plug=False)       # the opening, straight on
shot_up("preview_open.png", (0.5, -1.0, 0.6), 470, (0, -5, 40), ex=45)                  # exploded
shot_up("preview_inside.png", (0.0, -1.0, 0.25), 420, (0, 8, 40), hide_front=True)      # board lying in the back half
bpy.ops.wm.save_as_mainfile(filepath=os.path.join(DIR, "saroo_cart_case.blend")); print("saved blend")
