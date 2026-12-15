// The SAROO Link's menu on the Saturn (menu/ in this repo) and the Link: a mailbox in the cartridge's SDRAM
// (menu/src/link_mail.h), looked at four times a second through the SAROO's monitor while the menu runs. In go
// the Link's state for the menu's screens (network, RetroAchievements, the QR codes, which games have
// achievements), out come the requests typed on the TV (Wi-Fi, RetroAchievements login, the card's saves), and a
// game asked for on the web page goes in to be started.
#include "menu_link.h"
#include <Preferences.h>
#include <WiFi.h>
#include <algorithm>
#include <time.h>
#include <vector>
#include "card_path.h"
#include "cart.h"
#include "drive.h"
#include "files.h"
#include "fwupdate.h"
#include "games.h"
#include "games_list.h"
#include "qrcode.h"
#include "ra.h"
#include "saves.h"
#include "saves_format.h"
#include "../../menu/src/link_mail.h"
#include "menu_tr.h"

static volatile bool there, alive;
static const uint32_t IMGINFO = 0x61080000, IMGINFO_BYTES = 0x8000;
#define OFF(f) MAIL_OFF(f)

static bool rd(uint32_t off, void *dst, uint32_t n) {
    if (!cart_take(2000)) return false;
    bool ok = cart_read(MAIL_MCU + off, (uint8_t *)dst, n);
    cart_give();
    return ok;
}

static bool wr(uint32_t off, const void *src, uint32_t n) {
    if (!cart_take(2000)) return false;
    bool ok = cart_write(MAIL_MCU + off, (const uint8_t *)src, n);
    cart_give();
    return ok;
}

static bool wr32(uint32_t off, uint32_t v) {
    uint8_t b[4];
    put32(b, v);
    return wr(off, b, 4);
}

