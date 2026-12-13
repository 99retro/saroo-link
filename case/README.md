# Cases to print

Two prints for SAROO Link: a case for the ESP32-S3 board and a shell for the SAROO cartridge that
leaves the micro-USB open on the side, so the cable can stay plugged in with the cartridge in the
console. **Neither has been printed yet.** The ESP32 case reuses a design that was printed and
fitted; the cartridge shell is new and partly built on estimates. Read "Check before printing".

## 1. ESP32 case (`esp32/`)

![The ESP32 case, closed](esp32/preview.jpg)

The SC64 Link case with the SAROO Link mark on the lid: same board (YD-ESP32-S3 N16R8, no pin
headers), same rails, same snap latch, same clearances, 32.7 by 69.1 by 10.5 mm. The lid slides in
from the USB end and clicks shut; both USB-C ports (USB and COM) sit in one open bay, 24.9 mm
wide. The ringed planet stands 1 mm proud of a label recess, there is a 2.5 mm hole over the RGB
light and air vents over the antenna. No screws, no supports.

![The ESP32 case, open](esp32/preview_open.jpg)

| File | What it is |
|---|---|
| `saroo_link_case_black.3mf` | Bambu Studio project, four filaments: black case, blue planet and far ring, green ring, yellow band |
| `saroo_link_case_white.3mf` | the same with a white case |
| `saroo_link_case_black.gcode.3mf` | the black one sliced for the A1 (0.4 nozzle, 0.20 mm, Generic PLA) |
| `base.stl`, `lid.stl` | one colour: the lid with the mark in one piece |
| `multicolour/` | the five bodies of the multi-colour print, in one frame |

- **Four colours:** 1 h 19 min, 22 g (10.7 g of it purge and prime tower), 21 filament changes.
  Filament 1 is the case, 2 blue `#3558E0`, 3 green `#3ECF6E`, 4 yellow `#F4C430` (the colours of
  `brand/logo-mark.png`; change them in the project to the spools you load).
- **One colour:** 34 minutes, 12 g. For a two-colour mark without an AMS, print the lid alone and
  change filament at layer 9 (z 1.6 mm).
- The mark is the 32 by 32 pixel art at 1.25 mm per pixel (29.8 by 16.1 mm); each colour is shrunk
  0.1 mm, so colours sit 0.2 mm apart.

## 2. Cartridge shell (`cartridge/`)

![The shell with the cable plugged in](cartridge/preview_front.jpg)

