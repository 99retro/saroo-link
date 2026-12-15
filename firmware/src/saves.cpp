// The saves on the page: what is inside the card's save file, a save out as a .BUP, somebody else's .BUP in,
// a save deleted, a copy's saves back onto the card. The formats are in saves_format.h.
//
// Reading is done on the Link's own copy of the file (/saves/SS_SAVE.BIN, taken by main.cpp every time the SAROO's
// menu comes back). Writing is the delicate part (RE.md, "Saves"):
//   - the SAROO keeps the file open from power-on to power-off. A file made anew under it (cart_store) has it
//     writing into clusters that are no longer the file's, so the card is only ever patched in place (cart_patch),
//     one game's 64 KB area at a time, and never the index nor past the file's end. A game with no area yet has to
//     be started once on the console: that is when the SAROO gives it one.
//   - a running game has its area in the cartridge's memory and writes it back over the file's, whole, every time
//     it saves. So the card is only changed in the SAROO's menu (cart_files_ok), where nothing is loaded; the game
//     reads its area from the card when it starts.
// Every write: the card's file as it is now -> kept here as the current copy (the one before becomes "previous")
// -> changed in memory -> each area that differs patched and read back -> kept as the current copy.
#include <Arduino.h>
#include <LittleFS.h>
#include <MD5Builder.h>
#include <Preferences.h>

#include "cart.h"
#include "drive.h"
#include "json.h"
#include "saves.h"
#include "saves_format.h"

static const char CARD[] = "/SAROO/SS_SAVE.BIN", NOW[] = "/saves/SS_SAVE.BIN", BEFORE[] = "/saves/previous.bin";
// ponytail: a file of up to 4 MiB, the index and 63 games, held whole in PSRAM (twice while it is being changed).
// A card that has seen more games than that is refused; then work on one area at a time (and the Link's flash,
// which keeps two copies, needs a look too).
static const size_t ROOM = 64 * SS_AREA;

static WebServer *web;
static SemaphoreHandle_t lock;  // one request at a time: the copies on the Link's flash and the buffers below
static uint8_t *memory;         // SS_AREA: an area read back from the card
static SsSave *listed;          // room for every save an area can hold

struct Bytes {
    uint8_t *data;
    size_t size, room;
};
static Bytes incoming;  // a file on its way in from the page
static bool incoming_ok;

// More bytes onto the end of a Bytes in PSRAM. The shape of cart_file's sink.
static bool grow(const uint8_t *chunk, uint32_t n, void *ctx) {
    Bytes *bytes = (Bytes *)ctx;
    if (bytes->size + n > bytes->room) {
        size_t room = max(bytes->room * 2, (size_t)(bytes->size + n + 4096));
        uint8_t *bigger = bytes->size + n > ROOM ? nullptr : (uint8_t *)ps_realloc(bytes->data, room);
        if (!bigger) return false;
        bytes->data = bigger;
        bytes->room = room;
    }
    memcpy(bytes->data + bytes->size, chunk, n);
    bytes->size += n;
    return true;
}

static bool load(const char *path, Bytes &bytes) {
    File file = LittleFS.open(path, "r");
    bytes = {};
    if (!file || !file.size() || file.size() > ROOM || !(bytes.data = (uint8_t *)ps_malloc(file.size()))) return false;
    bytes.size = bytes.room = file.read(bytes.data, file.size());
    return bytes.size == file.size();
}

static String md5_of(const uint8_t *data, size_t n) {
    MD5Builder md5;
    md5.begin();
    md5.add(data, n);
    md5.calculate();
    return md5.toString();
}

// The card holds these bytes now: they become the Link's current copy and what was current the previous one.
// The same bookkeeping as main.cpp's copy_saves, MD5 included, so the two agree on what "changed" means.
// ponytail: main.cpp's copy takes no lock of ours; one that lands in the middle of a write here can leave the two
// copies in the wrong order until the next game starts.
static void keep(const uint8_t *data, size_t n) {
    String md5 = md5_of(data, n);
    Preferences prefs;
    prefs.begin("saves");
    if (prefs.getString("md5") == md5 && LittleFS.exists(NOW)) return;
    LittleFS.remove(BEFORE);
    LittleFS.rename(NOW, BEFORE);
    File out = LittleFS.open(NOW, "w");
    bool ok = out && out.write(data, n) == n;
    out.close();
    if (ok) prefs.putString("md5", md5);
    else logf("saves: the Link's flash did not take the copy");
}

