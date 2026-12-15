// The SAROO's SD card for the page: folders, files in and out, and /SAROO/saroocfg.txt.
// Everything goes through the monitor (cart.h) a command at a time, so nothing here holds a file in memory:
// a download is read from the card in pieces, an upload goes from the socket to the card as it arrives.
#include <LittleFS.h>
#include <uri/UriGlob.h>

#include "card_path.h"
#include "cart.h"
#include "esp_rom_crc.h"
#include "files.h"
#include "games_list.h"
#include "json.h"

static WebServer *web;
static const char NOT_NOW[] = "the card can only be reached in the SAROO's menu, with no game running";
static const char TAKEN[] = "the SAROO is busy, try again";
static const char CONFIG[] = "/SAROO/saroocfg.txt";
// The SAROO reads its configuration into 32 KB of its memory (parse_config: 0x24002000, the next thing is at
// 0x2400a000) without looking at the size.
static const uint32_t CONFIG_MAX = 30000;
static const uint32_t READ_BACK = 1 << 20;  // an upload up to this size is read again and compared
static uint8_t piece[16384];                // one read of a download. The handlers run one at a time, in loop()

static void refuse(int code, const String &why) { web->send(code, "text/plain", why); }

// What every request about a path goes through first. False: the refusal has been sent.
static bool allowed(const String &path, bool writing) {
    if (!card_path_ok(path.c_str())) return refuse(400, "not a path of the card"), false;
    if (writing && card_path_protected(path.c_str())) return refuse(403, "the SAROO needs this one as it is"), false;
    if (!cart_files_ok()) return refuse(409, NOT_NOW), false;
    return true;
}

// One file command and how it ended (card_path.h: monitor_err).
static int command(const String &line, String *answer = nullptr) {
    String out;
    if (!cart_take(5000)) return -3;
    bool ok = cart_cmd(line, &out, 10000);
    cart_give();
    if (answer) *answer = out;
    return ok ? monitor_err(out.c_str()) : -3;
}

static void reply(int err) {
    if (err == 0) web->send(200, "text/plain", "ok");
    else if (err == -3) refuse(503, TAKEN);
    else if (err == -2) refuse(501, "the SAROO's module does not have this command yet");
    else if (err == 4 || err == 5) refuse(404, "not on the card");
    else if (err == 7) refuse(400, "refused by the card: a folder that is not empty, or a read-only file");
    else if (err == 8) refuse(400, "already there");
    else refuse(500, "the card answered error " + String(err));
}

// ---------------------------------------------------------------- folders

static void api_ls() {
    String dir = web->arg("dir"), listing;
    if (!allowed(dir, false)) return;
    int err = command("ls " + dir, &listing);
    if (err != -1) return reply(err ? err : 5);  // a listing has no "err" line
    web->setContentLength(CONTENT_LENGTH_UNKNOWN);
    web->send(200, "application/json", "");
    String out = "{\"dir\":" + json(dir) + ",\"entries\":[";
    const char *at = listing.c_str(), *name;
    bool is_dir, first = true;
    uint32_t size;
    for (size_t n; ls_entry(at, is_dir, size, name, n); first = false) {
        out += String(first ? "" : ",") + "{\"name\":" + json(String(name, n)) + ",\"dir\":" + json(is_dir) + ",\"size\":" + String(size) + "}";
        if (out.length() > 1000) web->sendContent(out), out = "";
    }
    web->sendContent(out + "]}");
    web->sendContent("");
}

// ---------------------------------------------------------------- files

// Is this file on the card, and how long is it? 0 yes, otherwise how to reply. From its folder's listing: the
// monitor has no other way to say.
static int find(const String &path, uint32_t &size) {
    int slash = path.lastIndexOf('/');
    String listing, wanted = path.substring(slash + 1);
    int err = command("ls " + path.substring(0, slash), &listing);
    if (err != -1) return err ? err : 5;
    const char *at = listing.c_str(), *name;
    bool dir;
    for (size_t n; ls_entry(at, dir, size, name, n);)
        if (!dir && n == wanted.length() && !strncasecmp(name, wanted.c_str(), n)) return 0;
    return 4;
}

