/*
 * Bookmark Recording — a button gesture writes a bookmark of the moment to the SD card: the
 * date and time, the goggles' recording and the place in it, whether the O4 air unit records and
 * when its file had begun by. It works with either recording, or both.
 *
 * Three threads of ours, none of DJI's: input.c reads the buttons, the worker here polls the
 * recorder and does every file write, sound and card. Nothing is hooked: the mod only reads
 * DJI's recorder state and asks for sounds the way DJI's UI does.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#include "bookmark.h"
#include "card.h"
#include "settings.h"
#include "tg_status.h"

TG_MOD("ramiss_bookmark_recording");

const tg_host *H;
static char g_run_root[200], g_status_path[256];
static int g_wake = -1;
static int g_changed;             /* new settings: the worker rewrites the status */

int64_t bm_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

int bm_run_path(char *out, size_t n, const char *name) {
    if (!g_run_root[0]) return -1;
    const int k = snprintf(out, n, "%s/%s", g_run_root, name);
    return k > 0 && (size_t)k < n ? k : -1;
}

int bm_lock_held(const char *path) {
    struct stat st;
    if (stat(path, &st)) return 0;
    FILE *f = fopen("/proc/locks", "re");
    if (!f) return 0;
    char line[256];
    int held = 0;
    while (!held && fgets(line, sizeof line, f)) {
        char type[16], kind[16], mode[16];
        unsigned maj, min;
        unsigned long long ino;
        long pid;
        if (strstr(line, "->")) continue;          /* a waiter, not a holder */
        held = sscanf(line, "%*d: %15s %15s %15s %ld %x:%x:%llu", type, kind, mode, &pid, &maj, &min, &ino) == 7 &&
               !strcmp(type, "FLOCK") && !strcmp(mode, "WRITE") && pid != getpid() && ino == (unsigned long long)st.st_ino &&
               maj == major(st.st_dev) && min == minor(st.st_dev);
    }
    fclose(f);
    return held;
}

/* ---- settings ----------------------------------------------------------------------------- */

typedef struct {
    int enabled, when_idle, sound, message, position, hold_ms;
    char gesture[64];
} bm_settings;

static void settings_read(bm_settings *s) {
    static const char *const keys[] = { "enabled", "gesture", "hold_ms", "when_idle", "sound", "message", "flash_pos" };
    enum { N = sizeof keys / sizeof keys[0] };
    char v[N][64] = { { 0 } }, *out[N];
    for (int i = 0; i < N; i++) out[i] = v[i];
    if (H->cfg_get_many(NULL, N, keys, out, sizeof v[0]) < 0)      /* one revision; else one by one */
        for (int i = 0; i < N; i++) H->cfg_get(NULL, keys[i], v[i], sizeof v[i]);
    s->enabled = strcmp(v[0], "0") != 0;
    snprintf(s->gesture, sizeof s->gesture, "%s", v[1]);
    s->hold_ms = atoi(v[2]) > 0 ? atoi(v[2]) : 2000;
    s->when_idle = strcmp(v[3], "0") != 0;
    s->sound = bm_choice(BM_SOUNDS, 3, v[4], BM_SOUND_BEEP);
    s->message = bm_choice(BM_MESSAGES, 4, v[5], BM_MSG_DOT);
    s->position = bm_choice(BM_POSITIONS, 3, v[6], BM_POS_TOP);
}

static void settings_apply(void) {
    bm_settings s;
    settings_read(&s);
    const bm_keys k = { TG_KEY_BACK_CODE, TG_KEY_OK_CODE, TG_KEY_UP_CODE, TG_KEY_DOWN_CODE, TG_KEY_LEFT_CODE, TG_KEY_RIGHT_CODE };
    gs_cfg c;
    if (!bm_gesture(s.gesture, &k, s.hold_ms, TG_BM_INPUT_WINDOW_MS, &c))
        TG_LOG(H, TG_WARN, "unknown gesture \"%s\": Hold Back", s.gesture);
    input_configure(&c, s.enabled);
    const char *name = BM_GESTURES[bm_choice(BM_GESTURES, BM_GESTURE_COUNT, s.gesture, 0)];
    if (c.kind == GS_PRESSES) TG_LOG(H, TG_INFO, "%s, gesture %s", s.enabled ? "on" : "off", name);
    else TG_LOG(H, TG_INFO, "%s, gesture %s for %d ms", s.enabled ? "on" : "off", name, s.hold_ms);
}

