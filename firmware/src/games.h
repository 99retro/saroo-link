// The games on the SAROO's SD card, as RetroAchievements identifies them: one folder each under /SAROO/ISO, and
// for the Saturn the hash is the MD5 of the first 512 bytes of data of the disc's first track (its IP.BIN header).
// On top of monitor_proto.h, so tools/proto_test.cpp runs it on a computer against a real SAROO.
#pragma once
#include <strings.h>

static const char GAMES_DIR[] = "/SAROO/ISO";

// The next entry of an "ls" answer ("d          0 name\r\n", "f     123456 name\r\n"). at moves past it.
static bool ls_next(const char *&at, bool &dir, String &name) {
    for (const char *end; (end = strchr(at, '\n')); at = end + 1) {
        size_t n = end - at - (end > at && end[-1] == '\r');
        if (n > 13 && (at[0] == 'd' || at[0] == 'f') && at[1] == ' ' && at[12] == ' ') {
            dir = at[0] == 'd';
            name = String(at + 13, n - 13);
            at = end + 1;
            return true;
        }
    }
    return false;
}

static bool ends_with(const String &name, const char *ext) {
    size_t n = strlen(ext);
    return name.length() > n && !strcasecmp(name.c_str() + name.length() - n, ext);
}

static bool cue_sink(const uint8_t *data, uint32_t n, void *ctx) {
    String *cue = (String *)ctx;
    if (cue->length() < 2048) *cue += String((const char *)data, n);  // the first FILE line is at the top
    return true;
}

// The 512 bytes of a game's folder, in header. False when the folder holds no Saturn disc we can read.
static bool game_header(const String &folder, uint8_t *header) {
    String listing, name, cue, first, wanted;
    if (!cart_cmd("ls " + folder, &listing, 3000)) return false;
    bool dir, wanted_there = false;
    // The image is the one the .cue names; without a .cue, or with one naming a file that is not there, the
    // first image in the folder. ponytail: a disc whose first track is described only by a .ccd or .mds is not read.
    for (int pass = 0; pass < 2; pass++) {
        for (const char *at = listing.c_str(); ls_next(at, dir, name);) {
            if (dir || name.startsWith("._")) continue;
            if (pass == 0 && !cue.length() && ends_with(name, ".cue")) {
                uint32_t bytes;
                if (!cart_file(folder + "/" + name, cue_sink, &cue, bytes)) return false;
                const char *file = strstr(cue.c_str(), "FILE"), *open = file ? strchr(file, '"') : nullptr, *close = open ? strchr(open + 1, '"') : nullptr;
                if (close) wanted = String(open + 1, close - open - 1);
            } else if (pass == 1) {
                if (!first.length() && (ends_with(name, ".iso") || ends_with(name, ".img") || ends_with(name, ".bin") || ends_with(name, ".mdf"))) first = name;
                wanted_there = wanted_there || (wanted.length() && name == wanted);
            }
        }
    }
    String image = wanted_there ? wanted : first;
    uint8_t head[16 + 512];
    static const uint8_t sync[12] = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};
    if (!image.length() || !cart_fread(folder + "/" + image, 0, head, sizeof head)) return false;
    memcpy(header, memcmp(head, sync, 12) ? head : head + 16, 512);  // a 2352-byte sector starts with the sync and a header
    return !memcmp(header, "SEGA SEGASATURN ", 16);
}
