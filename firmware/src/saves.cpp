// The saves on the page: what is inside the card's save file, a save out as a .BUP, somebody else's .BUP in,
// a save deleted, a whole copy back onto the card. The formats are in saves_format.h.
//
// Reading is done on the Link's own copy of the file (/saves/SS_SAVE.BIN, taken by main.cpp when a game starts).
// Writing is the delicate part, because the SAROO is using that file while we change it (docs/RE.md, "Saves"):
//   - it keeps the file open from power-on to power-off, and the only way in we have is the monitor's fput,
//     which empties the file and writes all of it again. The file must come back with the same length, so that
//     it lands on the same clusters and the SAROO's open handle still describes it: an edit never adds or removes
//     a game's area. A game with no area yet has to be started once on the console first.
//   - the running game's area lives in the cartridge's memory and goes back over the file's, whole, every time the
//     game saves: an edit there would be undone without a word. That area is refused, and what is written for it
//     is what the console has in memory, so that nothing the game saved is ever taken back.
//   - a game may save while the card is being written. The memory is looked at again afterwards; if it moved, the
//     card is written once more with the newer area.
// Every write: the card's file as it is now -> kept here as the current copy (the one before becomes "previous")
// -> changed in memory -> fput -> read back and compared -> kept as the current copy.
// After any of this the console should be switched off and on before playing on (the page says so): that is when
// the SAROO opens the file anew.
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
static const uint32_t SAVINFO = 0x610A4000;  // the running game's area in the cartridge's memory (the Saturn's 0x020A4000)
// ponytail: a file of up to 4 MiB, the index and 63 games, held whole in PSRAM. A card that has seen more games
// than that is refused; then work on one area at a time (and the Link's flash, which keeps two copies, needs a look too).
static const size_t ROOM = 64 * SS_AREA;

static WebServer *web;
static SemaphoreHandle_t lock;  // one request at a time: the copies on the Link's flash and the buffers below
static uint8_t *memory;         // twice SS_AREA: the running game's area before a write and after it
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

static bool same(const uint8_t *chunk, uint32_t n, void *ctx) {
    Cursor *with = (Cursor *)ctx;
    bool ok = with->at + n <= with->size && !memcmp(chunk, with->data + with->at, n);
    with->at += n;
    return ok;
}

// The whole file onto the card and read back. Twice at most: after a transfer that died the monitor may still be
// waiting for the file's bytes (it gives up after 3 s of silence), so it is brought back to its prompt first.
static bool put_card(const uint8_t *data, size_t n) {
    for (int attempt = 0; attempt < 2; attempt++) {
        Cursor out = {data, 0, n}, back = {data, 0, n};
        uint32_t bytes = 0;
        if (cart_store(CARD, n, feed, &out) && cart_file(CARD, same, &back, bytes) && bytes == n) return true;
        logf("saves: the card did not take the file (attempt %d)", attempt + 1);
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

// The change, made on the file as the card has it. held: the areas that may not be touched.
static Said apply(const Change &change, uint8_t *card, size_t size, const bool *held) {
    if (change.kind == RESTORE) {
        int left, n = ss_restore(card, size, change.file, change.size, held, left);
        return {n ? 200 : 409, n ? "restored" : "nothing", n, left};
    }
    if (change.slot < 1 || change.slot > ss_games(card, size)) return {409, "no-area", 0, 0};
    if (held[change.slot]) return {409, "running", 0, 0};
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

// With the monitor taken: read the card, change, write, check. card is the caller's to free.
static Said work(const Change &change, Bytes &card) {
    uint32_t bytes;
    if (!cart_file(CARD, grow, &card, bytes)) return cart_cmd("", nullptr, 3000), Said{500, "read-failed", 0, 0};
    if (!ss_intact(card.data, card.size)) {
        // Cut short by a write that died, or not a save file at all: nothing to edit and nothing worth keeping. A
        // whole copy is the cure, and it goes as it is.
        if (change.kind != RESTORE || !ss_intact(change.file, change.size)) return {409, "card-damaged", 0, 0};
        if (!put_card(change.file, change.size)) return {500, "write-failed", 0, 0};
        keep(change.file, change.size);
        return {200, "replaced", ss_games(change.file, change.size), 0};
    }
    keep(card.data, card.size);
    if (!cart_read(SAVINFO, memory, SS_AREA)) return {500, "read-failed", 0, 0};
    int games = ss_games(card.data, card.size), running = ss_running(card.data, card.size, memory, SS_AREA);
    bool known = ss_formatted(memory);
    if (known && !running) return {409, "unsettled", 0, 0};  // the console holds saves that are no area of the file: a save on its way, most likely
    // No formatted area in memory: the running game has not asked for its saves yet, and when it does the SAROO
    // formats the area in memory and writes it out. Which game that is cannot be told, but its area in the file is
    // still unformatted too, so those are the ones to leave alone.
    static bool held[ROOM / SS_AREA];
    for (int slot = 1; slot <= games; slot++) held[slot] = known ? slot == running : !ss_formatted(card.data + slot * SS_AREA);
    if (running) memcpy(card.data + running * SS_AREA, memory, SS_AREA);
    Said said = apply(change, card.data, card.size, held);
    if (said.status != 200) return said;
    for (int pass = 0;; pass++) {
        if (!put_card(card.data, card.size)) return {500, "write-failed", 0, 0};
        uint8_t *after = memory + SS_AREA;
        if (!cart_read(SAVINFO, after, SS_AREA) || !memcmp(memory, after, SS_AREA)) break;
        // The game saved meanwhile. Its newer area goes out once; a game that keeps at it is told to the owner.
        if (pass || !running) {
            said.why = "saved-meanwhile";
            break;
        }
        memcpy(memory, after, SS_AREA);
        memcpy(card.data + running * SS_AREA, after, SS_AREA);
    }
    keep(card.data, card.size);
    return said;
}

static Said commit(const Change &change) {
    if (!cart_files_ok()) return {409, "no-game", 0, 0};
    if (!xSemaphoreTake(lock, pdMS_TO_TICKS(500))) return {409, "busy", 0, 0};
    Said said = {409, "busy", 0, 0};
    Bytes card = {};
    if (cart_take(5000)) {
        said = work(change, card);
        cart_give();
    }
    free(card.data);
    xSemaphoreGive(lock);
    logf("saves: %s (%d)", said.why, said.status);
    return said;
}

// ---------------------------------------------------------------- the page

// {"files":bool,"previous":bool,"running":slot or 0,"games":[{"slot","id","state":"ok|empty|damaged","free",
//  "saves":[{"block","name","comment","language","date","size","blocks"}]}]}, from the Link's current copy.
static void api_list() {
    uint8_t head[SS_BLOCK] = {};
    if (cart_files_ok() && cart_take(300)) {
        if (!cart_read(SAVINFO, head, sizeof head)) memset(head, 0, sizeof head);
        cart_give();
    }
    Bytes file;
    xSemaphoreTake(lock, portMAX_DELAY);
    bool previous = LittleFS.exists(BEFORE), there = load(NOW, file);
    String out = String("{\"files\":") + json((bool)cart_files_ok()) + ",\"previous\":" + json(previous) + ",\"running\":" +
                 (there ? ss_running(file.data, file.size, head, sizeof head) : 0) + ",\"games\":[";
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

static void api_delete() { answer(commit({ERASE, (int)web->arg("slot").toInt(), (uint32_t)web->arg("block").toInt(), web->arg("name"), nullptr, 0})); }

// POST /api/saves/restore?from=current|previous : one of the Link's two copies back onto the card.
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
    memory = (uint8_t *)ps_malloc(2 * SS_AREA);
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
