// What the rest of the firmware may do with the SAROO (implemented in main.cpp).
#pragma once
#include <Arduino.h>

extern const char *const LINK_VERSION;
extern volatile bool cart_ready;
extern bool cart_gated;  // the module on the card is the one with the gate (and the agent with the hook)

void logf(const char *fmt, ...);

// Exclusive use of the SAROO's monitor. Everything below only between take and give.
bool cart_take(uint32_t wait_ms);
void cart_give();

// May the card's files be read and written right now? In the SAROO's menu, with a module that takes turns with
// the menu's own reading (see main.cpp); not with a game running. Anything that touches a file (cart_fread,
// cart_file, cart_store, cart_patch, the monitor's ls and frm) asks first and says so when it may not.
bool cart_files_ok();
void cart_files_pause(uint32_t ms);  // a game is about to be started: no file call of ours for this long
// What the web page does, for the SAROO Link's menu on the TV (menu_link.cpp): a restart (a new network saved),
// the card's saves copied to the Link (the answer is what the page shows: "1234 bytes copied", ...).
void link_restart(const char *why);
// The time, from the network (NTP), in the zone the web page said: false until it is known. The offset is in
// minutes east of UTC (-180 for Brasília); CLOCK_UNSET until a page set it.
const int CLOCK_UNSET = -100000;
bool link_time(struct tm &out);
int link_offset();
String link_copy_saves();

// The monitor's commands (monitor_proto.h).
bool cart_cmd(const String &line, String *out = nullptr, uint32_t ms = 3000);
bool cart_read(uint32_t address, uint8_t *dst, uint32_t length);
bool cart_write(uint32_t address, const uint8_t *src, uint32_t length);
bool cart_snap(uint8_t *dst, uint32_t length, uint32_t ms);
bool cart_fread(const String &path, uint32_t offset, uint8_t *dst, uint32_t length);
bool cart_net(uint8_t lines, const uint8_t *out, size_t n, size_t &taken, uint8_t &mcr, uint8_t *in, size_t &in_n);
bool cart_file(const String &path, bool (*sink)(const uint8_t *, uint32_t, void *), void *ctx, uint32_t &bytes);
// cart_store: the file made anew (whatever was there is gone the moment it starts). cart_patch: bytes written into
// the file as it is. SS_SAVE.BIN and SS_MEMS.BIN only ever by cart_patch and inside their present size: the SAROO
// keeps both open for good, and a file made anew under its feet has it writing into clusters that are no longer
// the file's. A game without a place in SS_SAVE.BIN yet gets one the first time it is started.
bool cart_store(const String &path, uint32_t length, bool (*source)(uint8_t *, uint32_t, void *), void *ctx);
bool cart_patch(const String &path, uint32_t offset, uint32_t length, bool (*source)(uint8_t *, uint32_t, void *), void *ctx);

// The Saturn and what it keeps in the SDRAM are big-endian.
inline uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
inline void put32(uint8_t *p, uint32_t v) {
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}
