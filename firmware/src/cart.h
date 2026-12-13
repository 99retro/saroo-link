// What the rest of the firmware may do with the SAROO (implemented in main.cpp).
#pragma once
#include <Arduino.h>

extern const char *const LINK_VERSION;
extern volatile bool cart_ready;

void logf(const char *fmt, ...);

// Exclusive use of the SAROO's monitor. Everything below only between take and give.
bool cart_take(uint32_t wait_ms);
void cart_give();

// May the card's files be read and written right now? Only while a game is running (see main.cpp); anything that
// touches a file (cart_fread, cart_file, the monitor's ls, fput, frm) asks first and says so when it may not.
bool cart_files_ok();

// The monitor's commands (monitor_proto.h).
bool cart_cmd(const String &line, String *out = nullptr, uint32_t ms = 3000);
bool cart_read(uint32_t address, uint8_t *dst, uint32_t length);
bool cart_write(uint32_t address, const uint8_t *src, uint32_t length);
bool cart_snap(uint8_t *dst, uint32_t length, uint32_t ms);
bool cart_fread(const String &path, uint32_t offset, uint8_t *dst, uint32_t length);
bool cart_net(uint8_t lines, const uint8_t *out, size_t n, size_t &taken, uint8_t &mcr, uint8_t *in, size_t &in_n);
bool cart_file(const String &path, bool (*sink)(const uint8_t *, uint32_t, void *), void *ctx, uint32_t &bytes);
bool cart_store(const String &path, uint32_t length, bool (*source)(uint8_t *, uint32_t, void *), void *ctx);

// The Saturn and what it keeps in the SDRAM are big-endian.
inline uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
inline void put32(uint8_t *p, uint32_t v) {
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}
