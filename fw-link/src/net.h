// One visit to the NetLink UART of the FPGA (fpga/netuart.v), for link.c's "net" command. Apart, and on two
// names of whoever includes it, so that tools/netlink_test.cpp runs these same lines against a model:
//   NET_STAT  read : {room[8:0], 5'b0, RTS, DTR}                  write: {enable, 11'b0, DCD, RI, DSR, CTS}
//   NET_DATA  read : {valid, 7'b0, byte}, taking it              write: a byte for the Saturn
// ctl goes to stat; the bytes in hex go towards the Saturn, as many as there is room for; what the Saturn sent
// comes back. out: how many were taken, the room left (255: that or more), {RTS, DTR}, then the Saturn's bytes.
// At most 255 bytes each way. Returns the length, 0 when the bitstream has no such thing (the stock one reads
// 0xffff there).
#pragma once
#include <stdint.h>
#include <stdio.h>

static uint32_t net_visit(uint32_t ctl, const char *hex, uint8_t *out, uint32_t size) {
  uint32_t stat = NET_STAT, taken = 0, n = 3;
  unsigned v;
  if (stat >> 7 > 256 || (stat & 0x7c)) return 0;
  NET_STAT = ctl;
  for (uint32_t room = stat >> 7; taken < room && taken < 255 && hex[0] && hex[1] && sscanf(hex, "%2x", &v) == 1; hex += 2, taken++) NET_DATA = v;
  for (uint16_t d; n < size && ((d = NET_DATA) & 0x8000);) out[n++] = d;
  stat = NET_STAT;
  out[0] = taken, out[1] = stat >> 7 > 255 ? 255 : stat >> 7, out[2] = stat & 3;
  return n;
}
