// The "achievement unlocked" box over the running game, in the look of SC64 Link's and PS1 Link's: navy, a gold
// frame, the badge on the left, a gold headline, the title in white and the description in grey.
//
// The Saturn side is ss-agent/popup.S: a painter in free cartridge SDRAM that the agent calls on every interrupt
// while ctl HOOK_ON is set. It paints the box into each frame VDP1 has just finished and keeps a VDP2 window over
// it that makes the background layers transparent there, so the box shows over the game's HUD too. Reading the
// cartridge is slow from the Saturn (~4.6 us a long), so what it reads each frame is kept small: the badge in 16
// colours (4 bits a pixel) and the text one bit a pixel with one colour per row.
// Here: the text and the badge become that data, the painter and the data go into the SDRAM with the hook off,
// the hook goes on for SHOW_MS; then `closing` gives the layers back for a few frames and the hook goes off.
// Needs the module that came with the hook (the same one that has the gate) and a game running; in the SAROO's
// menu nothing calls the agent and nothing is drawn.
#include <Adafruit_GFX.h>
#include <algorithm>
#include <PNGdec.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <new>

#include "cart.h"
#include "popup.h"
#include "popup_blob.h"

extern const char *const LINK_VERSION;
static const uint32_t PAINTER_MCU = 0x61F10000, PAINTER_SS = 0x02F10000, CLOSING = 0x300, DATA = 0x310, STATS = 0x8A8;  // STATS: VCNT at the start and end of the last paint, paints (diagnosis)
static const uint32_t CTL = 0x61F00400, HOOK_ON = 48, HOOK = 52;
// The data block (popup.S): +0 navy, gold; +4 a colour for each of the 34 text rows; +0x48 16 badge colours;
// +0x68 the badge, 32 rows of 16 bytes; +0x268 the text, 34 rows of 24 bytes (leftmost pixel in the top bit).
static const int TEXT_W = 192, TEXT_H = 34, BADGE = 32, CHARS = TEXT_W / 6, DATA_SIZE = 0x598;
static const int LINE_Y[3] = {0, 13, 26};
static const uint16_t NAVY = 0x9421, GOLD = 0x833F, WHITE = 0xFFFF, GREY = 0xDAD6;  // Saturn RGB: bit 15 set, blue in the high bits
static const uint32_t SHOW_MS = 5000, CLOSE_MS = 250, IMAGE_MAX = 96 * 1024;

struct Item {
    char line[3][CHARS + 1], image_url[160];
};
static QueueHandle_t queue;

// ---------------------------------------------------------------- badge (as in SC64 Link)

struct Download {
    uint8_t *data;
    size_t length;
};

static esp_err_t on_http(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_DATA) return ESP_OK;
    Download *d = (Download *)event->user_data;
    if (d->length + event->data_len > IMAGE_MAX) return ESP_FAIL;
    memcpy(d->data + d->length, event->data, event->data_len);
    d->length += event->data_len;
    return ESP_OK;
}

static PNG *png;
static uint16_t *image;  // the decoded PNG, RGB565
static int image_width, image_height;

static int on_line(PNGDRAW *line) {
    if (line->y < image_height) png->getLineAsRGB565(line, image + line->y * image_width, PNG_RGB565_LITTLE_ENDIAN, 0xFFFFFFFF);
    return 1;
}

