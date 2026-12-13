// The SAROO's monitor (fw-usbtest/src/monitor.c + fw-link/src/link.c) as seen from a host: text commands, a
// "SAROO> " prompt after every answer, binary answers announced by a "DUMP <bytes>" line.
// Built on two functions of whoever includes this:
//   bool get(uint8_t *dst, uint32_t n, uint32_t ms);   exactly n bytes (dst may be null), ms = idle limit
//   bool put(const uint8_t *src, uint32_t n);
// main.cpp gives it the ESP32's USB host port; tools/proto_test.cpp a serial port on a computer, which is how
// this file is tested against a real SAROO without an ESP32.
#pragma once

static const char PROMPT[] = "SAROO> ";

// Read until the stream shows marker (at most 15 characters); keep gets everything read, marker included.
static bool until(const char *marker, String *keep, uint32_t ms) {
    char window[16];
    size_t m = strlen(marker), w = 0;
    for (uint8_t c;;) {
        if (!get(&c, 1, ms)) return false;
        if (keep) *keep += (char)c;
        if (w == m) memmove(window, window + 1, --w);
        window[w++] = c;
        if (w == m && !memcmp(window, marker, m)) return true;
    }
}

// One command; out gets everything up to the next prompt.
bool cart_cmd(const String &line, String *out, uint32_t ms) {
    String l = line + "\r";
    return put((const uint8_t *)l.c_str(), l.length()) && until(PROMPT, out, ms);
}

// Reads up to the "DUMP <bytes>\n" line that starts a binary answer. False, with the stream back at the prompt,
// when the monitor answered something else ("err 4", a usage line).
static bool dump_header(uint32_t &bytes, uint32_t ms) {
    String line;
    for (uint8_t c; get(&c, 1, ms);) {
        line += (char)c;
        if (line == PROMPT) return false;
        if (c != '\n') continue;
        if (line.startsWith("DUMP ")) {
            bytes = strtoul(line.c_str() + 5, nullptr, 10);
            return true;
        }
        line = "";  // the echo of what we typed, an error message
    }
    return false;
}

// A command answered like dump: exactly length bytes, or it failed.
static bool dumped(const char *line, int n, uint8_t *dst, uint32_t length, uint32_t ms) {
    uint32_t bytes;
    if (!put((const uint8_t *)line, n) || !dump_header(bytes, ms)) return false;
    bool ok = get(bytes == length ? dst : nullptr, bytes, 2000) && bytes == length;
    return until(PROMPT, nullptr, 2000) && ok;
}

// The STM32's address space: 0x60000000 FPGA registers, 0x61000000 the cartridge SDRAM (= Saturn 0x02000000).
bool cart_read(uint32_t address, uint8_t *dst, uint32_t length) {
    char line[40];
    return dumped(line, snprintf(line, sizeof line, "dump %lx %lx\r", (unsigned long)address, (unsigned long)length), dst, length, 2000);
}

bool cart_write(uint32_t address, const uint8_t *src, uint32_t length) {
    char line[40];
    String answer;
    int n = snprintf(line, sizeof line, "load %lx %lx\r", (unsigned long)address, (unsigned long)length);
    // "LOAD\n", we send the bytes, "crc <of what landed in memory>" and the prompt.
    if (!put((const uint8_t *)line, n) || !until("LOAD\n", nullptr, 2000) || !put(src, length)) return false;
    return until(PROMPT, &answer, 3000) && answer.indexOf("crc ") >= 0;
}

// One snapshot of the Saturn's memory by the agent (fw-link: snap). False when the Saturn did not answer in ms.
bool cart_snap(uint8_t *dst, uint32_t length, uint32_t ms) {
    char line[40];
    return dumped(line, snprintf(line, sizeof line, "snap %lx %lu\r", (unsigned long)length, (unsigned long)ms), dst, length, ms + 2000);
}

// Part of a file of the SD card (fw-link: fread). False when the file is not there or is shorter than that.
bool cart_fread(const String &path, uint32_t offset, uint8_t *dst, uint32_t length) {
    char line[320];
    return dumped(line, snprintf(line, sizeof line, "fread %lx %lx %s\r", (unsigned long)offset, (unsigned long)length, path.c_str()), dst, length, 3000);
}

