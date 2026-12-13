#!/bin/sh
# The Link's save formats (tools/saves_test.cpp) and its reading of Google Drive's answers (tools/drive_test.cpp),
# checked on this computer.
#
#   tools/saves_test.sh                  an image made by the test itself
#   tools/saves_test.sh SS_SAVE.BIN      and a real file: the round trip on it, then against the SAROO's own
#                                        savetool (sources in $SAROO, default ~/Github/SAROO, built in a temporary
#                                        folder): the same .BUP out of every save, the same file after an import
set -e
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$here/ra/build"
test=$here/ra/build/saves_test
c++ -std=c++17 -Wall -Wextra -Werror -o "$test" "$here/saves_test.cpp"
"$test" ${1:+"$1"}
c++ -std=c++17 -Wall -Wextra -Werror -o "$here/ra/build/drive_test" "$here/drive_test.cpp"  # the Drive's answers, read
"$here/ra/build/drive_test"
[ -n "$1" ] || exit 0

tool=${SAROO:-$HOME/Github/SAROO}/tools/savetool
[ -f "$tool/main.c" ] || { echo "savetool: no sources at $tool, comparison skipped"; exit 0; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cc -w -o "$work/sst" "$tool/main.c" "$tool/sr_bup.c" "$tool/ss_bup.c" "$tool/sr_mems.c"
cp "$1" "$work/card.bin"
"$test" export "$work/card.bin" "$work/ours"
slots=$("$work/sst" "$work/card.bin" | grep -c '^Slot_')
compared=0
last=
for slot in $(seq 1 "$slots"); do
    [ -d "$work/ours/$slot" ] || continue
    mkdir "$work/theirs$slot"
    for ours in "$work/ours/$slot"/*.BUP; do
        name=$(basename "$ours" .BUP)
        index=$("$work/sst" "$work/card.bin" -t "$slot" | sed -n "s/^ *Save_\([0-9]*\) *: $name .*/\1/p" | head -1)
        (cd "$work/theirs$slot" && "$work/sst" "$work/card.bin" -t "$slot" -x "$index" > /dev/null)
        cmp "$ours" "$work/theirs$slot/$name.BUP"
        compared=$((compared + 1))
        last=$ours
    done
done
echo "savetool: $compared .BUP file(s) identical"

# One of those saves into every other game's area by both: the whole file must come out the same.
imported=0
for slot in $(seq 1 "$slots"); do
    [ "$work/ours/$slot/$(basename "$last")" = "$last" ] && continue
    cp "$work/card.bin" "$work/theirs.bin"
    "$work/sst" "$work/theirs.bin" -t "$slot" -i "$last" > /dev/null
    "$test" import "$work/card.bin" "$slot" "$last" "$work/ours.bin"
    cmp "$work/ours.bin" "$work/theirs.bin"
    imported=$((imported + 1))
done
echo "savetool: $imported import(s) give the same file"