// Fetch a PNG and shrink it to BADGE x BADGE (RGB565) with a box filter: badges come as 64 x 64.
static bool load_badge(const char *url, uint16_t *badge) {
    if (!url[0]) return false;
    Download d = {(uint8_t *)ps_malloc(IMAGE_MAX), 0};
    if (!d.data) return false;
    char agent[64];
    snprintf(agent, sizeof agent, "SAROOLink/%s (ESP32-S3; SAROO)", LINK_VERSION);
    esp_http_client_config_t config = {};
    config.url = url;
    config.user_agent = agent;
    config.timeout_ms = 8000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = on_http;
    config.user_data = &d;
    esp_http_client_handle_t http = esp_http_client_init(&config);
    bool ok = esp_http_client_perform(http) == ESP_OK && esp_http_client_get_status_code(http) == 200;
    esp_http_client_cleanup(http);

    if (ok && !png) {
        void *room = ps_malloc(sizeof(PNG));
        if (room) png = new (room) PNG;
    }
    ok = ok && png && png->openRAM(d.data, d.length, on_line) == PNG_SUCCESS;
    if (ok) {
        image_width = png->getWidth();
        image_height = png->getHeight();
        ok = image_width >= BADGE && image_height >= BADGE && image_width <= 256 && image_height <= 256;
        image = ok ? (uint16_t *)ps_malloc(image_width * image_height * 2) : nullptr;
        ok = image && png->decode(nullptr, 0) == PNG_SUCCESS;
        int step_x = image_width / BADGE, step_y = image_height / BADGE;
        for (int y = 0; ok && y < BADGE; y++) {
            for (int x = 0; x < BADGE; x++) {
                uint32_t r = 0, g = 0, b = 0;
                for (int j = 0; j < step_y; j++) {
                    for (int i = 0; i < step_x; i++) {
                        uint16_t c = image[(y * image_height / BADGE + j) * image_width + x * image_width / BADGE + i];
                        r += c >> 11;
                        g += (c >> 5) & 0x3F;
                        b += c & 0x1F;
                    }
                }
                uint32_t n = step_x * step_y;
                badge[y * BADGE + x] = ((r / n) << 11) | ((g / n) << 5) | (b / n);
            }
        }
        free(image);
        image = nullptr;
        png->close();
    }
    free(d.data);
    return ok;
}

// 1024 RGB565 pixels -> 16 Saturn colours and a 4-bit index per pixel. A few rounds of k-means, started from
// pixels spread over the badge's range of brightness.
// ponytail: k-means, 8 rounds; a better quantiser if badges come out banded.
static void quantize(const uint16_t *badge, uint16_t *palette, uint8_t *index) {
    static int16_t px[BADGE * BADGE][3];
    static int order[BADGE * BADGE];
    int centre[16][3];
    const int n = BADGE * BADGE;
    for (int i = 0; i < n; i++) {
        px[i][0] = badge[i] >> 11;
        px[i][1] = (badge[i] >> 6) & 31;
        px[i][2] = badge[i] & 31;
        order[i] = i;
    }
    std::sort(order, order + n, [](int a, int b) { return px[a][0] * 3 + px[a][1] * 6 + px[a][2] < px[b][0] * 3 + px[b][1] * 6 + px[b][2]; });
    for (int k = 0; k < 16; k++) {
        for (int c = 0; c < 3; c++) centre[k][c] = px[order[(2 * k + 1) * n / 32]][c] * 16;  // in 1/16ths
    }
    for (int round = 0; round < 8; round++) {
        int sum[16][4] = {};
        for (int i = 0; i < n; i++) {
            int best = 0, best_d = INT32_MAX;
            for (int k = 0; k < 16; k++) {
                int d = 0;
                for (int c = 0; c < 3; c++) {
                    int e = px[i][c] * 16 - centre[k][c];
                    d += e * e;
                }
                if (d < best_d) best_d = d, best = k;
            }
            index[i] = best;
            for (int c = 0; c < 3; c++) sum[best][c] += px[i][c] * 16;
            sum[best][3]++;
        }
        for (int k = 0; k < 16; k++) {
            if (sum[k][3]) {
                for (int c = 0; c < 3; c++) centre[k][c] = sum[k][c] / sum[k][3];
            }
        }
    }
    for (int k = 0; k < 16; k++) {
        int r = (centre[k][0] + 8) / 16, g = (centre[k][1] + 8) / 16, b = (centre[k][2] + 8) / 16;
        palette[k] = 0x8000 | min(b, 31) << 10 | min(g, 31) << 5 | min(r, 31);
    }
}

// ---------------------------------------------------------------- the box

static void be16(uint8_t *p, uint16_t v) {
    p[0] = v >> 8;
    p[1] = v;
}

