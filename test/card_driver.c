/* Host driver for card.h with the mod's fonts. Usage: card <assets dir>. stdin, tab-separated:
 *   fonts                       "<font> <height> <glyphs> <blank>": blank = printable characters
 *                               other than space that have no ink
 *   card <kind 0 fail|1 ok|2 warn> <line1> <line2> [<ppm>]
 *                               "size <w> <h>", "corner <alpha>", "fill <alpha>", "ribbon <argb>",
 *                               "ink <pixels>"; with <ppm>, the card over grey as a picture
 *   dot <kind> <d>              "size <s>", "center <argb>", "corner <alpha>"
 *   label <kind> <d> <text> <text_dx> [<ppm>]
 *                               the dot with its word: "size <w> <h>", "dot <argb>" (the dot's
 *                               center), "cap <rows>" (the capitals' height), "capmid <row>" and
 *                               "dotmid <row>", "inkright <x>" (the last column with ink)
 *   place <position> <w> <h> <top_y> <bottom_gap>
 *                               "at <x> <y>" on the 1920 x 1080 screen
 * Every answer ends with "--". SPDX-License-Identifier: AGPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../card.h"

static uint8_t *slurp(const char *dir, const char *name, size_t *len) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n);
    *len = b ? fread(b, 1, (size_t)n, f) : 0;
    fclose(f);
    return b;
}

static int blank(const bm_font *f) {
    int n = 0;
    for (int c = '!'; c <= '~'; c++) {
        const int g = bm_glyph(f, (char)c);
        int ink = 0;
        for (int i = 0; g >= 0 && i < f->adv[g] * f->h; i++) ink |= f->cell[g][i] > 128;
        n += !ink;
    }
    return n;
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    size_t lt = 0, lb = 0, ll = 0;
    uint8_t *dt = slurp(argv[1], "title.bmf", &lt), *db = slurp(argv[1], "body.bmf", &lb), *dl = slurp(argv[1], "label.bmf", &ll);
    bm_font title, body, label;
    if (!dt || !db || !dl || bm_font_load(&title, dt, lt) || bm_font_load(&body, db, lb) || bm_font_load(&label, dl, ll)) {
        fprintf(stderr, "fonts\n");
        return 1;
    }
    const bm_colors col = { 0xe00b1315u, 0xff1e3f3du, 0xffe8f1f1u, 0xffa3b5b7u, 0xff5fd4c4u, 0xffe5534bu, 0xffffb020u };
    char line[512];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char *f[6] = { line };
        for (int i = 1; i < 6 && f[i - 1]; i++) {
            char *t = strchr(f[i - 1], '\t');
            if (t) { *t = 0; f[i] = t + 1; }
        }
        if (!strcmp(f[0], "fonts")) {
            printf("title %d %d %d\n", title.h, title.count, blank(&title));
            printf("body %d %d %d\n", body.h, body.count, blank(&body));
            printf("label %d %d %d\n", label.h, label.count, blank(&label));
        } else if (!strcmp(f[0], "card") && f[3]) {
            int w, h;
            bm_card_size(&title, &body, f[2], f[3], &w, &h);
            uint32_t *px = calloc((size_t)w * h, 4);
            bm_card_draw(px, w, h, &col, atoi(f[1]), &title, &body, f[2], f[3]);
            long ink = 0;
            for (int i = 0; i < w * h; i++) ink += ((px[i] >> 16) & 255) > 0xb0;   /* bright: text */
            printf("size %d %d\ncorner %u\nfill %u\n", w, h, px[0] >> 24, px[(h / 2) * w + w - BM_CARD_PAD / 2] >> 24);
            printf("ribbon %08x\nink %ld\n", px[(h / 2) * w + BM_CARD_PAD + BM_CARD_ICON_W / 2], ink);
            if (f[4]) {
                FILE *o = fopen(f[4], "wb");
                fprintf(o, "P6\n%d %d\n255\n", w, h);
                for (int i = 0; i < w * h; i++) {
                    const uint32_t p = px[i], ia = 255 - (p >> 24);   /* premultiplied over grey */
                    const unsigned char rgb[3] = { (unsigned char)(((p >> 16) & 255) + 0x60 * ia / 255),
                                                   (unsigned char)(((p >> 8) & 255) + 0x60 * ia / 255),
                                                   (unsigned char)((p & 255) + 0x60 * ia / 255) };
                    fwrite(rgb, 1, 3, o);
                }
                fclose(o);
            }
            free(px);
        } else if (!strcmp(f[0], "dot") && f[2]) {
            const int d = atoi(f[2]), s = bm_dot_size(d);
            uint32_t *px = calloc((size_t)s * s, 4);
            bm_dot_draw(px, d, &col, atoi(f[1]));
            printf("size %d\ncenter %08x\ncorner %u\n", s, px[(s / 2) * s + s / 2], px[0] >> 24);
            free(px);
        } else if (!strcmp(f[0], "label") && f[4]) {
            const int d = atoi(f[2]), dx = atoi(f[4]), s = bm_dot_size(d);
            int w, h, top, bot, ctop = 1 << 30, cbot = -1, right = -1;
            bm_dot_label_size(d, &label, f[3], dx, &w, &h);
            uint32_t *px = calloc((size_t)w * h, 4);
            bm_dot_label_draw(px, w, h, d, &col, atoi(f[1]), &label, f[3], dx);
            bm_ink_rows(&label, 'B', &top, &bot);
            for (int y = 0; y < h; y++)               /* the white text's rows and last column */
                for (int x = s; x < w; x++)
                    if (((px[y * w + x] >> 16) & 255) > 0xc0) { if (y < ctop) ctop = y; if (y > cbot) cbot = y; if (x > right) right = x; }
            printf("size %d %d\ndot %08x\ncap %d\ncapmid %d\ndotmid %d\ninkright %d\n", w, h, px[(h / 2) * w + s / 2],
                   bot - top + 1, (ctop + cbot) / 2, h / 2, right);
            if (f[5]) {
                FILE *o = fopen(f[5], "wb");
                fprintf(o, "P6\n%d %d\n255\n", w, h);
                for (int i = 0; i < w * h; i++) {
                    const uint32_t p = px[i], ia = 255 - (p >> 24);
                    const unsigned char rgb[3] = { (unsigned char)(((p >> 16) & 255) + 0x60 * ia / 255),
                                                   (unsigned char)(((p >> 8) & 255) + 0x60 * ia / 255),
                                                   (unsigned char)((p & 255) + 0x60 * ia / 255) };
                    fwrite(rgb, 1, 3, o);
                }
                fclose(o);
            }
            free(px);
        } else if (!strcmp(f[0], "place") && f[5]) {
            int x, y;
            bm_card_place(atoi(f[1]), atoi(f[2]), atoi(f[3]), 1920, 1080, atoi(f[4]), atoi(f[5]), &x, &y);
            printf("at %d %d\n", x, y);
        }
        printf("--\n");
        fflush(stdout);
    }
    return 0;
}
