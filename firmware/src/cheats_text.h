// Action Replay codes as people paste them, into what the agent writes (ss-agent/agent.S, `cheats`). A code is
// 8 hex digits and 4 more, apart by a space, ":" or "+" or nothing: TAAAAAAA VVVV. Type 1 writes 16 bits, type 3
// 8 bits; type 0 (16 bits once, in Yabause's reading, and in libretro-database's lists) is written as a 1. Master codes (F, B) are what a real cartridge needs to find the game, not us: skipped. A conditional
// (D: the next code only while a word holds a value) is not done: it is skipped with the code it guards, and
// said. A line that starts with # is off. Only the Saturn's work RAM is written to, and 16 bits at even places
// only (an odd one stops the console). Plain C++, so tools/cheats_test.cpp runs it on a computer.
#pragma once
#include <cstdint>
#include <string>

static const int CHEATS_MAX = 319;  // the agent's room: 0xA00 bytes of (code, value) and the 0 that ends them

inline int cheat_hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

// Codes into pairs (code, value); how many there are. note: what was left out, "" if nothing.
inline int cheats_parse(const std::string &text, uint32_t *pairs, std::string &note) {
    int n = 0, skipped = 0, conditional = 0;
    bool skip_next = false;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        size_t first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos || line[first] == '#') continue;
        for (size_t i = 0; i + 12 <= line.size(); i++) {
            if (i && cheat_hex(line[i - 1]) >= 0) continue;  // the start of a run of digits only
            uint32_t code = 0, value = 0;
            size_t j = i;
            for (; j < i + 8 && cheat_hex(line[j]) >= 0; j++) code = code << 4 | cheat_hex(line[j]);
            if (j < i + 8) continue;
            while (j < line.size() && (line[j] == ' ' || line[j] == ':' || line[j] == '+')) j++;
            size_t k = j;
            for (; k < j + 4 && k < line.size() && cheat_hex(line[k]) >= 0; k++) value = value << 4 | cheat_hex(line[k]);
            if (k < j + 4 || (k < line.size() && cheat_hex(line[k]) >= 0)) continue;
            i = k - 1;
            uint32_t type = code >> 28, address = code & 0x0FFFFFFF;
            if (skip_next) {
                skip_next = false;
                continue;
            }
            if (type == 0xF || type == 0xB) continue;
            if (type == 0) type = 1, code |= 0x10000000;
            if (type == 0xD) {
                conditional++, skip_next = true;
                continue;
            }
            bool ram = (address >= 0x06000000 && address < 0x06100000) || (address >= 0x00200000 && address < 0x00300000);
            if (!ram || (type != 1 && type != 3) || (type == 1 && address & 1) || n >= CHEATS_MAX) {
                skipped++;
                continue;
            }
            pairs[2 * n] = code, pairs[2 * n + 1] = value;
            n++;
        }
    }
    note.clear();
    if (conditional) note += std::to_string(conditional) + " conditional (D) left out with the code each guards. ";
    if (skipped) note += std::to_string(skipped) + " left out: not a write into work RAM, or one too many.";
    return n;
}