// One visit to the NetLink UART in the FPGA (fw-link: net): the modem's lines as the Saturn should see them
// (modem.h: MODEM_*), up to 255 bytes for the Saturn (taken: how many went), and back what the Saturn sent
// (in: 255 bytes) and its {RTS, DTR}. False when the bitstream has no NetLink, or the module is an older one.
bool cart_net(uint8_t lines, const uint8_t *out, size_t n, size_t &taken, uint8_t &mcr, uint8_t *in, size_t &in_n) {
    char line[540];
    uint8_t head[3];
    uint32_t bytes;
    int at = snprintf(line, sizeof line, "net %x ", 0x8000 | lines);
    for (size_t i = 0; i < n && i < 255; i++) at += snprintf(line + at, sizeof line - at, "%02x", out[i]);
    line[at++] = '\r';
    if (!put((const uint8_t *)line, at) || !dump_header(bytes, 1000)) return false;
    bool ok = bytes >= 3 && bytes <= 258 && get(head, 3, 1000) && get(in, bytes - 3, 1000);
    taken = head[0], mcr = head[2], in_n = bytes - 3;
    return until(PROMPT, nullptr, 1000) && ok;
}

// Write a whole file of the SD card (fw-link: fput), its bytes asked from source a piece at a time. The monitor
// truncates the file when it opens it: a transfer that dies half way leaves a short file, so keep a copy of
// anything that matters before writing over it. False when the card refused, source gave up, or what landed
// is not what was sent (CRC-32).
static bool store(const String &line, uint32_t length, bool (*source)(uint8_t *, uint32_t, void *), void *ctx) {
    static uint8_t chunk[1024];
    String answer;
    if (!put((const uint8_t *)line.c_str(), line.length())) return false;
    for (String seen; seen.indexOf("FPUT\n") < 0;) {  // "FPUT\n" and we send; a prompt first means it refused
        uint8_t c;
        if (!get(&c, 1, 3000)) return false;
        seen += (char)c;
        if (seen.endsWith(PROMPT)) return false;
    }
    uint32_t crc = 0xFFFFFFFF;
    for (uint32_t left = length; left;) {
        uint32_t k = left < sizeof chunk ? left : sizeof chunk;
        if (!source(chunk, k, ctx)) return until(PROMPT, nullptr, 5000), false;  // the monitor gives up after 3 s of silence
        for (uint32_t i = 0; i < k; i++) {
            crc ^= chunk[i];
            for (int bit = 0; bit < 8; bit++) crc = crc >> 1 ^ (0xEDB88320 & -(crc & 1));
        }
        if (!put(chunk, k)) return false;
        left -= k;
    }
    char want[32];
    snprintf(want, sizeof want, "crc %08lx err 0", (unsigned long)~crc);
    return until(PROMPT, &answer, 30000) && answer.indexOf(want) >= 0;
}

bool cart_store(const String &path, uint32_t length, bool (*source)(uint8_t *, uint32_t, void *), void *ctx) {
    return store("fput " + String(length, HEX) + " " + path + "\r", length, source, ctx);
}

bool cart_patch(const String &path, uint32_t offset, uint32_t length, bool (*source)(uint8_t *, uint32_t, void *), void *ctx) {
    return store("fwrite " + String(offset, HEX) + " " + String(length, HEX) + " " + path + "\r", length, source, ctx);
}

// A whole file of the SD card, handed to sink a piece at a time. False when there is no such file or sink gave up.
bool cart_file(const String &path, bool (*sink)(const uint8_t *, uint32_t, void *), void *ctx, uint32_t &bytes) {
    static uint8_t chunk[1024];
    String line = "fget " + path + "\r";
    if (!put((const uint8_t *)line.c_str(), line.length()) || !dump_header(bytes, 3000)) return false;
    bool ok = true;
    for (uint32_t left = bytes; left;) {
        uint32_t k = left < sizeof chunk ? left : sizeof chunk;
        if (!get(chunk, k, 3000)) return false;
        ok = ok && sink(chunk, k, ctx);
        left -= k;
    }
    return until(PROMPT, nullptr, 2000) && ok;
}