/* ---- Home status: rewritten only when it changes (run/ is on flash) ----------------------- */

static int g_saved;               /* bookmarks written this session */
static char g_last[224];          /* the last one, or why it failed */
static int g_last_ok = 1;

static void status_write(void) {
    if (!g_status_path[0]) return;
    static char before[512];
    char text[512];
    bm_settings s;
    settings_read(&s);
    int n = tg_status_self(text, sizeof text);
    if (n < 0 || (size_t)n >= sizeof text) return;
    const char *tone, *value, *detail;
    char v[48];
    if (!s.enabled) { tone = "grey"; value = "Off"; detail = "Switch it on on this page"; }
    else if (!input_devices()) { tone = "amber"; value = "No buttons found"; detail = "Bookmarks cannot be made"; }
    else if (!g_last_ok) { tone = "amber"; value = "Not saved"; detail = g_last; }
    else if (g_saved) {
        snprintf(v, sizeof v, "%d bookmark%s", g_saved, g_saved == 1 ? "" : "s");
        tone = "green"; value = v; detail = g_last;
    } else { tone = "blue"; value = "Ready"; detail = s.gesture[0] ? s.gesture : BM_GESTURES[0]; }
    snprintf(text + n, sizeof text - n, "tone=%s\nvalue=%s\ndetail=%s\n", tone, value, detail);
    if (!strcmp(text, before)) return;
    if (tg_status_store(g_status_path, text) < 0) TG_LOG(H, TG_WARN, "cannot write %s", g_status_path);
    else snprintf(before, sizeof before, "%s", text);
}

/* ---- bookmarks ---------------------------------------------------------------------------- */

#define REQ_MAX 4
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static int64_t g_req[REQ_MAX];
static int g_nreq;

void bm_request(int64_t from) {
    pthread_mutex_lock(&g_mu);
    if (g_nreq == REQ_MAX) { memmove(g_req, g_req + 1, sizeof g_req[0] * (REQ_MAX - 1)); g_nreq--; }
    g_req[g_nreq++] = from;
    pthread_mutex_unlock(&g_mu);
    if (g_wake >= 0) eventfd_write(g_wake, 1);
}

/* The on-screen message the setting asks for, for a bookmark made while recording or not */
static void message(const bm_settings *s, int recording, int kind, const char *title, const char *line,
                    int show_ms, int64_t now) {
    switch (bm_message_show(s->message, recording)) {
    case BM_SHOW_CARD: fb_card(s->position, kind, title, line, show_ms, now); break;
    case BM_SHOW_DOT: fb_dot(kind, now); break;
    default: break;
    }
}

static void failed(const bm_settings *s, int recording, const char *why, int64_t now) {
    snprintf(g_last, sizeof g_last, "%s", why);
    g_last_ok = 0;
    TG_LOG(H, TG_WARN, "bookmark not saved: %s", why);
    if (s->sound != BM_SOUND_OFF) fb_sound(s->sound, 0);
    message(s, recording, BM_CARD_FAIL, "Bookmark not saved", why, TG_BM_CARD_SHOW_MS, now);
    status_write();
}

