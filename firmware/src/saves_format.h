// The SAROO's save file (SS_SAVE.BIN) and the .BUP files people pass around: list, export, import, delete.
// Plain C++, no Arduino: saves.cpp uses it on the Link and tools/saves_test.cpp on a computer.
//
// Read in the SAROO's sources (Firm_MCU/Saturn/saturn_utils.c: open_savefile, load_savefile, flush_savefile;
// Firm_Saturn/game_save.c: sro_bup_*; tools/savetool/sr_bup.c) and checked against a real file and that savetool:
//
//   SS_SAVE.BIN  64 KiB of index, then one 64 KiB area per game that was ever started.
//     index      "Saroo Save File", zero ended; from the second on, 16 bytes per game: its id as the disc's header
//                has it, product number and version ("MK-81200  V1.000"). Four zero bytes end the list. Entry i
//                owns the area at i * 64 KiB. The SAROO finds a game by the first 8 characters.
//     area       512 blocks of 128 bytes, big-endian. The SAROO's own layout, not the Saturn's backup memory.
//       block 0  "SaroSave", +0x08 size (0x10000), +0x0C block size (0x80), +0x0E free blocks, +0x20 the game's id
//                (zeros in some), +0x3E first save's block (0: none), +0x40 512 bits, one per block in use, the
//                low bit of each byte first
//       a save   its first block: +0x00 name (11, zero ended), +0x0C bytes of data, +0x10 comment (10),
//                +0x1B language, +0x1C date (minutes since 1980), +0x3E next save's block, +0x40 512 bits: the
//                blocks that hold its data, used in rising order
//     An area stays all zeros until its game first asks for the backup memory: the SAROO's code inside the Saturn
//     formats it then.
//
//   .BUP         Pseudo Saturn Kai's "Vmem" file, what save sites and the SAROO's savetool exchange: a header of
//                64 bytes, then the data. +0x00 "Vmem", +0x10 name (12), +0x1C comment (11), +0x27 language,
//                +0x28 date, +0x2C bytes of data, +0x34 the date again; big-endian. ss_export writes what the
//                savetool writes, byte for byte (tools/saves_test.sh compares the two).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

static const uint32_t SS_AREA = 0x10000, SS_BLOCK = 128, SS_BLOCKS = 512, BUP_HEADER = 64;
static const uint32_t SS_MAX_DATA = (SS_BLOCKS - 2) * SS_BLOCK;  // a save alone in its area: all but block 0 and its own first

enum { SS_OK, SS_NOT_BUP, SS_DAMAGED, SS_FULL };

struct SsSave {
    char name[12];           // zero ended
    uint8_t comment[11];     // as stored: ASCII, or the Saturn's half-width katakana (ss_text)
    uint8_t language;        // 0 Japanese, 1 English, 2 French, 3 German, 4 Spanish, 5 Italian
    uint32_t date, size;     // minutes since 1980-01-01; bytes of data
    uint16_t block, blocks;  // its first block; how many it takes, that one included
};

static inline uint32_t ss_be16(const uint8_t *p) { return p[0] << 8 | p[1]; }
static inline uint32_t ss_be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static inline void ss_put16(uint8_t *p, uint32_t v) { p[0] = v >> 8, p[1] = v; }
static inline void ss_put32(uint8_t *p, uint32_t v) { p[0] = v >> 24, p[1] = v >> 16, p[2] = v >> 8, p[3] = v; }
static inline bool ss_bit(const uint8_t *map, uint32_t i) { return map[i / 8] >> (i & 7) & 1; }
static inline void ss_set(uint8_t *map, uint32_t i, bool on) { map[i / 8] = (map[i / 8] & ~(1 << (i & 7))) | on << (i & 7); }

// ---------------------------------------------------------------- the file

// How many games the file has an area for (slots 1 to that). -1: not a SAROO save file.
// An entry of the index whose area the file is too short to hold does not count, nor do the ones after it.
static inline int ss_games(const uint8_t *image, size_t size) {
    if (size < SS_AREA || memcmp(image, "Saroo Save File", 16)) return -1;
    int n = 0;
    while (n + 1 < 4096 && ss_be32(image + (n + 1) * 16) && (size_t)(n + 2) * SS_AREA <= size) n++;
    return n;
}

