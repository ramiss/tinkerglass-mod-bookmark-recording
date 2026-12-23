/*
 * feedback — the sound and the on-screen card of a bookmark.
 *
 * Sound goes the way DJI's own does, so whatever governs DJI's sounds governs ours: Click asks
 * buzzer_play for a stock UI sound (the Sounds mod interposes it and plays its set, or nothing
 * for Off; DJI's mute applies); Double beep plays notes through BuzzerManager::playBack, which
 * ends in gs_buzzer_playback, where the Sounds mod applies its volume and Off.
 *
 * The card is core.display's overlay (tg_popup.h frames in run/display/overlay, shown while the
 * writer holds LOCK_EX on its lock, hidden by core.display under DJI's menus and apps). It is one
 * writer's at a time: another mod's (the analog HUD's) keeps it, and the card is skipped.
 *
 * Runs on the worker. SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bookmark.h"
#include "card.h"
#include "settings.h"
#include "tg_palette.h"
#include "tg_popup.h"
#include "tg_sym.h"

static int (*g_play)(unsigned int, const char *, bool, unsigned int);
static void *(*g_buzzer)(void);
static int (*g_play_back)(void *, int, int, int);

static uint8_t *g_font_data[3];
static bm_font g_title, g_body, g_label;
static int g_fonts, g_label_ok;

static char g_ovl[256], g_ovl_lock[256];
static int g_lock = -1;
static tg_popup_hdr *g_map;
static size_t g_len;
static int64_t g_hide_at = -1;
static int g_told_busy;

static uint8_t *load(const char *dir, const char *name, size_t *len) {
    char path[300];
    snprintf(path, sizeof path, "%s/assets/%s", dir, name);
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return NULL;
    struct stat st;
    uint8_t *b = fstat(fd, &st) == 0 && st.st_size > 0 && st.st_size < (1 << 20) ? malloc((size_t)st.st_size) : NULL;
    size_t got = 0;
    while (b && got < (size_t)st.st_size) {
        const ssize_t r = read(fd, b + got, (size_t)st.st_size - got);
        if (r <= 0) { free(b); b = NULL; break; }
        got += (size_t)r;
    }
    close(fd);
    *len = got;
    return b;
}

/* Looked up again at each sound until found: the UI library may load after tg_mod_init (the N3
 * dlopens it) and tg_sym keeps no misses. Only the worker thread calls this. */
static void resolve(int quiet) {
    static int told_play, told_beep;
    if (!g_play) {
        *(void **)&g_play = tg_sym(TG_BM_SOUND_SYM_PLAY);
        if (!g_play && !quiet && !told_play++) TG_LOG(H, TG_WARN, "DJI's buzzer_play not found: no Click sound");
    }
    if (!g_buzzer) {
        void *(*buzzer)(void);
        *(void **)&buzzer = tg_sym(TG_BM_SOUND_SYM_INSTANCE);
        *(void **)&g_play_back = tg_sym(TG_BM_SOUND_SYM_PLAY_BACK);
        if (buzzer && g_play_back) g_buzzer = buzzer;
        else if (!quiet && !told_beep++) TG_LOG(H, TG_WARN, "DJI's BuzzerManager not found: no Double beep");
    }
}

void fb_start(void) {
    resolve(1);

    char files[200];
    size_t lt = 0, lb = 0, ll = 0;
    if (H->path(TG_PATH_KIND_FILES, NULL, files, sizeof files) > 0) {
        g_font_data[0] = load(files, TG_BM_CARD_TITLE_FONT, &lt);
        g_font_data[1] = load(files, TG_BM_CARD_BODY_FONT, &lb);
        g_font_data[2] = load(files, TG_BM_DOT_LABEL_FONT, &ll);
    }
    g_label_ok = g_font_data[2] && !bm_font_load(&g_label, g_font_data[2], ll);
    if (!g_label_ok) TG_LOG(H, TG_WARN, "label font missing: the dot shows without its word");
    g_fonts = g_font_data[0] && g_font_data[1] && !bm_font_load(&g_title, g_font_data[0], lt) &&
              !bm_font_load(&g_body, g_font_data[1], lb);
    if (!g_fonts) TG_LOG(H, TG_WARN, "card fonts missing: no on-screen card");
    if (bm_run_path(g_ovl, sizeof g_ovl, TG_FILE_OVERLAY) < 0 || bm_run_path(g_ovl_lock, sizeof g_ovl_lock, TG_FILE_OVERLAY_LOCK) < 0) {
        g_ovl[0] = 0;                        /* no overlay: neither card nor dot */
        TG_LOG(H, TG_WARN, "no run folder: no on-screen message");
    }
}