// A text for the TV, in the SAROO's language there: Portuguese and English as written here, the other twelve from
// menu_tr.h (menu/tr/build.py), the tables the menu itself looks its texts up in (menu/ui/ui.c: ui_tr).
static uint32_t tv_lang = 1;
static const char *T(const char *en, const char *pt) {
    if (tv_lang == 2) return pt;
    const uint8_t *t = tv_lang < 14 ? menu_tr[tv_lang] : nullptr;
    if (!t) return en;
    uint32_t h = 2166136261u;
    for (const char *p = en; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    h *= 16777619u;
    for (const char *p = pt; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    for (int lo = 0, hi = (int)be32(t + 8) - 1; lo <= hi;) {
        int mid = (lo + hi) / 2;
        uint32_t at = be32(t + 12 + mid * 8);
        if (at == h) return (const char *)t + be32(t + 16 + mid * 8);
        if (at < h) lo = mid + 1;
        else hi = mid - 1;
    }
    return en;
}

static String with(const char *text, ...) {
    char out[sizeof(mail::ack_text)];
    va_list args;
    va_start(args, text);
    vsnprintf(out, sizeof out, text, args);
    va_end(args);
    return out;
}

// The menu's texts in the language the TV is in (lang, written by the menu): the whole table, its language last,
// so the menu never reads half of one.
static void put_tr(uint32_t lang, bool force) {
    static uint32_t sent = ~0u;
    if (force) sent = ~0u;
    if (lang == sent || lang >= 14 || !menu_tr[lang]) return;
    std::vector<uint8_t> t(menu_tr[lang], menu_tr[lang] + menu_tr_size[lang]);
    put32(&t[4], ~0u);
    if (wr(OFF(tr), t.data(), t.size()) && wr32(OFF(tr) + 4, lang)) sent = lang, logf("menu: its texts in language %lu sent", (unsigned long)lang);
}

// The Link's heartbeat: the menu takes it for gone when this stops moving for 10 s.
static void beat() {
    static uint32_t n;
    wr32(OFF(beat), ++n);
}

// Waits, still beating (the menu waits for the answer).
static void wait(uint32_t ms) {
    for (uint32_t t = millis(); millis() - t < ms; delay(250)) beat();
}

// ---------------------------------------------------------------- what the menu shows

static uint8_t qr_buf[sizeof(mail_qr)];

static void grab(esp_qrcode_handle_t q) {
    int n = esp_qrcode_get_size(q);
    if (n * n > MAIL_QR) n = 0;
    put32(qr_buf, n);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) qr_buf[4 + y * n + x] = esp_qrcode_get_module(q, x, y);
}

static bool put_qr(uint32_t off, const String &text) {
    memset(qr_buf, 0, sizeof qr_buf);
    esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
    cfg.display_func = grab;
    cfg.max_qrcode_version = 6;  // 41 modules: what the panel holds at 2 pixels each
    if (text.length()) esp_qrcode_generate(&cfg, text.c_str());
    uint32_t n = be32(qr_buf);
    return wr(off, qr_buf, 4 + n * n);
}

static void put_state(bool force) {
    static uint8_t last[0x9C];
    static String last_url = "-", last_user = "-";
    uint8_t s[0x9C] = {};
    auto at = [&](uint32_t off) { return s + off - OFF(flags); };
    RaState ra = ra_state();
    bool wifi = WiFi.status() == WL_CONNECTED, ap = WiFi.getMode() & WIFI_AP;
    int with = 0, total = 0;
    games_count(with, total);
    String ip = wifi ? WiFi.localIP().toString() : ap ? WiFi.softAPIP().toString() : "";
    put32(at(OFF(flags)), (wifi ? FLAG_WIFI : 0) | (ra.user.length() ? FLAG_RA : 0) | (ap ? FLAG_AP : 0));
    put32(at(OFF(rssi)), wifi ? (uint32_t)WiFi.RSSI() : 0);
    put32(at(OFF(ra_points)), ra.score);
    put32(at(OFF(ra_games)), with);
    put32(at(OFF(games_total)), total);
    strlcpy((char *)at(OFF(version)), LINK_VERSION, 16);
    strlcpy((char *)at(OFF(ssid)), wifi ? WiFi.SSID().c_str() : "", 36);
    strlcpy((char *)at(OFF(ip)), ip.c_str(), 16);
    strlcpy((char *)at(OFF(ra_user)), ra.user.c_str(), 32);
    struct tm t;
    if (link_time(t)) {
        auto bcd = [](int v) { return (uint8_t)((v / 10) << 4 | v % 10); };
        int year = t.tm_year + 1900;
        uint8_t now[8] = {bcd(year / 100), bcd(year % 100), (uint8_t)(t.tm_wday << 4 | (t.tm_mon + 1)), bcd(t.tm_mday), bcd(t.tm_hour), bcd(t.tm_min), bcd(t.tm_sec), 1};
        memcpy(at(OFF(now)), now, sizeof now);
        strftime((char *)at(OFF(clock)), 8, "%H:%M", &t);
    }
    UpdateView up = update_view();
    strlcpy((char *)at(OFF(latest)), up.latest.c_str(), 16);
    put32(at(OFF(update)), (up.automatic ? UPDATE_AUTO : 0) | (up.newer ? UPDATE_NEWER : 0));
    if (force || memcmp(s, last, sizeof s)) {
        if (wr(OFF(flags), s, sizeof s)) memcpy(last, s, sizeof s);
    }
    String url = ip.length() ? "http://" + ip + "/" : "";
    if (force || url != last_url) {
        if (put_qr(OFF(web), url)) last_url = url;
    }
    if (force || ra.user != last_user) {
        if (put_qr(OFF(profile), ra.user.length() ? "https://retroachievements.org/user/" + ra.user : "")) last_user = ra.user;
    }
}

// How many saves the Link's copy of the card's save file holds: what a copy in the Drive holds.
static uint32_t saves_count() {
    static String of = "-";
    static uint32_t n;
    String md5 = saves_md5();
    uint8_t *data;
    size_t size;
    if (md5 == of || !saves_copy(data, size)) return n;
    static SsSave got[64];
    n = 0;
    for (int g = 1, games = ss_games(data, size); g <= games; g++) n += min(ss_list(data + g * SS_AREA, got, 64), 64);
    free(data);
    of = md5;
    return n;
}

// Google Drive for its tab: the state, and the sign-in page as a QR while a code waits to be typed.
static void put_drive(bool force) {
    static mail_drive last;
    static String qr_shown = "-";
    mail_drive d = {};
    DriveView v = drive_view();
    put32((uint8_t *)&d.state, v.state);
    put32((uint8_t *)&d.copies, v.copies);
    put32((uint8_t *)&d.saves, saves_count());
    strlcpy(d.code, v.code.c_str(), sizeof d.code);
    strlcpy(d.account, v.account.c_str(), sizeof d.account);
    strlcpy(d.busy, v.busy.c_str(), sizeof d.busy);
    strlcpy(d.error, v.error.c_str(), sizeof d.error);
    if (v.last.length() >= 16)  // Google's "2026-12-14T15:04:05.000Z"; the Link keeps no time zone
        snprintf(d.last, sizeof d.last, "%s/%s %s UTC", v.last.substring(8, 10).c_str(), v.last.substring(5, 7).c_str(), v.last.substring(11, 16).c_str());
    if ((force || memcmp(&d, &last, sizeof d)) && wr(OFF(drive), &d, sizeof d)) last = d;
    // the page where the code is typed; once linked, the folder the copies are in
    String url = v.state == DRIVE_CODE ? "https://www.google.com/device" : v.folder.length() ? "https://drive.google.com/drive/folders/" + v.folder : "";
    if ((force || url != qr_shown) && put_qr(OFF(drive_qr), url)) qr_shown = url;
}

// The card's settings for the Settings tab: two numbers of saroocfg.txt, and whether the menu's music and picture
// are there, put aside (*.off: the SAROO does not look for those names) or missing.
static const char *const MUSIC[] = {"/SAROO/bgsound.pcm", "/SAROO/bgsound_r.pcm"}, *const PICTURE[] = {"/SAROO/mainmenu_bg.gif"};
static const char *const SET_NAMES[] = SET_KEYS;

static uint32_t aside(const char *const *files, int n, const String &listing) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) {
        String name = String(files[i]).substring(7);
        const char *at = listing.c_str(), *entry;
        bool dir;
        uint32_t size;
        for (size_t k; ls_entry(at, dir, size, entry, k);) {
            String e(entry, k);
            if (!dir && e.equalsIgnoreCase(name)) v = 1;
            if (!dir && e.equalsIgnoreCase(name + ".off") && !v) v = 2;
        }
    }
    return v;
}