static bool hook(bool on) {
    uint8_t word[4] = {0, 0, 0, (uint8_t)on};
    return cart_write(CTL + HOOK_ON, word, 4);
}

static void show(const Item &item) {
    static uint8_t data[DATA_SIZE];
    static uint16_t badge[BADGE * BADGE];
    static uint8_t index[BADGE * BADGE];
    memset(data, 0, sizeof data);
    be16(data, NAVY);
    be16(data + 2, GOLD);
    const uint16_t colour[3] = {GOLD, WHITE, GREY};
    for (int row = 0; row < TEXT_H; row++) be16(data + 4 + row * 2, NAVY);
    GFXcanvas1 canvas(TEXT_W, TEXT_H);  // rows of 24 bytes, leftmost pixel in the top bit: the painter's own layout
    canvas.setTextWrap(false);
    for (int l = 0; l < 3; l++) {
        canvas.setCursor(0, LINE_Y[l]);
        canvas.print(item.line[l]);
        for (int row = LINE_Y[l]; row < LINE_Y[l] + 8; row++) be16(data + 4 + row * 2, colour[l]);
    }
    memcpy(data + 0x268, canvas.getBuffer(), TEXT_W / 8 * TEXT_H);
    if (load_badge(item.image_url, badge)) {
        uint16_t palette[16];
        quantize(badge, palette, index);
        for (int k = 0; k < 16; k++) be16(data + 0x48 + k * 2, palette[k]);
        for (int i = 0; i < BADGE * BADGE; i += 2) data[0x68 + i / 2] = index[i] << 4 | index[i + 1];
    } else {
        for (int k = 0; k < 16; k++) be16(data + 0x48 + k * 2, GOLD);  // no badge: a gold square, as SC64 Link does
    }

    uint8_t zero[16] = {}, one[4] = {0, 0, 0, 1}, address[4];
    put32(address, PAINTER_SS);
    if (!cart_take(3000)) return;
    bool ok = hook(false);
    cart_give();
    delay(40);  // an entry in flight ends before its picture changes under it
    if (!ok || !cart_take(3000)) return;
    ok = cart_write(PAINTER_MCU, popup_blob, sizeof popup_blob) && cart_write(PAINTER_MCU + CLOSING, zero, sizeof zero) &&
         cart_write(PAINTER_MCU + DATA, data, sizeof data) && cart_write(PAINTER_MCU + STATS, zero, 12) && cart_write(CTL + HOOK, address, 4) && hook(true);
    cart_give();
    if (!ok) return logf("popup: could not be placed");
    logf("popup: %s / %s", item.line[0], item.line[1]);
    delay(SHOW_MS);
    for (int tries = 0; tries < 5; tries++) {  // it must come off: a painter left on costs the game 3 ms a frame
        if (!cart_take(3000)) continue;
        ok = cart_write(PAINTER_MCU + CLOSING, one, 4);  // the layers come back first, over a few frames
        cart_give();
        if (!ok) continue;
        delay(CLOSE_MS);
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

static void plain(char *to, size_t size, const String &from) {  // the built-in font is ASCII; too long ends in "..."
    size_t n = 0;
    for (size_t i = 0; i < from.length() && n + 1 < size; i++) {
        if (from[i] >= 0x20 && from[i] < 0x7F) to[n++] = from[i];
    }
    to[n] = 0;
    if (n == size - 1 && from.length() > n) strcpy(to + n - 3, "...");
}

void popup_show(const String &headline, const String &title, const String &text, const String &image_url) {
    Item item;
    plain(item.line[0], sizeof item.line[0], headline);
    plain(item.line[1], sizeof item.line[1], title);
    plain(item.line[2], sizeof item.line[2], text);
    strlcpy(item.image_url, image_url.c_str(), sizeof item.image_url);
    if (queue) xQueueSend(queue, &item, 0);  // ponytail: four waiting at most, more unlocks than that at once are dropped
}

void popup_begin() {
    queue = xQueueCreate(4, sizeof(Item));
    xTaskCreate(popup_task, "popup", 8192, nullptr, 1, nullptr);
}