static void note(void *mgr, int hz, int duty, int ms) { g_play_back(mgr, hz, duty, ms); }   /* blocks for the note */

void fb_sound(int choice, int ok) {
    if (choice == BM_SOUND_OFF) return;
    resolve(0);
    if (choice == BM_SOUND_CLICK) {
        if (g_play) g_play(0, ok ? TG_BM_SOUND_CLICK_WAV : TG_BM_SOUND_FAIL_WAV, false, 0);
        return;
    }
    void *mgr = choice == BM_SOUND_BEEP && g_buzzer ? g_buzzer() : NULL;
    if (!mgr) return;
    if (ok) {
        note(mgr, TG_BM_SOUND_BEEP_HZ, TG_BM_SOUND_BEEP_DUTY, TG_BM_SOUND_BEEP_MS);
        usleep(TG_BM_SOUND_BEEP_GAP_MS * 1000);
        note(mgr, TG_BM_SOUND_BEEP_HZ, TG_BM_SOUND_BEEP_DUTY, TG_BM_SOUND_BEEP_MS);
    } else note(mgr, TG_BM_SOUND_FAIL_HZ, TG_BM_SOUND_BEEP_DUTY, TG_BM_SOUND_FAIL_MS);
}

/* The theme's colors (run/ui/palette, as the tinkerglass console uses them), else the toolkit's
 * own; the card stays a little see-through so the picture behind shows. */
static void colors(bm_colors *c) {
    *c = (bm_colors){ .card = 0xe00b1315u, .edge = 0xff1e3f3du, .text = 0xffe8f1f1u, .muted = 0xffa3b5b7u,
                      .accent = 0xff5fd4c4u, .fail = 0xffe5534bu, .warn = 0xffffb020u };
    char path[256];
    tg_palette_file f;
    if (bm_run_path(path, sizeof path, TG_FILE_UI_PALETTE) < 0) return;
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    const ssize_t r = read(fd, &f, sizeof f);
    close(fd);
    if (r != (ssize_t)sizeof f || f.magic != TG_PALETTE_MAGIC) return;
    c->card = f.palette.color[TG_PAL_CARD];
    if ((c->card >> 24) > 0xe0) c->card = (c->card & 0xffffffu) | 0xe0000000u;
    c->edge = f.palette.color[TG_PAL_CARD_EDGE];
    c->text = f.palette.color[TG_PAL_TEXT];
    c->muted = f.palette.color[TG_PAL_MUTED];
    c->accent = f.palette.color[TG_PAL_ACCENT];
}