static bool read_card(uint32_t v[SETS]) {
    String listing;
    if (!cart_files_ok() || !cart_take(5000)) return false;
    bool ok = cart_cmd("ls /SAROO", &listing, 3000);
    cart_give();
    if (!ok) return false;
    v[SET_SORT] = config_value("sort_mode", 0);
    v[SET_UPDATE] = config_value("auto_update", 0);
    v[SET_MUSIC] = aside(MUSIC, 2, listing);
    v[SET_BACKGROUND] = aside(PICTURE, 1, listing);
    v[SET_THEME] = config_value("link_theme", 0);
    return true;
}

static void put_card() {
    uint32_t got[SETS], v[1 + SETS];
    if (!there || !read_card(got)) return;
    put32((uint8_t *)&v[0], 1);
    for (int i = 0; i < SETS; i++) put32((uint8_t *)&v[1 + i], got[i]);
    wr(OFF(card_known), v, sizeof v);
}

// music, background: 1 back where the SAROO looks, 2 put aside. ok: it was done.
static String set_card(const char *key, int value, bool *done = nullptr) {
    int which = -1, err = 0;
    for (int i = 0; i < SETS; i++)
        if (!strcmp(key, SET_NAMES[i])) which = i;
    if (which == SET_SORT && value >= 0 && value <= 2) err = config_set("sort_mode", String(value)) ? 0 : 99;
    else if (which == SET_UPDATE && (value == 0 || value == 1)) err = config_set("auto_update", String(value)) ? 0 : 99;
    else if (which == SET_THEME && value >= 0 && value < 64) err = config_set("link_theme", String(value)) ? 0 : 99;
    else if ((which == SET_MUSIC || which == SET_BACKGROUND) && (value == 1 || value == 2)) {
        const char *const *files = which == SET_MUSIC ? MUSIC : PICTURE;
        String listing;
        if (!cart_take(5000)) return T("The SAROO is busy.", "O SAROO está ocupado.");
        cart_cmd("ls /SAROO", &listing, 3000);
        cart_give();
        for (int i = 0; i < (which == SET_MUSIC ? 2 : 1) && !err; i++) {
            const char *one[] = {files[i]};
            uint32_t now = aside(one, 1, listing);
            if (value == 2 && now == 1) err = card_move(files[i], String(files[i]) + ".off");
            if (value == 1 && now == 2) err = card_move(String(files[i]) + ".off", files[i]);
        }
    } else err = 400;
    logf("menu: %s = %d: %d", key, value, err);
    put_card();
    if (done) *done = !err;
    if (err == -4) return T("That file is too big to move this way.", "Arquivo grande demais pra mover assim.");
    if (err) return T("Could not change it.", "Não deu pra mudar.");
    if (which == SET_SORT || which == SET_UPDATE) return T("Saved. Counts from the next power-on.", "Salvo. Vale quando ligar de novo.");
    return T("Saved on the card.", "Salvo no cartão.");
}