// Whole: every game of the index has its area and the file ends there. What the SAROO itself always leaves.
static inline bool ss_intact(const uint8_t *image, size_t size) {
    int n = ss_games(image, size);
    return n >= 0 && size == (size_t)(n + 1) * SS_AREA && (n == 4095 || !ss_be32(image + (n + 1) * 16));
}

// A game's slot, found the way the SAROO does: the first entry with the same first 8 characters. 0: none.
static inline int ss_find_game(const uint8_t *image, size_t size, const uint8_t *id) {
    for (int slot = 1, n = ss_games(image, size); slot <= n; slot++) {
        if (!strncmp((const char *)image + slot * 16, (const char *)id, 8)) return slot;
    }
    return 0;
}

static inline bool ss_formatted(const uint8_t *area) { return !memcmp(area, "SaroSave", 8); }

static inline void ss_format(uint8_t *area, const uint8_t *id) {
    memset(area, 0, SS_AREA);
    memcpy(area, "SaroSave", 8);
    ss_put32(area + 0x08, SS_AREA);
    ss_put16(area + 0x0C, SS_BLOCK);
    ss_put16(area + 0x0E, SS_BLOCKS - 1);
    memcpy(area + 0x20, id, 16);
    area[0x40] = 1;  // block 0 is this header
}

// An empty save file: the index alone. image needs SS_AREA bytes; returns the file's size.
static inline size_t ss_new(uint8_t *image) {
    memset(image, 0, SS_AREA);
    memcpy(image, "Saroo Save File", 16);
    return SS_AREA;
}

// A game's slot, added at the end of the file when the game has none (size grows by one area; room is what image
// can hold). 0: no room, or not a whole save file. The new area is formatted, which the SAROO leaves to the game.
static inline int ss_create(uint8_t *image, size_t &size, size_t room, const uint8_t *id) {
    int slot = ss_find_game(image, size, id);
    if (slot) return slot;
    slot = ss_games(image, size) + 1;
    if (!ss_intact(image, size) || slot > 4095 || (size_t)(slot + 1) * SS_AREA > room) return 0;
    memcpy(image + slot * 16, id, 16);
    ss_format(image + slot * SS_AREA, id);
    size += SS_AREA;
    return slot;
}

// ---------------------------------------------------------------- an area

// The saves of an area, in the order of its chain; the first max go to out (which may be null). -1: damaged
// (a chain that leaves the area or goes round, a save with fewer blocks than its data needs).
static inline int ss_list(const uint8_t *area, SsSave *out, int max) {
    if (!ss_formatted(area)) return 0;
    int n = 0;
    for (uint32_t block = ss_be16(area + 0x3E); block; n++) {
        if (block >= SS_BLOCKS || n >= (int)SS_BLOCKS) return -1;
        const uint8_t *p = area + block * SS_BLOCK;
        SsSave save = {};
        strncpy(save.name, (const char *)p, 11);
        memcpy(save.comment, p + 0x10, 10);
        save.language = p[0x1B];
        save.size = ss_be32(p + 0x0C);
        save.date = ss_be32(p + 0x1C);
        save.block = block;
        save.blocks = 1;
        for (uint32_t i = 0; i < SS_BLOCKS; i++) save.blocks += ss_bit(p + 0x40, i);
        if (ss_bit(p + 0x40, 0) || save.size > SS_MAX_DATA || (save.size + SS_BLOCK - 1) / SS_BLOCK > save.blocks - 1u) return -1;
        if (n < max) out[n] = save;
        block = ss_be16(p + 0x3E);
    }
    return n;
}