// ---------------------------------------------------------------- writing the card

struct Cursor {
    const uint8_t *data;
    size_t at, size;
};

static bool feed(uint8_t *dst, uint32_t n, void *ctx) {
    Cursor *from = (Cursor *)ctx;
    memcpy(dst, from->data + from->at, n);
    from->at += n;
    return true;
}

// One game's area into the card's file, in place, and read back. Twice at most: after a transfer that died the
// monitor may still be waiting for bytes (it gives up after 3 s of silence), so it is brought back to its prompt first.
static bool put_area(const uint8_t *card, int slot) {
    for (int attempt = 0; attempt < 2; attempt++) {
        Cursor out = {card + slot * SS_AREA, 0, SS_AREA};
        if (cart_patch(CARD, slot * SS_AREA, SS_AREA, feed, &out) && cart_fread(CARD, slot * SS_AREA, memory, SS_AREA) && !memcmp(memory, card + slot * SS_AREA, SS_AREA)) return true;
        logf("saves: the card did not take area %d (attempt %d)", slot, attempt + 1);
        cart_cmd("", nullptr, 6000);
        cart_cmd("", nullptr, 1000);
    }
    return false;
}

enum { IMPORT, ERASE, RESTORE };
struct Change {
    int kind, slot;
    uint32_t block;  // ERASE: the save's first block and its name as the page showed it
    String name;
    const uint8_t *file;  // IMPORT: a .BUP; RESTORE: a whole save file
    size_t size;
};

// What came of a request: the HTTP status, a word the page has a sentence for (lang/*.json, "sv-..."), and for a
// copy brought back how many areas changed and how many games were left out.
struct Said {
    int status;
    const char *why;
    int n, left;
};

static String told(const Said &said) {
    return String("{\"ok\":") + json(said.status == 200) + ",\"why\":" + json(said.why) + ",\"n\":" + said.n + ",\"left\":" + said.left + "}";
}

static String shown(const uint8_t *raw, int n) {
    char text[3 * 16 + 1];
    ss_text(raw, n, text);
    return text;
}

// The change, made on the file as the card has it. Never the index, never the size.
static Said apply(const Change &change, uint8_t *card, size_t size) {
    if (change.kind == RESTORE) {
        int left, n = ss_restore(card, size, change.file, change.size, nullptr, left);
        return {n ? 200 : 409, n ? "restored" : "nothing", n, left};
    }
    if (change.slot < 1 || change.slot > ss_games(card, size)) return {409, "no-area", 0, 0};
    uint8_t *area = card + change.slot * SS_AREA;
    if (change.kind == IMPORT) {
        int result = ss_import(area, card + change.slot * 16, change.file, change.size);
        return {result == SS_OK ? 200 : result == SS_NOT_BUP ? 400 : 409, result == SS_OK ? "imported" : result == SS_FULL ? "full" : result == SS_DAMAGED ? "damaged" : "not-bup", 0, 0};
    }
    // The save must still be the one the page showed: the list there may be older than the card.
    for (int i = 0, n = ss_list(area, listed, SS_BLOCKS); i < n; i++) {
        if (listed[i].block == change.block && shown((const uint8_t *)listed[i].name, 11) == change.name && ss_delete(area, change.block)) return {200, "deleted", 0, 0};
    }
    return {409, "changed", 0, 0};
}