// A game of the SAROO's list for its Options screen on the TV: what it is, its expansion memory, or gone.
static String game_request(const char *place, const char *what) {
    mail_game g = {};
    uint32_t index = atoi(place);
    uint8_t *info = (uint8_t *)ps_malloc(IMGINFO_BYTES);
    String folder, said;
    bool ok = info && cart_take(3000);
    if (ok) ok = cart_read(IMGINFO, info, IMGINFO_BYTES), cart_give();
    uint32_t count = ok ? info[0] | info[1] << 8 | info[2] << 16 | info[3] << 24 : 0;
    if (index < count && 8 + 4 * count <= IMGINFO_BYTES) {
        const uint8_t *p = info + 4 + 4 * index;
        uint32_t at = p[0] | p[1] << 8 | p[2] << 16 | p[3] << 24;
        if (at < IMGINFO_BYTES) folder = String((const char *)info + at).substring(0, 160);
        if (folder.indexOf('/') > 0) folder = folder.substring(0, folder.indexOf('/'));
    }
    free(info);
    // ponytail: the folder is taken from /SAROO/ISO; a card with categories (folders of folders) is not handled.
    if (!folder.length()) return T("That game was not found.", "Não achei esse jogo.");
    String dir = String(GAMES_DIR) + "/" + folder, gid;
    uint8_t header[512];
    if (cart_files_ok() && cart_take(5000)) {
        if (game_header(dir, header)) gid = String((const char *)header + 0x20, 16);
        cart_give();
    }
    String w = what;
    if (w.startsWith("exmem=") && gid.length()) {
        int n = w.substring(6).toInt();
        bool done = config_game_set(gid, "exmem_", n == 1 ? "exmem_1M" : n == 2 ? "exmem_4M" : "");
        said = done ? T("Saved. Counts when the game starts.", "Salvo. Vale quando o jogo abrir.") : T("Could not save it.", "Não deu pra salvar.");
    } else if (w.startsWith("exmem=")) {
        said = T("This disc has no id the SAROO reads.", "Esse disco não tem um id que o SAROO leia.");
    } else if (w == "cover=0") {
        bool done = !cover_of(folder, true);
        said = done ? T("Cover removed. Gone at the next power-on.", "Capa tirada. Some quando ligar de novo.") : T("Could not take the cover away.", "Não deu pra tirar a capa.");
    } else if (w == "remove") {
        int err = card_rmdir(dir);
        logf("menu: %s removed from the TV: %d", dir.c_str(), err);
        games_scan();
        said = err ? T("Could not remove all of it.", "Não deu pra apagar tudo.") : T("Removed. Off the list at the next power-on.", "Apagado. Sai da lista quando ligar de novo.");
        if (!err) folder = "";
    }
    String section = gid.length() ? config_game(gid) : "";
    put32((uint8_t *)&g.index, index);
    put32((uint8_t *)&g.known, 1);
    put32((uint8_t *)&g.cover, folder.length() && cover_of(folder, false) == 1);
    put32((uint8_t *)&g.exmem, section.indexOf("exmem_4M") >= 0 ? 2 : section.indexOf("exmem_1M") >= 0 ? 1 : 0);
    strlcpy(g.folder, folder.c_str(), sizeof g.folder);
    strlcpy(g.gid, gid.c_str(), sizeof g.gid);
    wr(OFF(game), &g, sizeof g);
    return said;
}

