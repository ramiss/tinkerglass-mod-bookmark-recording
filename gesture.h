/*
 * gesture — a button gesture recognised from evdev key events: a key held, a chord of two keys
 * held, or a key pressed N times in a row.
 *
 * The goggles' keys report press (1), autorepeat (2) and release (0). Repeats are ignored: a
 * hold is timed from the press, so it fires at the same moment whether or not the kernel
 * repeats (a physical press lasts about 240 ms, contract/device.json keys_note). Any other
 * watched key pressed meanwhile cancels, so Back+OK never fires "hold Back" too.
 *
 * Header-only and free of device headers so a host test can drive it.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef BM_GESTURE_H
#define BM_GESTURE_H

#include <stdint.h>

enum { GS_HOLD, GS_CHORD, GS_PRESSES };

typedef struct {
    int kind;
    unsigned key[2];     /* key[1]: the chord's second key */
    int presses;         /* GS_PRESSES: how many */
    int64_t hold_ms;     /* GS_HOLD, GS_CHORD */
    int64_t window_ms;   /* GS_PRESSES: the longest gap from one press to the next, and the longest press */
} gs_cfg;

typedef struct {
    gs_cfg cfg;
    int down[2];
    int64_t t_down[2];
    int armed;           /* holding: a deadline runs */
    int64_t t_from;      /* the hold's or the series' first press: when the user meant the bookmark */
    int count;
    int64_t t_last;      /* the series' last press */
} gs_state;

static inline void gs_reset(gs_state *g, const gs_cfg *c) {
    *g = (gs_state){ .cfg = *c };
}

static inline int gs_slot(const gs_state *g, unsigned code) {
    if (code == g->cfg.key[0]) return 0;
    if (g->cfg.kind == GS_CHORD && code == g->cfg.key[1]) return 1;
    return -1;
}

/* Feed one key event of a watched key. Returns 1 when the gesture completes (GS_PRESSES fires on
 * its last press); *from gets the moment it began. Holds complete in gs_tick. */
static inline int gs_key(gs_state *g, unsigned code, int value, int64_t t, int64_t *from) {
    if (value == 2) return 0;
    const int s = gs_slot(g, code);
    if (s < 0) {                                   /* another key: no gesture of ours */
        if (value == 1) { g->armed = 0; g->count = 0; }
        return 0;
    }
    if (value == 0) {
        if (g->cfg.kind == GS_PRESSES && g->down[s] && t - g->t_down[s] > g->cfg.window_ms) g->count = 0;   /* a long press is no tap */
        g->down[s] = 0;
        g->armed = 0;
        return 0;
    }
    if (g->down[s]) return 0;                      /* a second press report without a release */
    g->down[s] = 1;
    g->t_down[s] = t;
    switch (g->cfg.kind) {
    case GS_HOLD:
        g->armed = 1;
        g->t_from = t;
        return 0;
    case GS_CHORD:
        if (g->down[0] && g->down[1]) { g->armed = 1; g->t_from = t; }
        return 0;
    default:
        if (g->count && t - g->t_last > g->cfg.window_ms) g->count = 0;
        if (!g->count) g->t_from = t;
        g->count++;
        g->t_last = t;
        if (g->count < g->cfg.presses) return 0;
        g->count = 0;
        if (from) *from = g->t_from;
        return 1;
    }
}

/* The time a hold completes, or -1 when none runs. */
static inline int64_t gs_deadline(const gs_state *g) {
    return g->armed ? g->t_from + g->cfg.hold_ms : -1;
}

/* Call when the deadline has passed. Returns 1 once per hold. */
static inline int gs_tick(gs_state *g, int64_t now, int64_t *from) {
    if (!g->armed || now < g->t_from + g->cfg.hold_ms) return 0;
    g->armed = 0;                                  /* the next hold needs a new press */
    if (from) *from = g->t_from;
    return 1;
}

#endif