// The first block of the save with this name, 0 when there is none. Only on an area ss_list accepts.
static inline uint32_t ss_find(const uint8_t *area, const char *name) {
    for (uint32_t block = ss_be16(area + 0x3E); block; block = ss_be16(area + block * SS_BLOCK + 0x3E)) {
        if (!strncmp((const char *)area + block * SS_BLOCK, name, 11)) return block;
    }
    return 0;
}

static inline void ss_count(uint8_t *area) {  // the header's count of free blocks, from the map
    uint32_t free = 0;
    for (uint32_t i = 0; i < SS_BLOCKS; i++) free += !ss_bit(area + 0x40, i);
    ss_put16(area + 0x0E, free);
}

// Takes a save out; block is its first block, from ss_list. Its blocks are freed and not wiped, as the SAROO does.
static inline bool ss_delete(uint8_t *area, uint32_t block) {
    uint32_t before = 0;  // block 0 holds the first link of the chain where a save holds the next
    for (uint32_t at, n = 0; (at = ss_be16(area + before * SS_BLOCK + 0x3E)) != block; before = at) {
        if (!at || at >= SS_BLOCKS || ++n > SS_BLOCKS) return false;
    }
    if (!block) return false;
    uint8_t *p = area + block * SS_BLOCK;
    ss_set(area + 0x40, block, false);
    for (uint32_t i = 1; i < SS_BLOCKS; i++) {
        if (ss_bit(p + 0x40, i)) ss_set(area + 0x40, i, false);
    }
    memcpy(area + before * SS_BLOCK + 0x3E, p + 0x3E, 2);
    ss_count(area);
    return true;
}

// A save as a .BUP into out, which needs BUP_HEADER + save.size bytes. Returns that many.
static inline uint32_t ss_export(const uint8_t *area, const SsSave &save, uint8_t *out) {
    const uint8_t *p = area + save.block * SS_BLOCK;
    memset(out, 0, BUP_HEADER);
    memcpy(out, "Vmem", 4);
    memcpy(out + 0x10, save.name, 11);
    memcpy(out + 0x1C, save.comment, 10);
    out[0x27] = save.language;
    ss_put32(out + 0x28, save.date);
    ss_put32(out + 0x2C, save.size);
    ss_put32(out + 0x34, save.date);
    uint8_t *data = out + BUP_HEADER;
    for (uint32_t block = 1, left = save.size; left && block < SS_BLOCKS; block++) {
        if (!ss_bit(p + 0x40, block)) continue;
        uint32_t k = left < SS_BLOCK ? left : SS_BLOCK;
        memcpy(data, area + block * SS_BLOCK, k);
        data += k;
        left -= k;
    }
    return BUP_HEADER + save.size;
}

// A .BUP into an area, the way the SAROO writes a new save (the lowest free blocks, the save last in the chain).
// A save of the same name is replaced: the SAROO would write over it keeping the old size. An area never used is
// formatted first, for the game id (16 bytes). On anything but SS_OK the area is as it was.
static inline int ss_import(uint8_t *area, const uint8_t *id, const uint8_t *bup, size_t n) {
    if (n <= BUP_HEADER || memcmp(bup, "Vmem", 4)) return SS_NOT_BUP;
    uint32_t size = ss_be32(bup + 0x2C), need = 1 + (size + SS_BLOCK - 1) / SS_BLOCK, free = 0;
    if (!size || size > n - BUP_HEADER || size > SS_MAX_DATA || !bup[0x10]) return SS_NOT_BUP;
    char name[12] = {};
    strncpy(name, (const char *)bup + 0x10, 11);
    if (ss_formatted(area)) {
        if (ss_list(area, nullptr, 0) < 0) return SS_DAMAGED;
        for (uint32_t i = 0; i < SS_BLOCKS; i++) free += !ss_bit(area + 0x40, i);
        uint32_t there = ss_find(area, name);
        for (uint32_t i = 0; there && i < SS_BLOCKS; i++) free += i == there || ss_bit(area + there * SS_BLOCK + 0x40, i);
        if (need > free) return SS_FULL;
        if (there) ss_delete(area, there);
    } else {
        ss_format(area, id);
    }
    uint32_t first = 0, last = 0;
    while (ss_bit(area + 0x40, first)) first++;
    ss_set(area + 0x40, first, true);
    uint8_t *p = area + first * SS_BLOCK;
    memset(p, 0, SS_BLOCK);
    memcpy(p, name, 11);
    ss_put32(p + 0x0C, size);
    memcpy(p + 0x10, bup + 0x1C, 10);
    p[0x1B] = bup[0x27];
    memcpy(p + 0x1C, bup + 0x28, 4);
    const uint8_t *data = bup + BUP_HEADER;
    for (uint32_t block = 1, left = size; left && block < SS_BLOCKS; block++) {
        if (ss_bit(area + 0x40, block)) continue;
        ss_set(area + 0x40, block, true);
        ss_set(p + 0x40, block, true);
        uint32_t k = left < SS_BLOCK ? left : SS_BLOCK;
        memset(area + block * SS_BLOCK, 0, SS_BLOCK);
        memcpy(area + block * SS_BLOCK, data, k);
        data += k;
        left -= k;
    }
    for (uint32_t at; (at = ss_be16(area + last * SS_BLOCK + 0x3E));) last = at;
    ss_put16(area + last * SS_BLOCK + 0x3E, first);
    ss_count(area);
    return SS_OK;
}