// With the monitor taken: read the card, change, patch the areas that differ, check. card and before are the
// caller's to free.
static Said work(const Change &change, Bytes &card, uint8_t *&before) {
    uint32_t bytes;
    if (!cart_file(CARD, grow, &card, bytes)) return cart_cmd("", nullptr, 3000), Said{500, "read-failed", 0, 0};
    // Not a whole save file: nothing here can mend it (that would take making the file anew), the card reader can.
    if (!ss_intact(card.data, card.size)) return {409, "card-damaged", 0, 0};
    keep(card.data, card.size);
    if (!(before = (uint8_t *)ps_malloc(card.size))) return {500, "memory", 0, 0};
    memcpy(before, card.data, card.size);
    Said said = apply(change, card.data, card.size);
    if (said.status != 200) return said;
    for (int slot = 1, games = ss_games(card.data, card.size); slot <= games; slot++) {
        if (!memcmp(before + slot * SS_AREA, card.data + slot * SS_AREA, SS_AREA)) continue;
        // A game started meanwhile: it may have this area in memory already. The areas written so far are whole and
        // stay; the Link's copy is taken again when the menu is back.
        if (!cart_files_ok()) return {409, "no-game", 0, 0};
        if (!put_area(card.data, slot)) return {500, "write-failed", 0, 0};
    }
    keep(card.data, card.size);
    return said;
}

static Said commit(const Change &change) {
    if (!cart_files_ok()) return {409, "no-game", 0, 0};
    if (!xSemaphoreTake(lock, pdMS_TO_TICKS(500))) return {409, "busy", 0, 0};
    Said said = {409, "busy", 0, 0};
    Bytes card = {};
    uint8_t *before = nullptr;
    if (cart_take(5000)) {
        said = work(change, card, before);
        cart_give();
    }
    free(card.data);
    free(before);
    xSemaphoreGive(lock);
    logf("saves: %s (%d)", said.why, said.status);
    return said;
}

// ---------------------------------------------------------------- the page

// {"files":bool,"previous":bool,"games":[{"slot","id","state":"ok|empty|damaged","free",
//  "saves":[{"block","name","comment","language","date","size","blocks"}]}]}, from the Link's current copy.
static void api_list() {
    Bytes file;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool previous = LittleFS.exists(BEFORE), there = load(NOW, file);
    String out = String("{\"files\":") + json((bool)cart_files_ok()) + ",\"previous\":" + json(previous) + ",\"games\":[";
    for (int slot = 1, games = there ? ss_games(file.data, file.size) : 0; slot <= games; slot++) {
        const uint8_t *area = file.data + slot * SS_AREA;
        int n = ss_list(area, listed, SS_BLOCKS);
        out += String(slot > 1 ? "," : "") + "{\"slot\":" + slot + ",\"id\":" + json(shown(file.data + slot * 16, 16)) + ",\"state\":\"" +
               (n < 0 ? "damaged" : ss_formatted(area) ? "ok" : "empty") + "\",\"free\":" + (ss_formatted(area) ? ss_be16(area + 0x0E) : SS_BLOCKS - 1) + ",\"saves\":[";
        for (int i = 0; i < n; i++) {
            const SsSave &save = listed[i];
            out += String(i ? "," : "") + "{\"block\":" + save.block + ",\"name\":" + json(shown((const uint8_t *)save.name, 11)) + ",\"comment\":" +
                   json(shown(save.comment, 10)) + ",\"language\":" + save.language + ",\"date\":" + save.date + ",\"size\":" + save.size + ",\"blocks\":" + save.blocks + "}";
        }
        out += "]}";
    }
    free(file.data);
    xSemaphoreGive(lock);
    web->send(200, "application/json", out + "]}");
}

// GET /api/saves/bup?slot=&block= : one save of the current copy as a .BUP.
static void api_bup() {
    int slot = web->arg("slot").toInt();
    uint32_t block = web->arg("block").toInt();
    Bytes file;
    uint8_t *out = nullptr;
    uint32_t bytes = 0;
    String name;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (load(NOW, file) && slot >= 1 && slot <= ss_games(file.data, file.size)) {
        const uint8_t *area = file.data + slot * SS_AREA;
        for (int i = 0, n = ss_list(area, listed, SS_BLOCKS); i < n && !out; i++) {
            if (listed[i].block != block || !(out = (uint8_t *)ps_malloc(BUP_HEADER + listed[i].size))) continue;
            bytes = ss_export(area, listed[i], out);
            name = listed[i].name;
        }
    }
    free(file.data);
    xSemaphoreGive(lock);
    if (!out) return web->send(404, "text/plain", "no such save");
    for (unsigned i = 0; i < name.length(); i++) {
        if (!isalnum((uint8_t)name[i]) && name[i] != '_' && name[i] != '-') name[i] = '_';
    }
    web->sendHeader("Content-Disposition", "attachment; filename=\"" + name + ".BUP\"");
    web->send_P(200, "application/octet-stream", (const char *)out, bytes);
    free(out);
}

