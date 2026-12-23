/*
 * card — the "Bookmark saved" card for core.display's overlay: a rounded card with a ribbon and
 * two lines of text, drawn into premultiplied 0xAARRGGBB pixels (tg_popup.h's format).
 *
 * A preload cannot use the tg_ui toolkit (docs/mods.md: `use` is for programs), so the text comes
 * from fonts rendered ahead of time (assets/gen_assets.py, BMF1 below): one cell of alpha per
 * printable ASCII character, as wide as its advance. No kerning: the card's few words don't need it.
 *
 * Header-only so a host test can drive it. SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef BM_CARD_H
#define BM_CARD_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* BMF1, little-endian: magic, u16 height, u16 baseline, u16 first, u16 count, u16 advance[count],
 * then each glyph's advance x height alpha bytes, row by row, in order. */
#define BM_FONT_MAGIC 0x31464d42u   /* "BMF1" */
#define BM_FONT_GLYPHS 96

typedef struct {
    int h, first, count;
    int adv[BM_FONT_GLYPHS];
    const uint8_t *cell[BM_FONT_GLYPHS];
} bm_font;

static inline unsigned bm_u16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }

/* 0, or -1 for a file that is not a whole BMF1 font. The font points into buf. */
static inline int bm_font_load(bm_font *f, const uint8_t *buf, size_t len) {
    if (len < 12 || ((uint32_t)bm_u16(buf) | (uint32_t)bm_u16(buf + 2) << 16) != BM_FONT_MAGIC) return -1;
    f->h = (int)bm_u16(buf + 4);
    f->first = (int)bm_u16(buf + 8);
    f->count = (int)bm_u16(buf + 10);
    if (f->h < 1 || f->h > 200 || f->count < 1 || f->count > BM_FONT_GLYPHS) return -1;
    size_t at = 12 + 2 * (size_t)f->count;
    if (at > len) return -1;
    for (int i = 0; i < f->count; i++) {
        f->adv[i] = (int)bm_u16(buf + 12 + 2 * i);
        f->cell[i] = buf + at;
        at += (size_t)f->adv[i] * (size_t)f->h;
        if (f->adv[i] > 200 || at > len) return -1;
    }
    return 0;
}

static inline int bm_glyph(const bm_font *f, char c) {
    int i = (unsigned char)c - f->first;
    if (i < 0 || i >= f->count) i = '?' - f->first;
    return i >= 0 && i < f->count ? i : -1;
}

static inline int bm_text_width(const bm_font *f, const char *s) {
    int w = 0;
    for (; *s; s++) { int g = bm_glyph(f, *s); if (g >= 0) w += f->adv[g]; }
    return w;
}

/* premultiplied `src` over `dst` */
static inline uint32_t bm_over(uint32_t dst, uint32_t src) {
    const uint32_t ia = 255 - (src >> 24);
    uint32_t out = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        uint32_t c = ((src >> sh) & 255) + (((dst >> sh) & 255) * ia + 127) / 255;
        out |= (c > 255 ? 255 : c) << sh;
    }
    return out;
}

/* straight 0xAARRGGBB at coverage cov (0..255), premultiplied */
static inline uint32_t bm_premul(uint32_t c, unsigned cov) {
    const uint32_t a = ((c >> 24) * cov + 127) / 255;
    return a << 24 | (((c >> 16) & 255) * a + 127) / 255 << 16 | (((c >> 8) & 255) * a + 127) / 255 << 8 |
           ((c & 255) * a + 127) / 255;
}

typedef struct { uint32_t *px; int w, h; } bm_canvas;

/* Text from (x, y), its cell's top; clipped at max_x */
static inline void bm_draw_text(bm_canvas *cv, const bm_font *f, int x, int y, int max_x, const char *s, uint32_t color) {
    for (; *s; s++) {
        const int g = bm_glyph(f, *s);
        if (g < 0) continue;
        const int a = f->adv[g];
        for (int r = 0; r < f->h; r++) {
            const int yy = y + r;
            if (yy < 0 || yy >= cv->h) continue;
            for (int c = 0; c < a; c++) {
                const int xx = x + c;
                const uint8_t cov = f->cell[g][r * a + c];
                if (!cov || xx < 0 || xx >= cv->w || xx >= max_x) continue;
                uint32_t *d = &cv->px[yy * cv->w + xx];
                *d = bm_over(*d, bm_premul(color, cov));
            }
        }
        x += a;
        if (x >= max_x) return;
    }
}