Two halves, 113 by 80 by 17 mm (the Sega cartridge's own size), split at the back face of the board. The
board has no mounting holes: it lies on ledges of the back half, two lugs go through its side notches,
and ribs of the front half hold it down. As on a Sega cartridge, only two M3 x 10 pan-head screws go
in from the back, at the connector end, and cut their own thread in the front half; the top is held by
a lip on the front half with snap beads (0.35 mm) along the top edge and the upper sides.

- **Front:** SAROO in the Sega logotype, Sega blue with a white rim (92 by 24 mm), and SAROO LINK
  in white across the band above the reset and LED holes, the part that stays out of the console.
  Inlaid 1 mm, printed face down: three filaments, ten changes.
- **Back:** SEGA (56 by 18 mm) standing in a recessed panel 0.8 mm deep, its letters flush with the
  face, as embossed lettering prints face down without supports.
- The letters come from the free "SEGA" font on dafont.com (download it into `font_dl/SEGA.TTF`; it is
  not in this repo); `marks.py` turns them into outlines.
- **Micro-USB (J1):** opening in the right side (seen from the front, connector down), 12.5 mm
  along the cartridge by 8 mm through the thickness, centred on the receptacle. The receptacle's
  face is 4.3 mm inside the wall, so the plug's overmould enters the shell.
- **microSD:** slot in the top edge, 16 by 2.9 mm, with a finger scoop in the back half (the card
  ends 1.5 mm inside the edge).
- **Reset button S1:** 3.2 mm hole in the front face, press it with a toothpick.
  **LEDs:** a slot over D2 and D3 and a 2.2 mm hole over D1.
- **Console keying:** two recessed strips on the back face (11 wide, 3 deep, 54 long) and the
  mouth for the console's connector (87.6 by 12.8 mm, 11 deep), as on a Sega cartridge.

![Back face](cartridge/preview_back.jpg)
![Board in the back half](cartridge/preview_inside.jpg)

| File | What it is |
|---|---|
| `back.stl`, `front.stl`, `front_blue.stl`, `front_white.stl` | the two halves, each with its outer face on the bed, and the two colours of the front marks in the same frame |
| `back.gcode.3mf`, `front.gcode.3mf` | sliced for the A1 by `slice.sh`: back 58 min, 25 g, **with supports** under the two recessed strips only; front 1 h 23 min, 26 g black + 3.7 g blue + 3.3 g white, no supports |
| `build_case.py`, `make_all.py`, `marks.py`, `extract_pcb.py`, `pcb.json` | the model (Blender, every dimension a named parameter at the top) and the board data it reads |
| `fit_check.txt` | the numbers and the interference checks |

### Where the numbers come from

| Dimension | Value (mm) | Source |
|---|---|---|
| Board outline, tongue, shoulders | 103 x 75; tongue 75.4 wide, 12 long, 6 mm key slot | `HW/ssmaster.PcbDoc` of tpunix/SAROO (**V1.3**) |
| Side notches | 2.5 deep, 40.5 to 48.5 from the finger edge, both sides | PcbDoc |
| Micro-USB J1 | bottom side, right edge, centre 58.65 from the finger edge, shell 0.61 past the edge | PcbDoc |
| microSD J4 | bottom side, top edge, centre 66.6 from the left edge, card 2.85 past the edge | PcbDoc (silk outline) |
| Button S1, LEDs D1 to D3 | top side; (71.12, 66.04); (84.58, 57.84), (52.0, 66.0), (50.5, 66.0) | PcbDoc |
| Mounting holes | none | PcbDoc |
| Tallest parts | 3.0 both sides (inductors L2/L3 on top, micro-USB below) | PcbDoc footprints; heights of parts without a 3D body are typical values |
| Outer shell | 113.0 x 80.0 x 17.0, as is | measured on a published replica of the Sega cartridge (Printables 667358); an OpenSCAD case (hitomi2500/ss-cartridge-case) says 112 x 80 x 17.5 |
| Recessed strips | 10 to 11 wide, 2.8 to 3.0 deep, 53 to 55 long | same two models |
| Mouth | 87.4 wide, 13.0 thick, about 12 deep | replica |
| Finger edge inside the shell | 0.7 | OpenSCAD case |
| Screws at the connector-end corners | 6.5 from the side and from the end | both models |
| Board thickness | 1.6 | seller listing; **estimate** for this board |
| **Board position in the thickness** | centred: bottom face 7.6 from the back face | **estimate**: the replica puts a 1.2 mm board 7.3 from the back, the OpenSCAD case a 1.6 mm board 8.4 from the back |
| **How deep the shell sits in the console** | about 54 (the end of the strips) | **estimate**, no source states it |
| Plug overmould | 10.8 x 6.4 (Molex drawing); opening 12.5 x 8 | web / as asked |
| Headers J2, J3, J5 | not fitted | **assumption**: 5.6 mm of room over the board, pin headers need 8.6 |

Clearances used: 0.3 mm per side between lugs and notches, 2.9 mm between the board's long edges
and the walls, 2.3 mm above its top edge, 0.15 mm between the hold-down ribs and the board,
2.6 mm over the tallest part on each side, 0.15 mm at the lip.

### What was checked

- All four printable solids are closed (0 non-manifold edges).
- Assembled in the model with a mock-up of the board built from the PcbDoc (every component as a
  box), a microSD card and a 10.8 x 6.4 mm plug: 0 mm³ of interference between each half and the
  board, the card and the plug; the halves touch only on 0.01 mm contact skins (0.24 mm³).
- The ESP32 case reports the same fit numbers as the printed SC64 Link case (`fit_check.txt` there).
- Both cases slice for the A1 without warnings. Nothing was sent to a printer.

### Check before printing

The PcbDoc is the upstream **V1.3** layout; the board this was made for is a **V1.37B**, whose
layout may differ. With a calliper, on the real board:

1. Outline 103 x 75 mm; notches 2.5 deep, 40.5 to 48.5 mm from the finger edge.
2. Micro-USB: on the side opposite the chips, centre 58.65 mm from the finger edge, 16.35 from the top edge.
3. microSD socket centre 66.6 mm from the left edge (chips facing you, connector down).
4. Board thickness (1.6?) and the tallest part on each side (3.0 or less?); no pin headers soldered.
5. Button and LED positions, if the holes matter to you.

On the console or an original cartridge:

6. The cartridge's thickness and width (17.0 x 113.0) and the strips on its back.
7. Where the board sits in the thickness (`Z_PCB`): distance from the back face to the board, seen in the mouth.
8. How much of the bare SAROO stands above the console with the cable in: the opening's lower edge
   is 53.1 mm from the connector end, 0.9 mm below the estimated console surface. If the plug
   touches the console today, the shell will not change that.
9. Your cable's overmould: up to 12.5 x 8 mm fits (`USB_W`, `USB_T`).

Not done: a label or logo on the cartridge's front face (it prints flat on the bed), and a top-edge
screw (the board leaves no room; the lip and bead hold the top). M3 screws are a choice, not a
measurement: `SCREW_*` in `build_case.py`.

Rebuild: `uv run --with olefile python3 extract_pcb.py` then `Blender -b -P make_all.py` in the
working folder (`~/3D/saroo_cart_case`, `~/3D/saroo_link_case`).

The published models were used for measurements only; no geometry was copied from them.