static void answer(const Said &said) { web->send(said.status, "application/json", told(said)); }

// POST /api/saves/upload?slot= with one file: a .BUP for that game, or a whole SS_SAVE.BIN to bring back.
static void upload_piece() {
    HTTPUpload &piece = web->upload();
    if (piece.status == UPLOAD_FILE_START) {
        free(incoming.data);
        incoming = {};
        incoming_ok = true;
    } else if (piece.status == UPLOAD_FILE_WRITE) {
        incoming_ok = incoming_ok && grow(piece.buf, piece.currentSize, &incoming);
    } else if (piece.status == UPLOAD_FILE_ABORTED) {
        incoming_ok = false;
    }
}

static void api_upload() {
    Said said = {400, "not-bup", 0, 0};
    if (incoming_ok && incoming.size > BUP_HEADER) {
        bool whole = ss_games(incoming.data, incoming.size) >= 0;
        said = commit({whole ? RESTORE : IMPORT, (int)web->arg("slot").toInt(), 0, "", incoming.data, incoming.size});
    }
    free(incoming.data);
    incoming = {};
    incoming_ok = false;
    answer(said);
}

bool saves_erase(int slot, uint32_t block, const String &name) { return commit({ERASE, slot, block, name, nullptr, 0}).status == 200; }

static void api_delete() { answer(commit({ERASE, (int)web->arg("slot").toInt(), (uint32_t)web->arg("block").toInt(), web->arg("name"), nullptr, 0})); }

// POST /api/saves/restore?from=current|previous : the saves of one of the Link's two copies back onto the card.
static void api_restore() {
    Bytes file;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool there = load(web->arg("from") == "previous" ? BEFORE : NOW, file);
    xSemaphoreGive(lock);
    answer(there && ss_games(file.data, file.size) >= 0 ? commit({RESTORE, 0, 0, "", file.data, file.size}) : Said{409, "no-copy", 0, 0});
    free(file.data);
}

// GET /api/drive: the state. POST do=connect|disconnect|sync|restore (with id=<a file listed in the state>).
static void api_drive() {
    String what = web->arg("do");
    if (what == "connect") drive_connect();
    else if (what == "disconnect") drive_disconnect();
    else if (what == "sync") drive_sync();
    else if (what == "restore") drive_restore(web->arg("id"));
    web->send(200, "application/json", drive_json());
}

// ---------------------------------------------------------------- for drive.cpp

String saves_md5() {
    Preferences prefs;
    prefs.begin("saves", true);
    return LittleFS.exists(NOW) ? prefs.getString("md5") : String();
}

bool saves_copy(uint8_t *&data, size_t &size) {
    Bytes file;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool there = load(NOW, file);
    xSemaphoreGive(lock);
    if (!there) free(file.data);
    data = there ? file.data : nullptr;
    size = file.size;
    return there;
}

String saves_restore(const uint8_t *file, size_t size) {
    return told(ss_games(file, size) >= 0 ? commit({RESTORE, 0, 0, "", file, size}) : Said{400, "not-bup", 0, 0});
}

void saves_begin(WebServer &server) {
    web = &server;
    lock = xSemaphoreCreateMutex();
    memory = (uint8_t *)ps_malloc(SS_AREA);
    listed = (SsSave *)ps_malloc(SS_BLOCKS * sizeof(SsSave));
    if (!memory || !listed) return logf("saves: no PSRAM, the page's saves are off");
    web->on("/api/saves", HTTP_GET, api_list);
    web->on("/api/saves/bup", HTTP_GET, api_bup);
    web->on("/api/saves/upload", HTTP_POST, api_upload, upload_piece);
    web->on("/api/saves/delete", HTTP_POST, api_delete);
    web->on("/api/saves/restore", HTTP_POST, api_restore);
    web->on("/api/drive", HTTP_ANY, api_drive);
    drive_begin();
}