typedef struct { uint32_t card, edge, text, muted, accent, fail, warn; } bm_colors;

/* The card's kind, shown by the ribbon's color: not saved, saved, or saved with nothing in a
 * video to point to (a test while not recording, or the recorder unknown) */
enum { BM_CARD_FAIL, BM_CARD_OK, BM_CARD_WARN };

/* Layout in screen pixels (1920 x 1080 per eye, like DJI's OSD) */
#define BM_CARD_PAD 28
#define BM_CARD_RADIUS 20
#define BM_CARD_EDGE 2
#define BM_CARD_ICON_W 30
#define BM_CARD_ICON_H 42
#define BM_CARD_GAP 22
#define BM_CARD_LINE_GAP 6
#define BM_CARD_MAX_W 1100

static inline void bm_card_size(const bm_font *title, const bm_font *body, const char *l1, const char *l2, int *w, int *h) {
    int tw = bm_text_width(title, l1), bw = bm_text_width(body, l2);
    int cw = 2 * BM_CARD_PAD + BM_CARD_ICON_W + BM_CARD_GAP + (tw > bw ? tw : bw);
    *w = cw > BM_CARD_MAX_W ? BM_CARD_MAX_W : cw;
    *h = 2 * BM_CARD_PAD + title->h + BM_CARD_LINE_GAP + body->h;
}

/* Where the card goes on a screen_w x screen_h screen: centered across, top_y from the top
 * (position 0), centered (1), or bottom_gap above the bottom (2) */
static inline void bm_card_place(int position, int w, int h, int screen_w, int screen_h, int top_y, int bottom_gap, int *x, int *y) {
    *x = (screen_w - w) / 2;
    *y = position == 0 ? top_y : position == 1 ? (screen_h - h) / 2 : screen_h - bottom_gap - h;
}

/* coverage 0..255 at pixel (x, y) of a w x h rounded rectangle inset by `in` (its signed distance) */
static inline unsigned bm_round_cov(int x, int y, int w, int h, int r, int in) {
    const float hw = (w - 2 * in) / 2.f, hh = (h - 2 * in) / 2.f, rr = (float)(r > in ? r - in : 0);
    const float qx = fabsf(x + 0.5f - w / 2.f) - (hw - rr), qy = fabsf(y + 0.5f - h / 2.f) - (hh - rr);
    const float ox = fmaxf(qx, 0.f), oy = fmaxf(qy, 0.f);
    const float d = sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0.f) - rr;
    const float c = 0.5f - d;
    return c <= 0.f ? 0u : c >= 1.f ? 255u : (unsigned)(c * 255.f + 0.5f);
}

/* The card into px (w x h, cleared here); kind is a BM_CARD_*, the ribbon's color */
static inline void bm_card_draw(uint32_t *px, int w, int h, const bm_colors *col, int kind, const bm_font *title,
                                const bm_font *body, const char *l1, const char *l2) {
    bm_canvas cv = { px, w, h };
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const unsigned outer = bm_round_cov(x, y, w, h, BM_CARD_RADIUS, 0);
            if (!outer) { px[y * w + x] = 0; continue; }
            const unsigned inner = bm_round_cov(x, y, w, h, BM_CARD_RADIUS, BM_CARD_EDGE);
            px[y * w + x] = bm_over(bm_premul(col->edge, outer * (255 - inner) / 255), bm_premul(col->card, inner));
        }
    /* the ribbon: a bookmark with a notch at its foot */
    const int ix = BM_CARD_PAD, iy = (h - BM_CARD_ICON_H) / 2, notch = BM_CARD_ICON_W / 2;
    const uint32_t ribbon = kind == BM_CARD_OK ? col->accent : kind == BM_CARD_WARN ? col->warn : col->fail;
    for (int y = 0; y < BM_CARD_ICON_H; y++)
        for (int x = 0; x < BM_CARD_ICON_W; x++) {
            const int into = y - (BM_CARD_ICON_H - notch), mid = x - BM_CARD_ICON_W / 2;
            if (into > 0 && (mid < 0 ? -mid : mid) < into) continue;   /* the V widens to the foot */
            uint32_t *d = &px[(iy + y) * w + ix + x];
            *d = bm_over(*d, bm_premul(ribbon, 255));
        }
    const int tx = BM_CARD_PAD + BM_CARD_ICON_W + BM_CARD_GAP, max_x = w - BM_CARD_PAD;
    bm_draw_text(&cv, title, tx, BM_CARD_PAD, max_x, l1, col->text);
    bm_draw_text(&cv, body, tx, BM_CARD_PAD + title->h + BM_CARD_LINE_GAP, max_x, l2, col->muted);
}

