// The SAROO menu's look. See ui.h.
#include "ui.h"

unsigned char *ui_fb;
int ui_pitch = UI_W;

void ui_rect(int x, int y, int w, int h, int c)
{
	if (x < 0) w += x, x = 0;
	if (y < 0) h += y, y = 0;
	if (x + w > UI_W) w = UI_W - x;
	if (y + h > UI_H) h = UI_H - y;
	for (int j = 0; j < h; j++) {
		unsigned char *p = ui_fb + (y + j) * ui_pitch + x;
		for (int i = 0; i < w; i++) p[i] = c;
	}
}

void ui_frame(int x, int y, int w, int h, int fill, int hi, int lo, int deep)
{
	ui_rect(x + 1, y, w - 2, h, P_INK);
	ui_rect(x, y + 1, w, h - 2, P_INK);
	ui_rect(x + 1, y + 1, w - 2, h - 2, fill);
	ui_rect(x + 1, y + 1, w - 2, 1, hi);
	ui_rect(x + 1, y + 1, 1, h - 2, hi);
	ui_rect(x + 2, y + h - 1 - deep, w - 3, deep, lo);
	ui_rect(x + w - 2, y + 2, 1, h - 3, lo);
}

void ui_plastic(int x, int y, int w, int h) { ui_frame(x, y, w, h, P_K3, P_K1, P_K5, 1); }
void ui_screen(int x, int y, int w, int h) { ui_frame(x, y, w, h, P_SCREEN, P_BLACK, P_SCREEN_LO, 1); }
void ui_key(int x, int y, int w, int h, int down)
{
	if (down) ui_frame(x, y, w, h, P_SEL, P_SEL_LO, P_SEL_HI, 1);
	else ui_frame(x, y, w, h, P_K1, P_K0, P_K4, 2);
}

int ui_sky_clear;

// Rows y0 to y1 (not included) of the backdrop.
void ui_sky_rows(int y0, int y1)
{
	static const unsigned char bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
	if (ui_sky_clear) { ui_rect(0, y0, UI_W, y1 - y0, 0); return; }
	for (int j = y0; j < y1; j++) {
		int at16 = j * (P_SKY_N - 1) * 16 / UI_H;  // position between two steps, in sixteenths
		unsigned char *p = ui_fb + j * ui_pitch;
		for (int i = 0; i < UI_W; i++) {
			int k = at16 / 16 + ((at16 & 15) > bayer[j & 3][i & 3]);
			p[i] = P_SKY + (k < P_SKY_N ? k : P_SKY_N - 1);
		}
	}
}

void ui_sky(void) { ui_sky_rows(0, UI_H); }

void ui_sprite(int id, int x, int y)
{
	const unsigned char *s = ui_sprites[id].px;
	for (int j = 0; j < ui_sprites[id].h; j++)
		for (int i = 0; i < ui_sprites[id].w; i++, s++)
			if (*s && x + i >= 0 && x + i < UI_W && y + j >= 0 && y + j < UI_H)
				ui_fb[(y + j) * ui_pitch + x + i] = *s;
}

// UTF-8 to a code point (up to 0xFFFF); broken sequences are '?'.
static int next_char(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	int c = *p++;
	if (c >= 0x80) {
		if ((c & 0xe0) == 0xc0 && (p[0] & 0xc0) == 0x80) c = ((c & 0x1f) << 6) | (*p++ & 0x3f);
		else if ((c & 0xf0) == 0xe0 && (p[0] & 0xc0) == 0x80 && (p[1] & 0xc0) == 0x80)
			c = ((c & 0x0f) << 12) | ((p[0] & 0x3f) << 6) | (p[1] & 0x3f), p += 2;
		else { while ((*p & 0xc0) == 0x80) p++; c = '?'; }
	}
	*s = (const char *)p;
	return (c < 0x20 || (c >= 0x7f && c < 0xa0)) ? '?' : c;
}

// Jersey 10 draws Latin-1; anything else (Cyrillic, Greek, kana, hanzi...) goes to ui_wide, which the menu
// answers with the SAROO's own fonts. y is the top of the line's box (FONT_H tall).
static int glyph(int x, int y, int ch, int c, int draw)
{
	if (ch > 0xff) return ui_wide(x, y, ch, c, draw);
	const unsigned short *rows = font_rows[ch - 0x20];
	if (draw)
		for (int j = 0; j < FONT_H; j++)
			for (int i = 0; i < 16 && (unsigned short)(rows[j] << i); i++)
				if (rows[j] & (0x8000 >> i)) ui_rect(x + i, y + j, 1, 1, c);
	return font_w[ch - 0x20];
}

int ui_text(int x, int y, const char *s, int c)
{
	while (*s) x += glyph(x, y, next_char(&s), c, 1);
	return x;
}

int ui_text_w(const char *s)
{
	int w = 0;
	while (*s) w += glyph(0, 0, next_char(&s), 0, 0);
	return w;
}

int ui_text_fit(int x, int y, const char *s, int c, int max_w)
{
	if (ui_text_w(s) <= max_w) return ui_text(x, y, s, c);
	int end = x + max_w - ui_text_w("...");
	while (*s) {
		const char *at = s;
		int ch = next_char(&s), w = glyph(0, 0, ch, 0, 0);
		if (x + w > end) { s = at; break; }
		x += glyph(x, y, ch, c, 1);
	}
	return ui_text(x, y, "...", c);
}

void ui_text_right(int right, int y, const char *s, int c) { ui_text(right - ui_text_w(s), y, s, c); }

void ui_qr(int x, int y, const unsigned char *m, int n, int scale)
{
	ui_rect(x, y, (n + 4) * scale, (n + 4) * scale, P_PALE);  // the quiet zone, two modules
	for (int j = 0; j < n; j++)
		for (int i = 0; i < n; i++)
			if (m[j * n + i]) ui_rect(x + (i + 2) * scale, y + (j + 2) * scale, scale, scale, P_INK);
}
