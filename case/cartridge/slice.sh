#!/bin/bash
# Slices both halves for the A1 (0.4 nozzle, 0.20 mm, Generic PLA). Filament 1 = shell #000000, 2 = Sega blue #0060A8, 3 = white #FFFFFF:
# change them to the colours of the spools in the AMS so that Bambu Studio maps each filament to its slot.
# front: face down, the marks in the first 5 layers, the whole 2 mm wall solid under them (bottom_shell_layers 10), skirt to prime the nozzle.
# back: face down; supports only under the recessed strips (bridge_no_support: the SEGA panel's floor is a bridge between the letters).
set -e; cd "$(dirname "$0")"
S="$HOME/Library/Application Support/orca/claude-profiles/cd04a8a0-8f89-438b-904f-0ae1d4e943da/home/skills/impressao-3d/scripts"
TMP=$(mktemp -d); BS=/Applications/BambuStudio.app/Contents/MacOS/BambuStudio
python3 "$S/flatten_preset.py" machine "Bambu Lab A1 0.4 nozzle" $TMP/machine.json
python3 "$S/flatten_preset.py" process "0.20mm Standard @BBL A1" $TMP/process.json
python3 "$S/flatten_preset.py" filament "Generic PLA @BBL A1" $TMP/f.json
python3 - "$TMP" <<'PY'
import json, sys; t = sys.argv[1]
p = json.load(open(f"{t}/process.json"))
json.dump({**p, "bottom_shell_layers": "10", "top_shell_layers": "5", "skirt_loops": "4", "skirt_distance": "3", "initial_layer_speed": "25", "enable_prime_tower": "0"}, open(f"{t}/front.json", "w"))
json.dump({**p, "enable_support": "1", "support_type": "normal(auto)", "bridge_no_support": "1", "support_on_build_plate_only": "1"}, open(f"{t}/back.json", "w"))
f = json.load(open(f"{t}/f.json"))
for n, c in enumerate(("#000000", "#0060A8", "#FFFFFF"), 1): f["filament_colour"] = [c]; json.dump(f, open(f"{t}/f{n}.json", "w"))
PY
slice() {  # out process filaments ids stl...
  local out=$1 proc=$2 fil=$3 ids=$4; shift 4
  "$BS" --debug 1 --load-settings "$TMP/machine.json;$TMP/$proc" --load-filaments "$fil" --load-filament-ids "$ids" \
    --assemble --arrange 1 --orient 0 --slice 0 --export-3mf "$out" --outputdir "$PWD" "$@" > $TMP/log 2>&1 || { tail -20 $TMP/log; exit 1; }
  python3 -c "
import json; p=json.load(open('result.json'))['sliced_plates'][0]; t=p['total_predication']; f=p['filaments']
print('$out: %dh%02dm,' % (t//3600, t%3600//60), ', '.join('filament %d %.1f g' % (x['id'], x['total_used_g']) for x in f), '| changes %d | warning: %s' % (p['filament_change_times'], p['warning_message'] or 'none'))"
}
slice front.gcode.3mf front.json "$TMP/f1.json;$TMP/f2.json;$TMP/f3.json" "1,2,3" front.stl front_blue.stl front_white.stl
slice back.gcode.3mf back.json "$TMP/f1.json" "1" back.stl
rm -rf $TMP