// The answer needs the length up front, and then the file is read a piece at a time with the monitor lent to the
// others in between.
// ponytail: fread opens the file and seeks every time, which on FAT32 slows down towards the end of a big file;
// one fget is the upgrade once the monitor can be told to stop half way.
static void card_get(const String &path) {
    uint32_t size, done = 0;
    int err = find(path, size);
    if (err) return reply(err);
    web->setContentLength(size);
    web->sendHeader("Content-Disposition", "attachment");
    web->send(200, "application/octet-stream", "");
    NetworkClient &to = web->client();
    while (done < size && to.connected() && cart_files_ok()) {
        uint32_t k = min(size - done, (uint32_t)sizeof piece);
        if (!cart_take(5000)) break;
        bool ok = cart_fread(path, done, piece, k);
        cart_give();
        if (!ok || to.write(piece, k) != k) break;
        done += k;
    }
    if (done < size) to.stop();  // cut short: the browser sees a download that failed, not one that waits
}

struct Body {
    NetworkClient *from;
    uint32_t crc;
};

// For cart_store: the next bytes of the request's body. The monitor gives up after 3 s without any.
static bool body_piece(uint8_t *dst, uint32_t n, void *ctx) {
    Body *body = (Body *)ctx;
    uint8_t *start = dst;
    for (uint32_t left = n, since = millis(); left;) {
        int k = body->from->read(dst, left);
        if (k > 0) dst += k, left -= k, since = millis();
        else if (!body->from->connected() || millis() - since > 2500) return false;
        else delay(1);
    }
    body->crc = esp_rom_crc32_le(body->crc, start, n);
    return true;
}

static bool crc_piece(const uint8_t *data, uint32_t n, void *ctx) {
    *(uint32_t *)ctx = esp_rom_crc32_le(*(uint32_t *)ctx, data, n);
    return true;
}

// Write a file from source and make sure of it. What the monitor says is the CRC of the bytes it received and
// FatFs's word that they were written; up to READ_BACK the file is also read again. A write that did not end
// well leaves no file: the monitor truncates when it opens, and a piece of a picture or of a game is worse than
// none. Between take and give.
static bool store(const String &path, uint32_t length, bool (*source)(uint8_t *, uint32_t, void *), void *ctx, uint32_t &crc) {
    uint32_t back = 0, bytes = 0;
    bool ok = cart_store(path, length, source, ctx);
    if (ok && length <= READ_BACK) ok = cart_file(path, crc_piece, &back, bytes) && bytes == length && back == crc;
    if (!ok) {
        cart_cmd("", nullptr, 5000);  // wherever the monitor was left (waiting for bytes: 3 s), back to a prompt
        cart_cmd("frm " + path, nullptr, 10000);
    }
    return ok;
}

// The answer to a PUT, decided while its body was being taken (card_body) and sent when the server gets to
// card_done.
static int put_code;
static const char *put_why;

// The web server would read a body into memory, or hand it over in pieces it has already read; cart_store wants
// to ask for the bytes itself. So the body is taken here, straight from the socket, when the server announces it
// (RAW_START), and the server is told there is nothing left to read.
static void card_body() {
    HTTPRaw &raw = web->raw();
    if (web->method() != HTTP_PUT || raw.status != RAW_START) return;
    String path = WebServer::urlDecode(web->uri().substring(5));
    uint32_t length = web->clientContentLength();
    Body body = {&web->client(), 0};
    put_code = 200, put_why = "ok";
    if (!card_path_ok(path.c_str())) put_code = 400, put_why = "not a path of the card";
    else if (card_path_protected(path.c_str())) put_code = 403, put_why = "the SAROO needs this one as it is";
    else if (!cart_files_ok()) put_code = 409, put_why = NOT_NOW;
    else if (!cart_take(5000)) put_code = 503, put_why = TAKEN;
    else {
        if (!store(path, length, body_piece, &body, body.crc)) put_code = 500, put_why = "the upload did not arrive whole; nothing was left on the card";
        cart_give();
        logf("files: %s %s, %u bytes", put_code == 200 ? "wrote" : "could not write", path.c_str(), (unsigned)length);
    }
    // A refusal sent with the body unread reaches the browser as a broken connection: read a short one to its end.
    for (uint32_t left = put_code == 200 || length > 300000 ? 0 : length, since = millis(); left && millis() - since < 3000;) {
        int k = body.from->read(piece, min(left, (uint32_t)sizeof piece));
        if (k > 0) left -= k, since = millis();
        else delay(1);
    }
    raw.totalSize = length;
}