static int take_lock(void) {
    if (g_lock >= 0) return 0;
    g_lock = open(g_ovl_lock, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (g_lock < 0) return -1;
    for (int i = 0; i < TG_BM_CARD_LOCK_TRIES; i++) {
        if (flock(g_lock, LOCK_EX | LOCK_NB) == 0) {
            unlink(g_ovl);                    /* a previous writer's, e.g. after a crash */
            return 0;
        }
        usleep(TG_BM_CARD_LOCK_GAP_MS * 1000);   /* core.display looks with LOCK_SH for a moment */
    }
    close(g_lock);
    g_lock = -1;
    return -1;
}

static void hide(void) {
    unlink(g_ovl);
    if (g_map) { munmap(g_map, g_len); g_map = NULL; }
    if (g_lock >= 0) { close(g_lock); g_lock = -1; }   /* closing releases the lock */
    g_hide_at = -1;
}

/* px (w x h, premultiplied) at (x, y) on the screen, for show_ms: core.display draws it until
 * hide(). Takes px (freed here). */
static void show(uint32_t *px, int w, int h, int x, int y, int show_ms, int64_t now) {
    if (take_lock()) {
        if (!g_told_busy) TG_LOG(H, TG_INFO, "the overlay is another mod's now: no on-screen message");
        g_told_busy = 1;
        free(px);
        return;
    }
    g_told_busy = 0;
    /* a new frame is a new file, complete before it is renamed into place (core.display reads it) */
    char tmp[280];
    snprintf(tmp, sizeof tmp, "%s.new", g_ovl);
    const size_t len = sizeof(tg_popup_hdr) + (size_t)w * (size_t)h * 4;
    const int fd = open(tmp, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    tg_popup_hdr *m = MAP_FAILED;
    if (fd >= 0) {
        /* blocks reserved: a full run folder fails here, not as SIGBUS on a write to the map */
        if (posix_fallocate(fd, 0, (off_t)len) == 0) m = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
    }
    if (m == MAP_FAILED) {
        TG_LOG(H, TG_WARN, "cannot write the on-screen message: %s", strerror(errno));
        unlink(tmp);
        free(px);
        hide();
        return;
    }
    *m = (tg_popup_hdr){ .magic = TG_POPUP_MAGIC, .x = x, .y = y, .w = w, .h = h };
    tg_popup_write_card(m, px, w, 1);
    free(px);
    if (rename(tmp, g_ovl) < 0) {
        munmap(m, len);
        unlink(tmp);
        hide();
        return;
    }
    if (g_map) munmap(g_map, g_len);
    g_map = m;
    g_len = len;
    g_hide_at = now + show_ms;
}

void fb_card(int position, int kind, const char *line1, const char *line2, int show_ms, int64_t now) {
    if (!g_fonts || !g_ovl[0]) return;
    int w, h;
    bm_card_size(&g_title, &g_body, line1, line2, &w, &h);
    uint32_t *px = malloc((size_t)w * (size_t)h * 4);
    if (!px) return;
    bm_colors col;
    colors(&col);
    bm_card_draw(px, w, h, &col, kind, &g_title, &g_body, line1, line2);
    int x, y;
    bm_card_place(position, w, h, TG_SCREEN_W, TG_SCREEN_H, TG_BM_CARD_TOP_Y, TG_BM_CARD_BOTTOM_GAP, &x, &y);
    show(px, w, h, x, y, show_ms, now);
}

void fb_dot(int kind, int64_t now) {
    if (!g_ovl[0]) return;
    bm_colors col;
    colors(&col);
    const int d = TG_BM_DOT_D, s = bm_dot_size(d), left = TG_BM_DOT_X - s / 2;
    const char *word = kind == BM_CARD_FAIL ? "Not saved" : "Bookmark";
    int w = s, h = s;
    if (g_label_ok) {
        bm_dot_label_size(d, &g_label, word, TG_BM_DOT_LABEL_X - TG_BM_DOT_X, &w, &h);
        if (left + w > TG_SCREEN_W - TG_BM_DOT_EDGE_GAP) w = h = s;   /* no room: the dot alone */
    }
    uint32_t *px = malloc((size_t)w * (size_t)h * 4);
    if (!px) return;
    if (w > s) bm_dot_label_draw(px, w, h, d, &col, kind, &g_label, word, TG_BM_DOT_LABEL_X - TG_BM_DOT_X);
    else bm_dot_draw(px, d, &col, kind);
    show(px, w, h, left, TG_BM_DOT_Y - h / 2, TG_BM_DOT_SHOW_MS, now);
}

int64_t fb_step(int64_t now) {
    if (g_hide_at >= 0 && now >= g_hide_at) hide();
    return g_hide_at;
}