// Which games of the SAROO's list (IMGINFO: the category on the TV) have achievements: the folder of each.
static void put_games(bool force) {
    static uint8_t last[64];
    static int last_with = -1, last_total = -1;
    uint8_t head[64];
    int with = 0, total = 0;
    games_count(with, total);
    if (!cart_take(2000)) return;
    bool ok = cart_read(IMGINFO, head, sizeof head);
    cart_give();
    if (!ok || (!force && !memcmp(head, last, sizeof head) && with == last_with && total == last_total)) return;
    uint8_t *info = (uint8_t *)ps_malloc(IMGINFO_BYTES), *out = (uint8_t *)ps_malloc(MAIL_GAMES * 2);
    if (info && out && cart_take(3000)) {
        ok = cart_read(IMGINFO, info, IMGINFO_BYTES);
        cart_give();
        uint32_t count = ok ? info[0] | info[1] << 8 | info[2] << 16 | info[3] << 24 : 0;  // little-endian, the SAROO's
        if (count > MAIL_GAMES || 8 + 4 * count > IMGINFO_BYTES) count = 0;
        for (uint32_t i = 0; i < count; i++) {
            const uint8_t *p = info + 4 + 4 * i;
            uint32_t at = p[0] | p[1] << 8 | p[2] << 16 | p[3] << 24;
            String path = at < IMGINFO_BYTES ? String((const char *)info + at).substring(0, 160) : "";
            int slash = path.indexOf('/');
            int v = slash > 0 ? games_ra(path.substring(0, slash)) : 0;
            out[2 * i] = 0, out[2 * i + 1] = v;
        }
        if (ok && (!count || wr(OFF(games), out, 2 * count))) {
            memcpy(last, head, sizeof head);
            last_with = with, last_total = total;
        }
    }
    free(info);
    free(out);
}

// ---------------------------------------------------------------- the requests

static String scan_networks() {
    if (WiFi.getMode() == WIFI_AP) WiFi.mode(WIFI_AP_STA);
    WiFi.scanNetworks(true);
    int n;
    for (uint32_t t = millis(); (n = WiFi.scanComplete()) == WIFI_SCAN_RUNNING && millis() - t < 15000;) wait(250);
    if (n < 0) return T("The scan failed.", "A busca falhou.");
    std::vector<int> order;
    for (int i = 0; i < n; i++) order.push_back(i);
    std::sort(order.begin(), order.end(), [](int a, int b) { return WiFi.RSSI(a) > WiFi.RSSI(b); });
    uint8_t buf[4 + MAIL_NETS * sizeof(mail_net)] = {};
    std::vector<String> seen;
    uint32_t k = 0;
    for (int i : order) {
        String ssid = WiFi.SSID(i);
        if (!ssid.length() || std::find(seen.begin(), seen.end(), ssid) != seen.end()) continue;
        seen.push_back(ssid);
        if (k == MAIL_NETS) continue;
        mail_net *net = (mail_net *)(buf + 4 + k++ * sizeof(mail_net));
        strlcpy(net->ssid, ssid.c_str(), sizeof net->ssid);
        int rssi = WiFi.RSSI(i);
        net->level = rssi > -55 ? 4 : rssi > -65 ? 3 : rssi > -75 ? 2 : 1;
        net->lock = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    }
    WiFi.scanDelete();
    put32(buf, k);
    wr(OFF(nnets), buf, sizeof buf);
    return with(T("%d networks", "%d redes"), (int)seen.size());
}