static void card_done() {
    String path = WebServer::urlDecode(web->uri().substring(5));
    if (web->method() == HTTP_PUT) return refuse(put_code, put_why);
    if (web->method() == HTTP_GET) {
        if (allowed(path, false)) card_get(path);
    } else if (web->method() == HTTP_DELETE) {
        if (allowed(path, true)) reply(command("frm " + path));
    } else refuse(405, "GET, PUT or DELETE");
}

// ---------------------------------------------------------------- the SAROO's configuration

struct Text {
    const String *text;
    uint32_t at;
    bool same;
};

static bool text_piece(uint8_t *dst, uint32_t n, void *ctx) {
    Text *t = (Text *)ctx;
    memcpy(dst, t->text->c_str() + t->at, n);
    t->at += n;
    return true;
}

static bool text_compare(const uint8_t *data, uint32_t n, void *ctx) {
    Text *t = (Text *)ctx;
    t->same = t->same && t->at + n <= t->text->length() && !memcmp(data, t->text->c_str() + t->at, n);
    t->at += n;
    return true;
}

static bool text_keep(const uint8_t *data, uint32_t n, void *ctx) {
    String *text = (String *)ctx;
    if (text->length() + n <= CONFIG_MAX + 1) text->concat((const char *)data, n);  // one over: seen as too long
    return true;
}

static bool file_write(const uint8_t *data, uint32_t n, void *ctx) { return ((File *)ctx)->write(data, n) == n; }
static bool file_read(uint8_t *dst, uint32_t n, void *ctx) { return ((File *)ctx)->read(dst, n) == (int)n; }

// The copy on the Link, for when the card cannot be reached. Written only when it changes (flash wears).
static void remember(const String &text) {
    File had = LittleFS.open("/cfg/saroocfg.txt", "r");
    if (had && had.size() == text.length() && had.readString() == text) return;
    had.close();
    File out = LittleFS.open("/cfg/saroocfg.txt", "w");
    out.print(text);
}

static void config_get() {
    if (cart_files_ok() && cart_take(5000)) {
        String text;
        uint32_t bytes = 0;
        bool ok = cart_file(CONFIG, text_keep, &text, bytes);
        cart_give();
        if (!ok) return reply(find(CONFIG, bytes) == 4 ? 4 : 99);  // 404: the card has none, and the page offers to start one
        if (bytes > CONFIG_MAX) return refuse(500, "saroocfg.txt is too long for the SAROO");
        remember(text);
        web->sendHeader("X-From", "card");
        return web->send(200, "application/octet-stream", text);
    }
    File copy = LittleFS.open("/cfg/saroocfg.txt", "r");
    if (!copy) return refuse(409, NOT_NOW);
    web->sendHeader("X-From", "link");
    web->streamFile(copy, "application/octet-stream");
}

// Write and read back, between take and give.
static bool config_write(const String &text) {
    Text out = {&text, 0, true}, back = {&text, 0, true};
    uint32_t bytes = 0;
    return cart_store(CONFIG, text.length(), text_piece, &out) && cart_file(CONFIG, text_compare, &back, bytes) && back.same && bytes == text.length();
}