/* The Green dot message: a dot of diameter d with a pixel's margin for its smooth edge, and a
 * word beside it. Colors are tinkerglass' status dots (core.display's badge), so they read as
 * status beside DJI's red REC dot whatever the theme; the word is white on a dark outline like
 * DJI's recording clock below it. */
#define BM_DOT_GREEN 0xff3ec46du
#define BM_DOT_TEXT 0xffffffffu
#define BM_DOT_OUTLINE_COLOR 0xc0000000u
#define BM_DOT_OUTLINE 2
static inline int bm_dot_size(int d) { return d + 2; }

/* First and last row with ink of glyph c: where a capital sits in its cell */
static inline void bm_ink_rows(const bm_font *f, char c, int *top, int *bot) {
    const int g = bm_glyph(f, c);
    *top = f->h; *bot = -1;
    for (int r = 0; g >= 0 && r < f->h; r++)
        for (int x = 0; x < f->adv[g]; x++)
            if (f->cell[g][r * f->adv[g] + x] > 64) { if (r < *top) *top = r; *bot = r; break; }
    if (*bot < 0) { *top = 0; *bot = f->h - 1; }
}

/* The dot's color for a BM_CARD_* kind: saved green, saved with nothing to point to amber, not
 * saved red */
static inline uint32_t bm_dot_color(const bm_colors *col, int kind) {
    return kind == BM_CARD_OK ? BM_DOT_GREEN : kind == BM_CARD_WARN ? col->warn : col->fail;
}

/* The dot alone into px (bm_dot_size(d) square, cleared here) */
static inline void bm_dot_draw(uint32_t *px, int d, const bm_colors *col, int kind) {
    const int s = bm_dot_size(d);
    const uint32_t argb = bm_dot_color(col, kind);
    for (int y = 0; y < s; y++)
        for (int x = 0; x < s; x++) {
            const unsigned c = bm_round_cov(x, y, s, s, s / 2, 1);   /* inset 1: the margin */
            px[y * s + x] = c ? bm_premul(argb, c) : 0;
        }
}

/* The frame of a dot with `text` beside it: its left edge is the dot's, and the text begins
 * text_dx px right of the dot's center */
static inline void bm_dot_label_size(int d, const bm_font *f, const char *text, int text_dx, int *w, int *h) {
    const int s = bm_dot_size(d), th = f->h + 2 * BM_DOT_OUTLINE;
    *w = s / 2 + text_dx + bm_text_width(f, text) + BM_DOT_OUTLINE + 1;
    *h = th > s ? th : s;
}

/* The dot and its text into px (bm_dot_label_size, cleared here). The text's capitals are
 * centered on the dot, as DJI's clock digits are on its REC dot. */
static inline void bm_dot_label_draw(uint32_t *px, int w, int h, int d, const bm_colors *col, int kind,
                                     const bm_font *f, const char *text, int text_dx) {
    memset(px, 0, (size_t)w * (size_t)h * 4);
    const int s = bm_dot_size(d), cy = h / 2, oy = cy - s / 2;
    const uint32_t argb = bm_dot_color(col, kind);
    for (int y = 0; y < s; y++)
        for (int x = 0; x < s && x < w; x++) {
            const unsigned c = bm_round_cov(x, y, s, s, s / 2, 1);
            if (c && oy + y >= 0 && oy + y < h) px[(oy + y) * w + x] = bm_premul(argb, c);
        }
    int top, bot;
    bm_ink_rows(f, 'B', &top, &bot);
    const int tx = s / 2 + text_dx, ty = cy - (top + bot + 1) / 2;
    bm_canvas cv = { px, w, h };
    for (int dy = -BM_DOT_OUTLINE; dy <= BM_DOT_OUTLINE; dy++)       /* the outline: a round brush */
        for (int dx = -BM_DOT_OUTLINE; dx <= BM_DOT_OUTLINE; dx++)
            if ((dx || dy) && dx * dx + dy * dy <= BM_DOT_OUTLINE * BM_DOT_OUTLINE + 1)
                bm_draw_text(&cv, f, tx + dx, ty + dy, w, text, BM_DOT_OUTLINE_COLOR);
    bm_draw_text(&cv, f, tx, ty, w, text, BM_DOT_TEXT);
}

#endif