// The saves the TV lists, as saves_erase wants them.
struct Shown {
    int slot;
    uint16_t block;
    char name[12];
};
static Shown shown_saves[MAIL_SAVES];

static String list_saves() {
    String note = link_copy_saves();
    std::vector<SsSave> all;
    std::vector<int> slots;
    uint8_t *data;
    size_t size;
    if (saves_copy(data, size)) {
        int games = ss_games(data, size);
        static SsSave got[64];
        for (int g = 1; g <= games; g++) {
            int n = ss_list(data + g * SS_AREA, got, 64);
            for (int i = 0; i < n && i < 64; i++) all.push_back(got[i]), slots.push_back(g);
        }
        free(data);
    }
    std::vector<size_t> order;
    for (size_t i = 0; i < all.size(); i++) order.push_back(i);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return all[a].date > all[b].date; });
    std::vector<SsSave> sorted;
    for (size_t i : order) sorted.push_back(all[i]);
    memset(shown_saves, 0, sizeof shown_saves);
    for (size_t i = 0; i < order.size() && i < MAIL_SAVES; i++)
        shown_saves[i] = {slots[order[i]], all[order[i]].block, {}}, memcpy(shown_saves[i].name, all[order[i]].name, 12);
    all = sorted;
    uint8_t buf[8 + MAIL_SAVES * sizeof(mail_save)] = {};
    uint32_t bytes = 0;
    for (size_t i = 0; i < all.size(); i++) {
        bytes += all[i].size;
        if (i >= MAIL_SAVES) continue;
        mail_save *s = (mail_save *)(buf + 8 + i * sizeof(mail_save));
        strlcpy(s->name, all[i].name, sizeof s->name);
        time_t t = 315532800 + (time_t)all[i].date * 60;  // minutes since 1980, the console's own clock
        struct tm tm;
        gmtime_r(&t, &tm);
        snprintf(s->when, sizeof s->when, "%02d/%02d %02d:%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
        put32((uint8_t *)&s->blocks, all[i].blocks);
    }
    put32(buf, all.size() < MAIL_SAVES ? all.size() : MAIL_SAVES);
    put32(buf + 4, bytes);
    wr(OFF(nsaves), buf, sizeof buf);
    logf("menu: saves for the TV: %s", note.c_str());
    if (note == "copy failed") return T("Could not read the saves.", "Não deu pra ler os saves.");
    return with(T("%d saves, copied to the Link", "%d saves, copiados pro Link"), (int)all.size());
}

static void answer(uint32_t seq, uint32_t result, const String &text) {
    char t[sizeof(mail::ack_text)] = {};
    strlcpy(t, text.c_str(), sizeof t);
    wr(OFF(ack_text), t, sizeof t);
    wr32(OFF(ack_result), result);
    wr32(OFF(ack_seq), seq);  // last: the menu reads the rest when this moves
}

