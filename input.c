/*
 * input — the buttons, read beside DJI's UI. Each reader of an evdev node gets every event, so
 * nothing is taken from the UI or from another mod; there is no grab.
 *
 * Reads go through syscall(), not read(): inside dji_glasses read() is core.display's key filter
 * (device/core/display/display.c), which would filter our events and share its key-down state
 * with ours. A press counts only where DJI's UI would not take it itself: not while its menu, a
 * panel, the quick bar or a dialog shows (run/display/ui_busy), not behind an app that hides the
 * UI or claims the key (the GUI lease), not under a tinkerglass popup.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "bookmark.h"

#define MAX_DEV 8

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static gs_cfg g_cfg;
static int g_enabled, g_dirty = 1;
static int g_ndev;
static int g_fd[MAX_DEV], g_n;          /* the input thread's after input_start */

/* every key the UI reads (contract keys): a press of one that is not the gesture's cancels it */
static const unsigned KEYS[] = {
    TG_KEY_BACK_CODE, TG_KEY_OK_CODE, TG_KEY_UP_CODE, TG_KEY_DOWN_CODE, TG_KEY_LEFT_CODE, TG_KEY_RIGHT_CODE,
};
#define NKEYS ((int)(sizeof KEYS / sizeof KEYS[0]))

void input_configure(const gs_cfg *c, int enabled) {
    pthread_mutex_lock(&g_mu);
    g_cfg = *c;
    g_enabled = enabled;
    g_dirty = 1;
    pthread_mutex_unlock(&g_mu);
}

int input_devices(void) { return __atomic_load_n(&g_ndev, __ATOMIC_RELAXED); }

static int watched(unsigned code) {
    for (int i = 0; i < NKEYS; i++)
        if (KEYS[i] == code) return 1;
    return 0;
}

static int has_keys(int fd) {
    unsigned long bits[KEY_MAX / (8 * sizeof(long)) + 1];
    memset(bits, 0, sizeof bits);
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof bits), bits) < 0) return 0;
    for (int i = 0; i < NKEYS; i++)
        if ((bits[KEYS[i] / (8 * sizeof(long))] >> (KEYS[i] % (8 * sizeof(long)))) & 1) return 1;
    return 0;
}

/* The evdev nodes with our keys, found by what they report (the contract names event0 and event3 on
 * the Goggles 3; the N3's are not known). */
static int scan(int *fd) {
    int n = 0;
    DIR *d = opendir(TG_PATH_INPUT_DIR);
    struct dirent *e;
    while (d && n < MAX_DEV && (e = readdir(d))) {
        if (strncmp(e->d_name, "event", 5)) continue;
        char path[300];
        snprintf(path, sizeof path, "%s/%s", TG_PATH_INPUT_DIR, e->d_name);
        const int f = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (f < 0) continue;
        if (!has_keys(f)) { close(f); continue; }
        fd[n++] = f;
    }
    if (d) closedir(d);
    return n;
}

static int file_text(const char *name, char *b, size_t n) {
    char p[256];
    b[0] = 0;
    if (bm_run_path(p, sizeof p, name) < 0) return -1;
    const int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    const ssize_t r = pread(fd, b, n - 1, 0);
    close(fd);
    b[r > 0 ? r : 0] = 0;
    return r > 0 ? 0 : -1;
}

/* An app's GUI lease (docs/mods.md): applied, it hides the UI at alpha=0 and takes every key, or
 * shows it and takes the keys it names. "<pid> [alpha=N] [keys=C,C...]" */
static int lease_takes(unsigned code) {
    char b[160];
    if (file_text(TG_FILE_GUI_HIDDEN, b, sizeof b)) return 0;   /* no lease applied */
    const char *a = strstr(b, "alpha=");
    if (!a || atoi(a + 6) == 0) return 1;
    if (file_text(TG_FILE_GUI_HIDE, b, sizeof b)) return 0;
    const char *k = strstr(b, "keys=");
    for (const char *c = k ? k + 5 : NULL; c && *c >= '0' && *c <= '9';) {
        char *end;
        if (strtoul(c, &end, 10) == code) return 1;
        c = *end == ',' ? end + 1 : NULL;
    }
    return 0;
}