static void bookmark(int64_t from) {
    bm_settings s;
    settings_read(&s);
    if (!s.enabled) return;
    const int64_t now = bm_now_ms();
    bm_entry e;
    memset(&e, 0, sizeof e);
    const time_t wall = time(NULL) - (time_t)((now - from) / 1000);   /* the gesture's first press */
    localtime_r(&wall, &e.tm);
    e.gmtoff = e.tm.tm_gmtoff;
    char sd[200];
    const int have_sd = sd_find(sd, sizeof sd) == 0;
    rec_locate(have_sd ? sd : NULL, from, now, &e);
    /* in flight when either records: the small dot, not the card, is shown then */
    const int recording = e.rec != BM_REC_NO || e.air == BM_REC_YES;
    if (!recording && !s.when_idle) { failed(&s, 0, "Nothing recording", now); return; }
    if (!have_sd) { failed(&s, recording, "No SD card", now); return; }
    const int r = writer_append(sd, &e);
    if (r < 0) {
        char why[96];
        snprintf(why, sizeof why, "SD card: %s", strerror(-r));
        failed(&s, recording, why, now);
        return;
    }
    char line[192];
    bm_card_line(&e, line, sizeof line);
    TG_LOG(H, TG_INFO, "bookmark %s", line);
    if (s.sound != BM_SOUND_OFF) fb_sound(s.sound, 1);
    int points;
    const char *title = bm_card_title(&e, &points);
    message(&s, recording, points ? BM_CARD_OK : BM_CARD_WARN, title, line,
            recording ? TG_BM_CARD_SHOW_MS : TG_BM_CARD_TEST_SHOW_MS, now);   /* a test is read longer */
    snprintf(g_last, sizeof g_last, "Last: %s", line);
    g_last_ok = 1;
    g_saved++;
    status_write();
}

static void *worker(void *arg) {
    (void)arg;
    setpriority(PRIO_PROCESS, 0, 10);       /* this thread only (Linux): after DJI's own work */
    char sd[200] = "";
    int64_t next_poll = 0, next_sd = 0;
    int devices = -1;
    for (;;) {
        int64_t now = bm_now_ms();
        if (now >= next_sd) {               /* /proc/mounts: cheap, and the card may come and go */
            if (sd_find(sd, sizeof sd)) sd[0] = 0;
            next_sd = now + 2000;
            if (input_devices() != devices) { devices = input_devices(); status_write(); }
        }
        if (__atomic_exchange_n(&g_changed, 0, __ATOMIC_ACQ_REL)) status_write();
        if (now >= next_poll) {
            rec_step(sd[0] ? sd : NULL, now);
            next_poll = now + TG_BM_REC_POLL_MS;
        }
        int64_t req[REQ_MAX];
        pthread_mutex_lock(&g_mu);
        const int n = g_nreq;
        memcpy(req, g_req, sizeof req[0] * n);
        g_nreq = 0;
        pthread_mutex_unlock(&g_mu);
        for (int i = 0; i < n; i++) bookmark(req[i]);
        now = bm_now_ms();
        int64_t until = next_poll;
        const int64_t hide = fb_step(now);
        if (hide >= 0 && hide < until) until = hide;
        struct pollfd p = { g_wake, POLLIN, 0 };
        if (poll(&p, 1, until > now ? (int)(until - now) : 0) > 0) {
            eventfd_t v;
            eventfd_read(g_wake, &v);
        }
    }
    return NULL;
}

/* ---- the loader's calls ------------------------------------------------------------------- */

__attribute__((visibility("default"))) void tg_mod_changed(int what) {
    if (!(what & TG_CHANGED_CONFIG) || !H) return;
    settings_apply();
    __atomic_store_n(&g_changed, 1, __ATOMIC_RELEASE);
    if (g_wake >= 0) eventfd_write(g_wake, 1);   /* the worker rewrites the status */
}

__attribute__((visibility("default"))) int tg_mod_init(const tg_host *host) {
    H = host;
    char run[200];
    if (H->path(TG_PATH_KIND_RUN, NULL, run, sizeof run) > 0) {
        snprintf(g_status_path, sizeof g_status_path, "%s/" TG_HOME_STATUS, run);
        char *slash = strrchr(run, '/');
        if (slash && slash != run) { *slash = 0; snprintf(g_run_root, sizeof g_run_root, "%s", run); }
    }
    if (!g_run_root[0]) TG_LOG(H, TG_WARN, "no run folder: no on-screen card, and gestures count in menus too");
    rec_start();
    fb_start();
    settings_apply();
    input_start();                           /* finds the buttons before the worker's first status */
    g_wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (g_wake < 0 || pthread_create(&t, &a, worker, NULL)) {
        pthread_attr_destroy(&a);
        TG_LOG(H, TG_WARN, "no worker thread: bookmarks are off");
        return 0;                            /* harmless: the UI runs as without the mod */
    }
    pthread_attr_destroy(&a);
    return 0;
}