static void handle(uint32_t seq, uint32_t req, uint32_t lang, const char *a, const char *b) {
    tv_lang = lang;
    if (req == REQ_WIFI_SCAN) {
        answer(seq, 0, scan_networks());
    } else if (req == REQ_WIFI_JOIN) {
        Preferences prefs;
        prefs.begin("wifi");
        prefs.putString("ssid", a);
        prefs.putString("password", b);
        prefs.end();
        answer(seq, 0, T("Network saved: the Link restarts.", "Rede salva: o Link reinicia."));
        link_restart("wifi: new network saved on the TV");
    } else if (req == REQ_RA_LOGIN) {
        String before = ra_state().status;  // a failure already there is not this one's
        ra_login(a, b);
        RaState ra;
        for (int i = 0; i < 80; i++) {
            wait(250);
            ra = ra_state();
            if (ra.user.length() || (ra.status != before && ra.status.indexOf("failed") >= 0)) break;
        }
        if (ra.user.length()) answer(seq, 0, with(T("Signed in as %s", "Conectado como %s"), ra.user.c_str()));
        else answer(seq, 1, T("Sign-in refused.", "Login recusado."));
    } else if (req == REQ_RA_LOGOUT) {
        ra_logout();
        for (int i = 0; i < 20 && ra_state().user.length(); i++) wait(250);
        answer(seq, 0, T("Signed out.", "Saiu da conta."));
    } else if (req == REQ_SAVES && !strcmp(a, "delete")) {
        int i = atoi(b);
        bool ok = i >= 0 && i < MAIL_SAVES && shown_saves[i].slot && saves_erase(shown_saves[i].slot, shown_saves[i].block, shown_saves[i].name);
        logf("menu: save %d deleted from the TV: %s", i, ok ? "ok" : "FAILED");
        list_saves();  // the list on the TV without it
        answer(seq, !ok, ok ? T("Save deleted from the card.", "Save apagado do cartão.") : T("Could not delete it.", "Não deu pra apagar."));
    } else if (req == REQ_SAVES) {
        answer(seq, 0, list_saves());
    } else if (req == REQ_DRIVE) {
        String what = a;
        if (what == "connect") drive_connect();
        else if (what == "disconnect") drive_disconnect();
        else if (what == "sync") link_copy_saves(), drive_sync();  // the card's saves as they are now, then up
        answer(seq, 0, what == "connect" ? T("Asking Google for a code...", "Pedindo um código ao Google...")
                       : what == "disconnect" ? T("Drive disconnected; the copies stay there.", "Drive desconectado; as cópias ficam lá.")
                                              : T("Sending the saves to the Drive...", "Copiando os saves pro Drive..."));
    } else if (req == REQ_LANG) {
        bool ok = lang < 14 && config_set("lang_id", String(lang));  // language.c has 14
        logf("menu: lang_id %lu %s", (unsigned long)lang, ok ? "saved on the card" : "NOT saved");
        answer(seq, !ok, ok ? T("Language saved on the card.", "Idioma salvo no cartão.") : T("Could not save the language.", "Não deu pra salvar o idioma."));
    } else if (req == REQ_UPDATE) {
        String what = a;
        UpdateView v = update_view();
        if (what == "auto") {
            update_automatic(!v.automatic);
            answer(seq, 0, v.automatic ? T("Automatic updates off.", "Atualização automática desligada.") : T("Automatic updates on.", "Atualização automática ligada."));
        } else if (what == "install" && v.newer) {
            update_install();
            answer(seq, 0, with(T("Installing %s: the Link restarts by itself.", "Instalando a %s: o Link reinicia sozinho."), v.latest.c_str()));
        } else {
            bool ok = update_look();  // up to 10 s
            beat();
            v = update_view();
            if (!ok) answer(seq, 1, T("GitHub did not answer.", "O GitHub não respondeu."));
            else if (v.newer) answer(seq, 2, with(T("%s is out. Press A to install it.", "Saiu a %s. Aperte A pra instalar."), v.latest.c_str()));
            else answer(seq, 0, with(T("Up to date: %s is the newest.", "Atualizado: %s é a mais nova."), LINK_VERSION));
        }
        put_state(false);  // what the Link tab shows of it, now
    } else if (req == REQ_GAME) {
        answer(seq, 0, game_request(a, b));
    } else if (req == REQ_SET) {
        answer(seq, 0, set_card(a, atoi(b)));
    } else {
        answer(seq, 1, "?");
    }
}

