// The "achievement unlocked" box over the running game.
//
// The Saturn side is ss-agent/popup.S: a painter in free cartridge SDRAM that the agent calls on every interrupt
// while ctl HOOK_ON is set, and that writes a 224 x 20 two-colour bitmap into the frame buffer VDP1 has just
// finished. Here: the text becomes that bitmap, the painter and the bitmap go into the SDRAM with the hook off,
// the hook goes on for SHOW_MS and off again.
// Needs the module that came with the hook (the same one that has the gate) and a game running; in the SAROO's
// menu nothing calls the agent and nothing is drawn.
// Not seen on a console yet (13/12/2026); try it with POST /popup while a game runs.
#include <Adafruit_GFX.h>

#include "cart.h"
#include "popup.h"
#include "popup_blob.h"

static const uint32_t PAINTER_MCU = 0x61F10000, PAINTER_SS = 0x02F10000, STATE = 0x1F8, BITMAP = 0x200;
static const uint32_t CTL = 0x61F00400, HOOK_ON = 48, HOOK = 52;
static const int WIDTH = 224, HEIGHT = 20;
static const uint32_t SHOW_MS = 5000;

struct Item {
    char headline[38], title[38];
};
static QueueHandle_t queue;

static bool hook(bool on) {
    uint8_t word[4] = {0, 0, 0, (uint8_t)on};
    return cart_write(CTL + HOOK_ON, word, 4);
}

static void show(const Item &item) {
    GFXcanvas1 canvas(WIDTH, HEIGHT);  // rows of 28 bytes, leftmost pixel in the top bit: the painter's own layout
    canvas.setTextWrap(false);
    canvas.setCursor(4, 2);
    canvas.print(item.headline);
    canvas.setCursor(4, 11);
    canvas.print(item.title);
    uint8_t zero[8] = {}, address[4];
    put32(address, PAINTER_SS);
    if (!cart_take(3000)) return;
    bool ok = hook(false);
    cart_give();
    delay(40);  // an entry in flight ends before its picture changes under it
    if (!ok || !cart_take(3000)) return;
    ok = cart_write(PAINTER_MCU, popup_blob, sizeof popup_blob) && cart_write(PAINTER_MCU + STATE, zero, sizeof zero) &&
         cart_write(PAINTER_MCU + BITMAP, canvas.getBuffer(), WIDTH / 8 * HEIGHT) && cart_write(CTL + HOOK, address, 4) && hook(true);
    cart_give();
    if (!ok) return logf("popup: could not be placed");
    logf("popup: %s / %s", item.headline, item.title);
    delay(SHOW_MS);
    for (int tries = 0; tries < 5; tries++) {  // it must come off: a painter left on costs the game 2 ms a frame
        if (!cart_take(3000)) continue;
        ok = hook(false);
        cart_give();
        if (ok) return;
    }
    logf("popup: could not be taken off the screen");
}

static void popup_task(void *) {
    Item item;
    for (;;) {
        if (xQueueReceive(queue, &item, portMAX_DELAY) && cart_gated) show(item);
    }
}

static void plain(char *to, size_t size, const String &from) {  // the built-in font is ASCII
    size_t n = 0;
    for (size_t i = 0; i < from.length() && n + 1 < size; i++) {
        if (from[i] >= 0x20 && from[i] < 0x7F) to[n++] = from[i];
    }
    to[n] = 0;
}

void popup_show(const String &headline, const String &title) {
    Item item;
    plain(item.headline, sizeof item.headline, headline);
    plain(item.title, sizeof item.title, title);
    if (queue) xQueueSend(queue, &item, 0);  // ponytail: four waiting at most, more unlocks than that at once are dropped
}

void popup_begin() {
    queue = xQueueCreate(4, sizeof(Item));
    xTaskCreate(popup_task, "popup", 6144, nullptr, 1, nullptr);
}
