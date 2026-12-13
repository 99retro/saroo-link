#!/bin/sh
# The SAROO Link's NetLink against Kronos's (a Saturn emulator that Yabause's NetLink code lives on in).
# Fetches the emulator's netlink.c, socket and thread layers at a fixed revision (GPL; not kept in this repo),
# builds them as they are with the stand-in headers of tools/emu, and runs tools/emu_netlink_test.cpp both ways.
set -e
cd "$(dirname "$0")"
REV=e21fe2f983165eb80800d1916d59234680ebaa45
SRC=https://raw.githubusercontent.com/FCare/Kronos/$REV/yabause/src
B=emu/build
mkdir -p $B
for f in utils/src/netlink.c utils/include/netlink.h core/net/linux/sock-linux.c core/net/sock.h ctrl/threads/thr-macosx.c ctrl/threads/threads.h; do
    [ -s $B/$(basename $f) ] || curl -fsS -o $B/$(basename $f) $SRC/$f
done
# The emulator's netlink.c shares its buffers between two threads without a lock and damages data on its own
# (EMU_FIX=0 shows it: "raw both 1 3000" is a plain socket, no Link). By default it is built with emu/netlink-fix.py,
# the change anyone playing a Link against Kronos or Yabause has to build their emulator with.
if [ "${EMU_FIX:-1}" = 1 ]; then cp $B/netlink.c $B/netlink-fixed.c && python3 emu/netlink-fix.py $B/netlink-fixed.c; N=netlink-fixed; else N=netlink; fi
cc -w -Wno-error=incompatible-function-pointer-types -DUSESOCKET -Iemu -I$B -c $B/$N.c -o $B/netlink.o
for f in sock-linux thr-macosx; do
    cc -w -Wno-error=incompatible-function-pointer-types -DUSESOCKET -Iemu -I$B -c $B/$f.c -o $B/$f.o
done
c++ -std=c++17 -Wall -Iemu -I$B -o $B/emu_netlink_test emu_netlink_test.cpp $B/netlink.o $B/sock-linux.o $B/thr-macosx.o -lpthread
if [ "${EMU_FIX:-1}" = 1 ]; then
    $B/emu_netlink_test answer
    $B/emu_netlink_test call
else
    $B/emu_netlink_test raw both 1 3000
fi
