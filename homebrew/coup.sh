#!/bin/sh
# Coup for the Saturn (github.com/likeagfeld/coup-saturn: a card game for 2 to 6, Saturns and browsers at the same
# table), built to go online through the Link's software modem instead of a NetLink cartridge and a telephone.
#
# Its source has no licence, so none of it is in this repository: it is fetched here, at the revision this was
# tried with, and three functions of its serial driver are given new bodies, which call firmware/src/softuart.h.
# The disc that comes out is for the card of whoever built it.
#   homebrew/coup.sh        needs git, python3 and Docker; leaves homebrew/build/Coup/{Coup.cue,track01.bin,track02.bin}
set -e
cd "$(dirname "$0")"
REV=05b5dcb72ca2ffc0b360e322e5bb4c8f917dacc1
SRC=build/coup-saturn
[ -d $SRC ] || git clone -q https://github.com/likeagfeld/coup-saturn $SRC
git -C $SRC checkout -q -f $REV
cp ../firmware/src/softuart.h $SRC/pal/saturn/
python3 - $SRC/pal/saturn/saturn_uart16550.h <<'PY'
import re, sys
path = sys.argv[1]
text = open(path).read()

def body(name, new):  # the function's body, whatever it was
    global text
    at = re.search(r"\b%s\s*\(" % name, text).start()
    start = text.index("{", at)
    depth, end = 1, start + 1
    while depth:
        depth += {"{": 1, "}": -1}.get(text[end], 0)
        end += 1
    text = text[: start + 1] + "\n    (void)uart;\n    " + new + "\n" + text[end - 1 :]

body("saturn_uart_reg_read", "return soft_reg_read((volatile uint8_t *)SOFT_SS, reg);")
body("saturn_uart_reg_write", "soft_reg_write((volatile uint8_t *)SOFT_SS, reg, val);")
body("saturn_uart_detect", "return soft_there((const volatile uint8_t *)SOFT_SS);")
text, n = re.subn(r"(#define SATURN_UART16550_H\n)", r'\1#include "softuart.h"\n', text)
assert n == 1
open(path, "w").write(text)
PY
# Its "stop the music" is a Seek to nowhere, which the SAROO takes as the drive's standby: the file read next (the
# dialing screen's picture) never arrived, and going online froze there. A Seek to "no change" is a pause.
# (CDC_PTYPE_NOCHG, 3 in SEGA_CDC.H; the game's own header stops at 2.)
sed -i.bak 's/CDC_POS_PTYPE(&pos) = CDC_PTYPE_DFL;/CDC_POS_PTYPE(\&pos) = 3;/' $SRC/examples/coup/coup_audio.c
grep -q 'CDC_POS_PTYPE(&pos) = 3;' $SRC/examples/coup/coup_audio.c && rm $SRC/examples/coup/coup_audio.c.bak
make -C $SRC coup-saturn
# The SAROO reads raw tracks only: the music's WAV without its header, to a whole number of sectors.
OUT=build/Coup
rm -rf $OUT && mkdir -p $OUT
cp $SRC/build/coup_game/track01.bin $OUT/
python3 - $SRC/build/coup_game/rebellion.wav $OUT/track02.bin <<'PY'
import sys, wave
sound = wave.open(sys.argv[1])
assert (sound.getnchannels(), sound.getsampwidth(), sound.getframerate()) == (2, 2, 44100)
data = sound.readframes(sound.getnframes())
open(sys.argv[2], "wb").write(data + bytes(-len(data) % 2352))
PY
printf 'FILE "track01.bin" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\nFILE "track02.bin" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n' > $OUT/Coup.cue
ls -l $OUT