static int ui_takes(unsigned code) {
    char p[256];
    if (bm_run_path(p, sizeof p, TG_FILE_UI_BUSY) >= 0 && access(p, F_OK) == 0) return 1;
    if (lease_takes(code)) return 1;
    return bm_run_path(p, sizeof p, TG_FILE_POPUP_LOCK) >= 0 && bm_lock_held(p);
}

static void *run(void *arg) {
    (void)arg;
    gs_state g;
    memset(&g, 0, sizeof g);
    int enabled = 0, warned = 0;
    int64_t next_scan = 0;
    for (;;) {
        int64_t now = bm_now_ms();
        pthread_mutex_lock(&g_mu);
        if (g_dirty) { gs_reset(&g, &g_cfg); enabled = g_enabled; g_dirty = 0; }
        pthread_mutex_unlock(&g_mu);
        if (!g_n && now >= next_scan) {
            g_n = scan(g_fd);
            __atomic_store_n(&g_ndev, g_n, __ATOMIC_RELAXED);
            if (g_n) { TG_LOG(H, TG_INFO, "buttons: %d input device%s", g_n, g_n == 1 ? "" : "s"); warned = 0; }
            else if (!warned) { TG_LOG(H, TG_WARN, "no input device with the goggles' buttons; looking again"); warned = 1; }
            next_scan = now + TG_BM_INPUT_RESCAN_MS;
        }
        int timeout = g_n ? 1000 : TG_BM_INPUT_RESCAN_MS;   /* a new setting waits at most this */
        const int64_t due = gs_deadline(&g);
        if (due >= 0) timeout = due <= now ? 0 : (due - now < timeout ? (int)(due - now) : timeout);
        struct pollfd p[MAX_DEV];
        for (int i = 0; i < g_n; i++) p[i] = (struct pollfd){ g_fd[i], POLLIN, 0 };
        const int r = poll(p, (nfds_t)g_n, timeout);
        int lost = 0;
        for (int i = 0; r > 0 && i < g_n; i++) {
            if (p[i].revents & (POLLERR | POLLHUP | POLLNVAL)) { lost = 1; continue; }
            if (!(p[i].revents & POLLIN)) continue;
            struct input_event ev[32];
            ssize_t got;
            while ((got = syscall(__NR_read, g_fd[i], ev, sizeof ev)) > 0) {
                const int64_t t = bm_now_ms();   /* the hold's deadline is on this clock too */
                for (size_t k = 0; k < (size_t)got / sizeof ev[0]; k++) {
                    const struct input_event *e = &ev[k];
                    if (e->type != EV_KEY || !watched(e->code)) continue;
                    if (e->value == 1 && ui_takes(e->code)) { gs_reset(&g, &g.cfg); continue; }   /* DJI's or an app's press */
                    int64_t from;
                    if (gs_key(&g, e->code, e->value, t, &from) && enabled && !ui_takes(e->code)) bm_request(from);
                }
            }
            if (got < 0 && errno != EAGAIN && errno != EINTR) lost = 1;
        }
        int64_t from;
        if (gs_tick(&g, bm_now_ms(), &from) && enabled && !ui_takes(g.cfg.key[0])) bm_request(from);
        if (lost) {                          /* a device went away: open them all again */
            for (int i = 0; i < g_n; i++) close(g_fd[i]);
            g_n = 0;
            __atomic_store_n(&g_ndev, 0, __ATOMIC_RELAXED);
            next_scan = bm_now_ms() + TG_BM_INPUT_RESCAN_MS;
            TG_LOG(H, TG_WARN, "an input device went away; looking again");
        }
    }
    return NULL;
}

void input_start(void) {
    g_n = scan(g_fd);
    __atomic_store_n(&g_ndev, g_n, __ATOMIC_RELAXED);
    if (!g_n) TG_LOG(H, TG_WARN, "no input device with the goggles' buttons yet");
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, run, NULL)) TG_LOG(H, TG_WARN, "no input thread: bookmarks are off");
    pthread_attr_destroy(&a);
}