// The SAROO reads this file at power on and at every game start (and closes it), and a short one (a write that died) would undo
// every game's fix in it: the file as it is goes to the Link's flash first, the new one is read back, and when
// that fails the old one is written again.
static void config_put() {
    String text = web->arg("plain");
    if (!text.length() || text.length() > CONFIG_MAX) return refuse(400, "empty, or over " + String(CONFIG_MAX) + " bytes: the SAROO would not read it whole");
    if (!cart_files_ok()) return refuse(409, NOT_NOW);
    if (!cart_take(5000)) return refuse(503, TAKEN);
    uint32_t bytes = 0;
    File keep = LittleFS.open("/cfg/reading", "w");
    bool had = keep && cart_file(CONFIG, file_write, &keep, bytes);
    keep.close();  // size() of a file still open for writing reads 0 on LittleFS: count only after it is closed
    File kept = LittleFS.open("/cfg/reading", "r");
    had = had && kept && kept.size() == bytes;
    kept.close();
    if (!had && !web->hasArg("new")) {  // new: the page saw that the card has none
        cart_give();
        return refuse(500, "could not read the file as it is now, so nothing was written");
    }
    LittleFS.remove(had ? "/cfg/previous.txt" : "/cfg/reading");
    if (had) LittleFS.rename("/cfg/reading", "/cfg/previous.txt");
    bool ok = config_write(text), restored = false;
    if (!ok && had) {
        File old = LittleFS.open("/cfg/previous.txt", "r");
        cart_cmd("", nullptr, 5000);  // wherever the monitor was left, back to a prompt
        restored = cart_store(CONFIG, old.size(), file_read, &old);
    }
    cart_give();
    logf("files: saroocfg.txt %s", ok ? "written and read back" : restored ? "not written, the one before put back" : "NOT written, and the one before not put back");
    if (ok) return remember(text), web->send(200, "text/plain", "ok");
    refuse(500, restored ? "the card did not take it; the file from before was put back" : "the card did not take it and the file from before could not be put back: it is kept on the Link (/cfg/previous.txt)");
}

// The [global] section of saroocfg.txt: where it starts (the line after "[global]") and ends (the next "[").
// The SAROO reads nothing before it (parse_config, saturn_utils.c: the first section has to be global).
static bool global_section(const String &text, int &from, int &to) {
    int at = text.startsWith("[global]") ? 0 : text.indexOf("\n[global]");
    if (at < 0) return false;
    from = text.indexOf('\n', at + (at ? 1 : 0));
    from = from < 0 ? text.length() : from + 1;
    to = text.indexOf("\n[", from - 1);
    to = to < 0 ? text.length() : to + 1;
    return true;
}

// Where a key's line starts inside [global], or -1.
static int global_key(const String &text, const char *key) {
    int from, to;
    size_t k = strlen(key);
    if (!global_section(text, from, to)) return -1;
    for (int i = from; i < to;) {
        char next = text.length() > i + k ? text[i + k] : 0;
        if (text.startsWith(key, i) && (next == ' ' || next == '\t' || next == '=')) return i;
        int nl = text.indexOf('\n', i);
        if (nl < 0) break;
        i = nl + 1;
    }
    return -1;
}

bool config_set(const char *key, const String &value, bool keep) {
    if (!cart_files_ok() || !cart_take(5000)) return false;
    String text;
    uint32_t bytes = 0;
    bool ok = cart_file(CONFIG, text_keep, &text, bytes) && bytes <= CONFIG_MAX;
    if (!ok) {  // no file at all (not an error reading one): one is made
        String listing;
        ok = cart_cmd("ls /SAROO", &listing, 3000) && listing.length() && listing.indexOf(" saroocfg.txt\r") < 0 && listing.indexOf(" SAROOCFG.TXT\r") < 0, text = "";
    }
    if (ok) {
        String was = text, eol = text.indexOf("\r\n") >= 0 ? "\r\n" : "\n", line = String(key) + " = " + value;
        int at = global_key(text, key), from, to;
        if (at >= 0 && keep) {
        } else if (at >= 0) {
            int end = text.indexOf('\n', at);
            if (end < 0) end = text.length();
            if (end > at && text[end - 1] == '\r') end--;
            text = text.substring(0, at) + line + text.substring(end);
        } else if (global_section(text, from, to)) {
            String head = text.substring(0, from);
            text = head + (head.endsWith("\n") ? "" : eol) + line + eol + text.substring(from);
        } else text = "[global]" + eol + line + eol + text;
        if (text != was) {
            ok = config_write(text);
            if (!ok && was.length()) config_write(was);  // a short file would lose every game's fix in it
        }
        if (ok) remember(text);
    }
    cart_give();
    return ok;
}

