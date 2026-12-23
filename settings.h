/*
 * settings — the choices of mod.json's enum settings, in its order (test/settings.test.ts checks
 * both agree), and the gesture each one means.
 *
 * Header-only so a host test can drive it. SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef BM_SETTINGS_H
#define BM_SETTINGS_H

#include <string.h>

#include "gesture.h"

/* The keys by their contract names (tg_contract.h TG_KEY_*_CODE): the joystick's codes are
 * mirrored, so raw codes would be wrong for it. */
typedef struct { unsigned back, ok, up, down, left, right; } bm_keys;

static const char *const BM_GESTURES[] = {
    "Hold Back", "Double Back", "Triple Back", "Single Back", "Hold OK", "Hold Back + OK",
    "Hold joystick up", "Hold joystick down", "Hold joystick right",
};
#define BM_GESTURE_COUNT ((int)(sizeof BM_GESTURES / sizeof BM_GESTURES[0]))

enum { BM_SOUND_CLICK, BM_SOUND_BEEP, BM_SOUND_OFF };
static const char *const BM_SOUNDS[] = { "Click", "Double beep", "Off" };

/* The on-screen message. Green dot: the dot while recording, the card otherwise. */
enum { BM_MSG_DOT, BM_MSG_CARD, BM_MSG_IDLE_CARD, BM_MSG_OFF };
static const char *const BM_MESSAGES[] = { "Green dot", "Card", "Card when not recording", "Off" };

/* What the message is for a bookmark: the goggles' video records the screen, so while it may be
 * recording (an unknown recorder counts as recording) only a dot, or nothing, is shown */
enum { BM_SHOW_NONE, BM_SHOW_CARD, BM_SHOW_DOT };
static inline int bm_message_show(int message, int recording) {
    switch (message) {
    case BM_MSG_DOT: return recording ? BM_SHOW_DOT : BM_SHOW_CARD;
    case BM_MSG_CARD: return BM_SHOW_CARD;
    case BM_MSG_IDLE_CARD: return recording ? BM_SHOW_NONE : BM_SHOW_CARD;
    default: return BM_SHOW_NONE;
    }
}

enum { BM_POS_TOP, BM_POS_MIDDLE, BM_POS_BOTTOM };
static const char *const BM_POSITIONS[] = { "Top", "Middle", "Bottom" };

/* Index of `v` in `names`, else `fallback` (cfg_get already gives the default for an unknown
 * choice; this only guards a value older than the running mod). */
static inline int bm_choice(const char *const *names, int n, const char *v, int fallback) {
    for (int i = 0; v && i < n; i++)
        if (!strcmp(names[i], v)) return i;
    return fallback;
}

/* The gesture a choice means; 0 when the name is unknown (the first choice is then used). */
static inline int bm_gesture(const char *name, const bm_keys *k, int hold_ms, int window_ms, gs_cfg *out) {
    const int i = bm_choice(BM_GESTURES, BM_GESTURE_COUNT, name, -1);
    gs_cfg c = { .kind = GS_HOLD, .key = { k->back, 0 }, .presses = 1, .hold_ms = hold_ms, .window_ms = window_ms };
    switch (i) {
    case 1: c.kind = GS_PRESSES; c.presses = 2; break;
    case 2: c.kind = GS_PRESSES; c.presses = 3; break;
    case 3: c.kind = GS_PRESSES; c.presses = 1; break;
    case 4: c.key[0] = k->ok; break;
    case 5: c.kind = GS_CHORD; c.key[1] = k->ok; break;
    case 6: c.key[0] = k->up; break;
    case 7: c.key[0] = k->down; break;
    case 8: c.key[0] = k->right; break;
    default: break;   /* 0, Hold Back; or unknown */
    }
    *out = c;
    return i >= 0;
}

#endif
