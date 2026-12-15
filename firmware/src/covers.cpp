// The covers the SAROO shows beside its list of games: /SAROO/cover.bin, one picture per disc, for the page.
// The file (SAROO Firm_MCU/Saturn/saturn_utils.c, find_cover and load_cover): 2048 entries of 32 bytes on top,
// then the pictures. An entry: the disc's product number (IP.BIN +0x20, cut at its last 'V' and then at a space)
// with a 0 after it, in 12 bytes; adler32 of IP.BIN +0x30..+0x70 (LE); where the picture starts; width, height
// (LE u16). The SAROO stops at the first entry that starts with a 0 and takes the first one that matches. A
// picture: 256 BGRA colours (1 KB) and a byte a pixel, top row first. The SAROO reads the top of the file once, at
// power-on, so whatever is done here shows from the next one.
// ponytail: a picture put here is added at the end of the file and the one before is left where it was, unread.
// A card that has its covers changed hundreds of times grows by 17 KB each; a compaction is the upgrade.
#include <WebServer.h>

#include "card_path.h"
#include "cart.h"
#include "files.h"
#include "games.h"
#include "json.h"

static const char COVERS[] = "/SAROO/cover.bin";
static const uint32_t ENTRIES = 2048, TOP = ENTRIES * 32, MAX_W = 128, MAX_H = 128;
static WebServer *web;
static uint8_t *top;  // 64 KB in PSRAM, only while a request is served (the handlers run one at a time, in loop())
static uint8_t *incoming;
static uint32_t incoming_n;