int config_value(const char *key, int fallback) {
    if (!cart_files_ok() || !cart_take(5000)) return fallback;
    String text;
    uint32_t bytes = 0;
    bool ok = cart_file(CONFIG, text_keep, &text, bytes);
    cart_give();
    if (!ok) return fallback;
    remember(text);
    int at = global_key(text, key), eq = at < 0 ? -1 : text.indexOf('=', at), nl = at < 0 ? -1 : text.indexOf('\n', at);
    return eq > 0 && (nl < 0 || eq < nl) ? text.substring(eq + 1, nl < 0 ? text.length() : nl).toInt() : fallback;
}

// A game's id as the SAROO compares them (gameid_split, saturn_utils.c): the part up to the first blank, and
// the version after the blanks; the two joined when together they make the 16 characters.
static String gid_id(String id, String &ver) {
    id.trim();
    int blank = id.indexOf(' ');
    ver = "";
    if (blank < 0) return id;
    ver = id.substring(blank);
    ver.trim();
    if (ver.indexOf(' ') >= 0) ver = ver.substring(0, ver.indexOf(' '));
    String head = id.substring(0, blank);
    if (head.length() + ver.length() != 16) return head;
    head += ver;
    ver = "";
    return head;
}
static bool gid_match(const String &a, const String &b) {
    String va, vb;
    return gid_id(a, va) == gid_id(b, vb) && va == vb;
}

// The lines of the game's section ([<its id>]) that start with prefix: [from, to) of the section's body, or -1.
static bool game_section(const String &text, const String &gid, int &from, int &to) {
    for (int at = 0; at < (int)text.length();) {
        int nl = text.indexOf('\n', at);
        String line = text.substring(at, nl < 0 ? text.length() : nl);
        line.trim();
        at = nl < 0 ? text.length() : nl + 1;
        if (!line.startsWith("[") || line.indexOf(']') < 0) continue;
        String name = line.substring(1, line.lastIndexOf(']'));
        if (name == "global" || !gid_match(name, gid)) continue;
        from = at;
        to = text.indexOf("\n[", from - 1);
        to = to < 0 ? text.length() : to + 1;
        return true;
    }
    return false;
}

String config_game(const String &gid) {
    String text, out;
    uint32_t bytes = 0;
    int from, to;
    if (!cart_files_ok() || !cart_take(5000)) return out;
    bool ok = cart_file(CONFIG, text_keep, &text, bytes);
    cart_give();
    if (ok && game_section(text, gid, from, to)) out = text.substring(from, to);
    return out;
}

bool config_game_set(const String &gid, const char *prefix, const String &line) {
    if (!cart_files_ok() || !cart_take(5000)) return false;
    String text;
    uint32_t bytes = 0;
    int from, to;
    bool ok = cart_file(CONFIG, text_keep, &text, bytes) && bytes <= CONFIG_MAX;
    if (ok) {
        String was = text, eol = text.indexOf("\r\n") >= 0 ? "\r\n" : "\n", body;
        if (!game_section(text, gid, from, to)) {
            if (!line.length()) return cart_give(), true;
            String trimmed = gid;
            trimmed.trim();
            text += (text.length() && !text.endsWith("\n") ? eol : "") + eol + "[" + trimmed + "]" + eol;
            from = to = text.length();
        }
        for (int at = from; at < to;) {  // the section without the prefix's lines
            int nl = text.indexOf('\n', at);
            int end = nl < 0 || nl >= to ? to : nl + 1;
            if (!text.substring(at, end).startsWith(prefix)) body += text.substring(at, end);
            at = end;
        }
        if (line.length()) body = line + eol + body;
        text = text.substring(0, from) + body + text.substring(to);
        if (text != was) {
            ok = config_write(text);
            if (!ok) config_write(was);
        }
        if (ok) remember(text);
    }
    cart_give();
    return ok;
}

