#include "cheats.h"

#include <LittleFS.h>

#include "cart.h"
#include "cheats_text.h"
#include "played_text.h"  // played_key: an MD5, nothing else, names a file

static const uint32_t AGENT_MCU = 0x61F00000, CHEATS_FLAG = 0x43C, CHEATS_LIST = 0x600;
static String running;
static volatile bool on;
// In PSRAM: a static array is internal RAM, and 5 KB of that left TLS without room to reach GitHub (seen 15/12/2026)
static uint8_t *list;
static uint32_t *pairs;
static bool room() {
    if (!list) list = (uint8_t *)heap_caps_malloc((CHEATS_MAX + 1) * 8, MALLOC_CAP_SPIRAM);
    if (!pairs) pairs = (uint32_t *)heap_caps_malloc(CHEATS_MAX * 2 * 4, MALLOC_CAP_SPIRAM);
    return list && pairs;
}
static SemaphoreHandle_t lock = xSemaphoreCreateMutex();  // the page's task and RetroAchievements' both come here

static String path(const String &md5) { return "/cheats/" + md5 + ".txt"; }

// The codes into the agent: off first (it may be walking the list), then the list, then on.
static String apply(const String &text) {
    if (!room()) return "no memory for cheats";
    std::string note;
    int n = cheats_parse(text.c_str(), pairs, note);
    uint8_t word[4] = {};
    if (!cart_take(3000)) return "the SAROO is busy, try again";
    bool ok = cart_write(AGENT_MCU + CHEATS_FLAG, word, 4);
    delay(20);
    memset(list, 0, (CHEATS_MAX + 1) * 8);
    for (int i = 0; i < 2 * n; i++) put32(list + 4 * i, pairs[i]);
    ok = ok && cart_write(AGENT_MCU + CHEATS_LIST, list, n * 8 + 8);
    put32(word, 1);
    ok = ok && (!n || cart_write(AGENT_MCU + CHEATS_FLAG, word, 4));
    cart_give();
    on = ok && n;
    String said = !ok ? String("the SAROO did not take them") : n ? String(n) + " codes on" : String("off");
    logf("cheats: %s%s%s", said.c_str(), note.size() ? ". " : "", note.c_str());
    return said + (note.size() ? ". " + String(note.c_str()) : "");
}

void cheats_start(const String &md5) {
    String text = cheats_get(md5);
    xSemaphoreTake(lock, portMAX_DELAY);
    running = md5;
    on = false;
    if (text.length()) apply(text);
    xSemaphoreGive(lock);
}

String cheats_get(const String &md5) {
    if (!played_key(md5.c_str())) return "";
    File f = LittleFS.open(path(md5), "r");
    String text = f ? f.readString() : "";
    if (f) f.close();
    return text;
}

String cheats_set(const String &md5, const String &text) {
    if (!played_key(md5.c_str())) return "no such game";
    LittleFS.mkdir("/cheats");
    if (text.length()) {
        File f = LittleFS.open(path(md5), "w");
        if (!f) return "the Link's flash is full";
        f.print(text);
        f.close();
    } else {
        LittleFS.remove(path(md5));
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    String said;
    if (md5 == running) {
        said = apply(text);
    } else if (!room()) {
        said = "no memory for cheats";
    } else {
        std::string note;
        int n = cheats_parse(text.c_str(), pairs, note);
        said = String(n) + " codes kept, on when the game starts" + (note.size() ? ". " + String(note.c_str()) : "");
    }
    xSemaphoreGive(lock);
    return said;
}

bool cheats_on() { return on; }