// ---------------------------------------------------------------- the loop

static void poll() {
    static uint32_t last_frames, still = 99, polls;
    uint8_t head[OFF(cmd_seq)];  // the menu's part, the Link's beat and the answer's number
    if (!rd(0, head, sizeof head)) return;
    if (be32(head + OFF(magic)) != MAIL_MAGIC) {
        there = alive = false;
        return;
    }
    there = true;
    uint32_t frames = be32(head + OFF(frames));
    static bool looked;  // the first look has nothing to compare with: the count of a menu long gone (a game runs) passed for a move
    still = looked && frames != last_frames ? 0 : still + 1;
    looked = true;
    last_frames = frames;
    bool was = alive;
    alive = still < 3;  // the menu counts frames: still for 3 looks, it is in a game
    if (!alive) return;
    beat();
    static bool lang_checked;
    if (!lang_checked) {  // no lang_id: the SAROO starts in Chinese. English, until one is chosen on the TV.
        lang_checked = config_set("lang_id", "1", true);
        if (lang_checked) logf("menu: saroocfg.txt has a lang_id (English put there if it had none)");
    }
    bool fresh = !was;
    put_tr(be32(head + OFF(lang)), fresh);
    if (fresh || polls % 4 == 0) put_state(fresh), put_drive(fresh);
    if (fresh || polls % 8 == 0) put_games(fresh);
    if (fresh || polls % 240 == 0) put_card();  // the page may change them too: every minute
    polls++;
    uint32_t seq = be32(head + OFF(req_seq));
    if (seq == be32(head + OFF(ack_seq))) return;
    char a[64], b[64];
    memcpy(a, head + OFF(req_text), 64);
    memcpy(b, head + OFF(req_text) + 64, 64);
    a[63] = b[63] = 0;
    if (b[0]) {  // a password: taken, and gone from the SDRAM
        char zero[64] = {};
        wr(OFF(req_text) + 64, zero, sizeof zero);
    }
    uint32_t req = be32(head + OFF(req));
    logf("menu: request %lu from the TV", (unsigned long)req);
    handle(seq, req, be32(head + OFF(req_arg)), a, b);
    memset(b, 0, sizeof b);
}

static void task(void *) {
    for (;;) {
        delay(alive ? 250 : 1000);
        if (cart_ready) poll();
        else there = alive = false;
    }
}

void menu_link_web(WebServer &web) {
    web.on("/api/settings", HTTP_ANY, [&web] {
        if (web.method() == HTTP_POST) {
            bool done = false;
            uint32_t tv = tv_lang;
            tv_lang = 1;  // the page is told in English. ponytail: a request from the TV in this moment is answered in English too
            String said = set_card(web.arg("key").c_str(), web.arg("value").toInt(), &done);
            tv_lang = tv;
            return web.send(done ? 200 : 500, "text/plain", said);
        }
        uint32_t v[SETS];
        if (!read_card(v)) return web.send(409, "text/plain", "the card can only be reached in the SAROO's menu, with no game running");
        String out = "{";
        for (int i = 0; i < SETS; i++) out += String(i ? "," : "") + "\"" + SET_NAMES[i] + "\":" + v[i];
        web.send(200, "application/json", out + "}");
    });
}

void menu_link_begin() { xTaskCreate(task, "menu_link", 8192, nullptr, 2, nullptr); }
bool menu_link_there() { return there; }
bool menu_link_alive() { return alive; }

bool menu_link_launch(uint32_t index) {
    uint8_t s[4];
    if (!rd(OFF(cmd_seq), s, 4)) return false;
    return wr32(OFF(cmd_arg), index) && wr32(OFF(cmd), CMD_LAUNCH) && wr32(OFF(cmd_seq), be32(s) + 1);
}