static uint32_t adler32(const uint8_t *p, size_t n) {
    uint32_t a = 1, b = 0;
    while (n--) a = (a + *p++) % 65521, b = (b + a) % 65521;
    return b << 16 | a;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void put_le32(uint8_t *p, uint32_t v) { p[0] = v, p[1] = v >> 8, p[2] = v >> 16, p[3] = v >> 24; }

// How the SAROO names a game's cover. False when the folder holds no disc it would read.
static bool cover_key(const String &folder, char gid[17], uint32_t &sum) {
    uint8_t header[512];
    if (folder.indexOf("..") >= 0 || folder.indexOf('/') >= 0) return false;
    if (!game_header(String(GAMES_DIR) + "/" + folder, header)) return false;
    memcpy(gid, header + 0x20, 16);
    gid[16] = 0;
    if (char *v = strrchr(gid, 'V')) *v = 0;
    if (char *space = strchr(gid, ' ')) *space = 0;
    sum = adler32(header + 0x30, 64);
    return true;
}

static bool is(const uint8_t *entry, const char *gid, uint32_t sum) {
    return entry[0] && !strncmp((const char *)entry, gid, 12) && le32(entry + 12) == sum;
}

// The size of cover.bin, 0 when there is none. From the folder's listing: the monitor has no other way to say.
static bool covers_size(uint32_t &size) {
    String listing;
    if (!cart_cmd("ls /SAROO", &listing, 3000)) return false;
    const char *at = listing.c_str(), *name;
    bool dir;
    size = 0;
    for (size_t n; ls_entry(at, dir, size, name, n);)
        if (!dir && n == strlen(COVERS) - 7 && !strncasecmp(name, COVERS + 7, n)) return true;
    size = 0;
    return true;
}

static bool read_top() {
    for (uint32_t at = 0; at < TOP; at += 8192)
        if (!cart_fread(COVERS, at, top + at, 8192)) return false;
    return true;
}

struct Bytes {
    const uint8_t *data;
    uint32_t at;
};
static bool from_memory(uint8_t *dst, uint32_t n, void *ctx) {
    Bytes *b = (Bytes *)ctx;
    memcpy(dst, b->data + b->at, n);
    b->at += n;
    return true;
}
static bool patch(uint32_t offset, const uint8_t *data, uint32_t n) {
    Bytes b = {data, 0};
    return cart_patch(COVERS, offset, n, from_memory, &b);
}

static void refuse(int code, const char *why) { web->send(code, "text/plain", why); }

// GET /api/cover?folder=<a folder of /SAROO/ISO>: the picture as it is in the file, after 4 bytes of width and
// height (LE u16). 404: the game has none.
// PUT the same (the body: a file field of a form). DELETE: the game shows none.
static void api_cover() {
    String folder = web->arg("folder");
    char gid[17] = "";
    uint32_t sum, size;
    if (!cart_files_ok()) return refuse(409, "the card can only be reached in the SAROO's menu, with no game running");
    if (!(top = (uint8_t *)heap_caps_malloc(TOP, MALLOC_CAP_SPIRAM))) return refuse(503, "no memory");
    if (!cart_take(5000)) return free(top), refuse(503, "the SAROO is busy, try again");
    int code = 200;
    const char *why = "ok";
    uint8_t *picture = nullptr;
    uint32_t picture_n = 0;
    if (!cover_key(folder, gid, sum)) code = 404, why = "no Saturn disc in that folder";
    else if (!covers_size(size)) code = 503, why = "the card did not answer";
    else if (web->method() == HTTP_GET) {
        code = 404, why = "no cover";
        if (size > TOP && read_top())
            for (uint32_t i = 0; i < ENTRIES && top[i * 32]; i++) {
                const uint8_t *e = top + i * 32;
                if (!is(e, gid, sum)) continue;
                uint32_t w = e[20] | e[21] << 8, h = e[22] | e[23] << 8, n = 4 + 1024 + w * h;
                if (w > 256 || h > 256 || !(picture = (uint8_t *)heap_caps_malloc(n, MALLOC_CAP_SPIRAM))) break;
                picture[0] = w, picture[1] = w >> 8, picture[2] = h, picture[3] = h >> 8;
                if (cart_fread(COVERS, le32(e + 16), picture + 4, n - 4)) code = 200, picture_n = n;
                break;
            }
    } else if (web->method() == HTTP_DELETE) {
        bool any = false, ok = size > TOP && read_top();
        // The entry stays (the SAROO stops at an empty one) under a name no disc has.
        for (uint32_t i = 0; ok && i < ENTRIES && top[i * 32]; i++)
            if (is(top + i * 32, gid, sum)) {
                uint8_t gone[12] = {'-'};
                ok = patch(i * 32, gone, 12), any = true;
            }
        if (!ok) code = 500, why = "the card did not take it";
        else if (!any) code = 404, why = "no cover";
    } else if (web->method() == HTTP_PUT || web->method() == HTTP_POST) {
        uint32_t w = incoming_n >= 4 ? incoming[0] | incoming[1] << 8 : 0, h = incoming_n >= 4 ? incoming[2] | incoming[3] << 8 : 0;
        if (!w || !h || w > MAX_W || h > MAX_H || incoming_n != 4 + 1024 + w * h) code = 400, why = "not a picture of up to 128x128 with 256 colours";
        else if (strlen(gid) > 11) code = 400, why = "this disc's product number does not fit the file";
        else {
            bool ok = true;
            if (size < TOP) {  // no cover.bin yet: an empty top first
                memset(top, 0, TOP);
                ok = patch(0, top, TOP);
                size = TOP;
            }
            ok = ok && read_top();
            // Over the game's entries, or the first free one: one with no name, or one taken away above.
            int at = -1, free_at = -1;
            uint32_t i = 0;
            for (; ok && i < ENTRIES && top[i * 32]; i++) {
                if (is(top + i * 32, gid, sum) && at < 0) at = i;
                if (top[i * 32] == '-' && !top[i * 32 + 1] && free_at < 0) free_at = i;
            }
            if (at < 0) at = free_at >= 0 ? free_at : i < ENTRIES ? (int)i : -1;
            if (!ok) code = 500, why = "the card did not answer";
            else if (at < 0) code = 507, why = "cover.bin is full (2048 covers)";
            else {
                uint8_t entry[32] = {};
                strncpy((char *)entry, gid, 12);
                put_le32(entry + 12, sum);
                put_le32(entry + 16, size);
                memcpy(entry + 20, incoming, 4);
                // The picture first, then the entry that points at it: a picture cut half way is never shown.
                ok = patch(size, incoming + 4, incoming_n - 4) && patch(at * 32, entry, 32);
                // Any other entry of the same game would still be found first or later: point them all here.
                for (uint32_t j = at + 1; ok && j < ENTRIES && top[j * 32]; j++)
                    if (is(top + j * 32, gid, sum)) ok = patch(j * 32, entry, 32);
                if (!ok) code = 500, why = "the card did not take it";
            }
        }
    } else code = 405, why = "GET, PUT or DELETE";
    cart_give();
    free(top);
    top = nullptr;
    free(incoming);
    incoming = nullptr, incoming_n = 0;
    logf("covers: %s %s %s: %d", web->method() == HTTP_GET ? "read" : web->method() == HTTP_DELETE ? "removed" : "put", folder.c_str(), gid, code);
    if (picture_n) web->send_P(200, "application/octet-stream", (const char *)picture, picture_n);
    else refuse(code, why);
    free(picture);
}

int cover_of(const String &folder, bool remove) {
    char gid[17];
    uint32_t sum, size;
    int v = -1;
    if (!cart_files_ok() || !(top = (uint8_t *)heap_caps_malloc(TOP, MALLOC_CAP_SPIRAM))) return -1;
    if (cart_take(5000)) {
        if (cover_key(folder, gid, sum) && covers_size(size)) {
            v = 0;
            if (size > TOP && read_top())
                for (uint32_t i = 0; v >= 0 && i < ENTRIES && top[i * 32]; i++) {
                    if (!is(top + i * 32, gid, sum)) continue;
                    uint8_t gone[12] = {'-'};
                    v = !remove ? 1 : patch(i * 32, gone, 12) ? 0 : -1;
                }
        }
        cart_give();
    }
    free(top);
    top = nullptr;
    return v;
}

static void cover_piece() {
    HTTPUpload &piece = web->upload();
    if (piece.status == UPLOAD_FILE_START) free(incoming), incoming = nullptr, incoming_n = 0;
    else if (piece.status == UPLOAD_FILE_WRITE && incoming_n + piece.currentSize <= 4 + 1024 + MAX_W * MAX_H) {
        uint8_t *more = (uint8_t *)heap_caps_realloc(incoming, incoming_n + piece.currentSize, MALLOC_CAP_SPIRAM);
        if (more) memcpy(more + incoming_n, piece.buf, piece.currentSize), incoming = more, incoming_n += piece.currentSize;
    }
}

void covers_begin(WebServer &server) {
    web = &server;
    // GET and DELETE first, with no upload callback: the WebServer calls it for a DELETE's body too (as "raw") and
    // upload() is a null pointer there. PUT and POST fall to the last one: a file is only taken by a handler that
    // answers POST.
    server.on("/api/cover", HTTP_GET, api_cover);
    server.on("/api/cover", HTTP_DELETE, api_cover);
    server.on("/api/cover", HTTP_ANY, api_cover, cover_piece);
}