// ---------------------------------------------------------------- the game that is running

// The SAROO keeps the running game's area in the cartridge's memory and writes all of it back over the file's
// whenever the game saves. Given that memory (its first n bytes; SS_BLOCK is enough to tell, SS_AREA to be sure),
// the slot it belongs to: the area that is equal to it, or else the game its header names. 0: it cannot be told,
// or the memory holds no formatted area (no game started yet, or one that has not asked for its saves).
static inline int ss_running(const uint8_t *image, size_t size, const uint8_t *memory, size_t n) {
    if (!ss_formatted(memory)) return 0;
    for (int slot = 1, games = ss_games(image, size); slot <= games; slot++) {
        if (!memcmp(image + slot * SS_AREA, memory, n)) return slot;
    }
    return memory[0x20] ? ss_find_game(image, size, memory + 0x20) : 0;
}

// ---------------------------------------------------------------- a copy back

// Every game of src that dst also has an area for gets its area as src has it. An area src never formatted, one
// that is already the same, and one marked in skip (by dst's slots, may be null) are not touched.
// Returns how many areas changed; left: the games of src that dst has no area for, or that skip held back.
static inline int ss_restore(uint8_t *dst, size_t dst_size, const uint8_t *src, size_t src_size, const bool *skip, int &left) {
    int changed = 0;
    left = 0;
    for (int from = 1, n = ss_games(src, src_size); from <= n; from++) {
        const uint8_t *area = src + from * SS_AREA;
        int to = ss_find_game(dst, dst_size, src + from * 16);
        if (!ss_formatted(area) || (to && !memcmp(dst + to * SS_AREA, area, SS_AREA))) continue;
        if (!to || (skip && skip[to])) {
            left++;
            continue;
        }
        memcpy(dst + to * SS_AREA, area, SS_AREA);
        changed++;
    }
    return changed;
}

// ---------------------------------------------------------------- for showing

// A name or a comment as UTF-8: ASCII as it is, the Saturn's half-width katakana (JIS X 0201), '?' for the rest.
// out needs 3 * n + 1 bytes. ponytail: comments in full Shift-JIS (kanji) come out as question marks.
static inline void ss_text(const uint8_t *raw, int n, char *out) {
    for (int i = 0; i < n && raw[i]; i++) {
        uint8_t c = raw[i];
        if (c >= 0x20 && c < 0x7F) {
            *out++ = c;
        } else if (c >= 0xA1 && c <= 0xDF) {
            uint32_t u = 0xFF61 + c - 0xA1;
            *out++ = 0xE0 | u >> 12;
            *out++ = 0x80 | (u >> 6 & 0x3F);
            *out++ = 0x80 | (u & 0x3F);
        } else {
            *out++ = '?';
        }
    }
    *out = 0;
}
