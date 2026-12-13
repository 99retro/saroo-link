// Stand-ins for the few emulator headers that Kronos's netlink.c, sock-linux.c and thr-macosx.c include
// (tools/emu_netlink_test.sh). Only what those three files use.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef uintptr_t pointer;
#define FASTCALL
#define UNUSED __attribute__((unused))