int card_rmdir(const String &dir) {
    String listing;
    int err = command("ls " + dir, &listing);
    if (err != -1) return err ? err : 5;
    const char *at = listing.c_str(), *name;
    bool is_dir;
    uint32_t size;
    for (size_t n; ls_entry(at, is_dir, size, name, n);) {
        String one = dir + "/" + String(name, n);
        if ((err = is_dir ? card_rmdir(one) : command("frm " + one))) return err;
    }
    return command("frm " + dir);
}

struct Held {
    uint8_t *data;
    uint32_t n, at;
};
static bool held_keep(const uint8_t *data, uint32_t n, void *ctx) {
    Held *h = (Held *)ctx;
    if (h->at + n > h->n) return false;
    memcpy(h->data + h->at, data, n);
    h->at += n;
    return true;
}
static bool held_give(uint8_t *dst, uint32_t n, void *ctx) {
    Held *h = (Held *)ctx;
    memcpy(dst, h->data + h->at, n);
    h->at += n;
    return true;
}

int card_replace(const String &path, const uint8_t *data, uint32_t size) {
    String fresh = path + ".new", old = path + ".old";
    Held h = {(uint8_t *)data, size, 0};
    uint32_t crc = esp_rom_crc32_le(0, data, size);
    if (!cart_take(5000)) return -3;
    bool ok = store(fresh, size, held_give, &h, crc);
    cart_give();
    if (!ok) return -5;
    command("frm " + old);  // one left by an earlier try
    int err = card_move(path, old);
    if (err) return command("frm " + fresh), err;
    if ((err = card_move(fresh, path))) return card_move(old, path), err;
    command("frm " + old);
    return 0;
}

// ponytail: the SAROO's own FatFs has no f_rename; a module with "mv" does it in place, an older one gets a copy
// through PSRAM (up to 4 MB) and the old file removed once the new one reads back the same.
int card_move(const String &from, const String &to) {
    uint32_t size = 0;
    int err = command("mv " + from + "|" + to);
    if (err != -2) return err;
    if ((err = find(from, size))) return err;
    if (size > (4u << 20)) return -4;
    Held h = {(uint8_t *)heap_caps_malloc(size ? size : 1, MALLOC_CAP_SPIRAM), size, 0};
    if (!h.data) return -4;
    uint32_t crc, bytes = 0, back = 0;
    if (!cart_take(5000)) return free(h.data), -3;
    bool ok = cart_file(from, held_keep, &h, bytes) && bytes == size;
    crc = esp_rom_crc32_le(0, h.data, size);
    h.at = 0;
    ok = ok && cart_store(to, size, held_give, &h) && cart_file(to, crc_piece, &back, bytes) && bytes == size && back == crc;
    if (ok) ok = cart_cmd("frm " + from, nullptr, 10000);
    else cart_cmd("", nullptr, 5000), cart_cmd("frm " + to, nullptr, 10000);
    cart_give();
    free(h.data);
    logf("files: %s moved to %s by a copy: %s", from.c_str(), to.c_str(), ok ? "ok" : "FAILED");
    return ok ? 0 : 99;
}

void files_begin(WebServer &server) {
    web = &server;
    LittleFS.mkdir("/cfg");
    server.on("/api/ls", HTTP_GET, api_ls);
    server.on(UriGlob("/card/*"), HTTP_ANY, card_done, card_body);
    server.on("/api/config", HTTP_GET, config_get);
    server.on("/api/config", HTTP_PUT, config_put);
    // POST /api/mkdir?dir=/SAROO/ISO/<a new game>: a folder (the module's mkdir; 501 with an older module)
    server.on("/api/mkdir", HTTP_POST, [] {
        String dir = web->arg("dir");
        if (dir.indexOf('|') < 0 && allowed(dir, true)) reply(command("mkdir " + dir));
    });
    server.on("/api/rescan", HTTP_POST, [] {
        games_scan();
        web->send(200, "text/plain", "ok");
    });
    server.serveStatic("/cfg/", LittleFS, "/cfg/");
}
