/*
 * rec — DJI's recorder, only read: RecordManager's state and the files it writes to DCIM.
 *
 * As mods/analog/record.c does, the instance is the one DJI made (RecordManager::mInstance); the
 * mod never makes one, starts or stops anything. Without the symbols (another firmware) the
 * state is "unknown" and bookmarks still get their date and time. tg_sym finds them also where
 * the UI library is loaded RTLD_LOCAL (Goggles N3).
 *
 * Everything here runs on the worker. SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "bookmark.h"
#include "recseg.h"
#include "tg_sym.h"

static void **g_instance;
static int (*g_state)(void *);
static rs_state g_rs;
static int64_t g_next_scan, g_next_try, g_give_up;
static int64_t g_began_for = -1;             /* the g_rs.start g_began belongs to */
static time_t g_began;

/* The UI library may load after tg_mod_init (the N3 dlopens it), and tg_sym keeps no misses: the
 * worker looks again every few seconds, and says so once after a minute without it. */
static int resolve(int64_t now) {
    if (g_instance) return 1;
    if (now < g_next_try) return 0;
    g_next_try = now + 5000;
    void **inst = (void **)tg_sym(TG_BM_REC_SYM_INSTANCE);
    *(void **)&g_state = tg_sym(TG_BM_REC_SYM_STATE);
    if (inst && g_state) {
        g_instance = inst;
        TG_LOG(H, TG_INFO, "DJI's recorder found");
        return 1;
    }
    if (g_give_up && now >= g_give_up) {
        TG_LOG(H, TG_WARN, "DJI's recorder not found: bookmarks get the time but no file");
        g_give_up = 0;
    }
    return 0;
}

void rec_start(void) {
    const int64_t now = bm_now_ms();
    g_give_up = now + 60000;
    resolve(now);
}

int rec_available(void) { return g_instance != NULL; }

static int is_recording(const char *name) {
    static const char *const suffixes[] = TG_BM_REC_SUFFIXES;
    const size_t n = strlen(name), lp = strlen(TG_BM_REC_PREFIX);
    if (n <= lp || strncasecmp(name, TG_BM_REC_PREFIX, lp)) return 0;
    for (int i = 0; i < TG_BM_REC_SUFFIXES_COUNT; i++) {
        const size_t ls = strlen(suffixes[i]);
        if (n > lp + ls && !strcasecmp(name + n - ls, suffixes[i])) return 1;
    }
    return 0;
}

/* The newest of DJI's files written since `since`: DJI's names only grow ("100MEDIA/DJI_0042.MOV"),
 * so the greatest few names are looked at, newest first; a file from another camera (its name may
 * sort higher) is passed over by its time. "" none. */
#define TOP 6
static void newest(const char *sd_root, time_t since, char *out, size_t n) {
    char top[TOP][96] = { { 0 } }, dcim[240];
    out[0] = 0;
    snprintf(dcim, sizeof dcim, "%s/%s", sd_root, TG_BM_SD_DCIM);
    DIR *d = opendir(dcim);
    struct dirent *e, *f;
    while (d && (e = readdir(d))) {
        if (e->d_name[0] == '.' || strlen(e->d_name) > 23) continue;
        char dir[272];
        snprintf(dir, sizeof dir, "%s/%s", dcim, e->d_name);
        DIR *sub = opendir(dir);
        while (sub && (f = readdir(sub))) {
            if (!is_recording(f->d_name) || strlen(f->d_name) > 64) continue;
            char name[96];
            snprintf(name, sizeof name, "%s/%s", e->d_name, f->d_name);
            if (strcmp(name, top[TOP - 1]) <= 0) continue;
            int at = TOP - 1;                /* insert, greatest first */
            while (at > 0 && strcmp(name, top[at - 1]) > 0) { memcpy(top[at], top[at - 1], sizeof top[0]); at--; }
            memcpy(top[at], name, sizeof name);
        }
        if (sub) closedir(sub);
    }
    if (d) closedir(d);
    for (int i = 0; i < TOP && top[i][0]; i++) {
        char path[400];
        struct stat st;
        snprintf(path, sizeof path, "%s/%.95s", dcim, top[i]);
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_mtime >= since) {
            snprintf(out, n, "%.95s", top[i]);
            return;
        }
    }
}

void rec_step(const char *sd_root, int64_t now) {
    void *rm = resolve(now) ? *g_instance : NULL;
    if (!rm) return;                         /* DJI has not made it yet */
    rs_poll(&g_rs, g_state(rm), now);
    if (!g_rs.recording) { g_next_scan = 0; return; }
    if (!sd_root || now < g_next_scan) return;
    g_next_scan = now + TG_BM_REC_SCAN_MS;
    /* written since the start, by the wall clock now (it may have been set meanwhile); the file
     * system keeps times in whole seconds, some in two */
    const time_t since = time(NULL) - (time_t)((now - g_rs.start) / 1000) - 2;
    char name[96];
    newest(sd_root, since, name, sizeof name);
    rs_file_seen(&g_rs, name, now, TG_BM_REC_SCAN_MS);
}

void rec_locate(const char *sd_root, int64_t at, int64_t now, bm_entry *e) {
    if (!g_instance || !*g_instance) { e->rec = BM_REC_UNKNOWN; return; }
    g_next_scan = 0;                         /* a fresh look: the file may have just appeared */
    rec_step(sd_root, now);
    const char *name;
    int64_t file_ms, elapsed_ms;
    if (!rs_locate(&g_rs, at, &name, &file_ms, &elapsed_ms)) { e->rec = BM_REC_NO; return; }
    e->rec = BM_REC_YES;
    if (name[0]) snprintf(e->file, sizeof e->file, "%s/%s", TG_BM_SD_DCIM, name);
    e->file_ms = file_ms;
    e->elapsed_ms = elapsed_ms;
    e->start_known = g_rs.start_known;
    e->have_start = g_rs.start_known;
    /* The start's wall time is worked out once per recording: done at each bookmark, the
     * rounding of "now minus elapsed" moved airunit_began_by by a second between bookmarks. */
    if (g_began_for != g_rs.start) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        const int64_t wall_ms = (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
        g_began = (time_t)((wall_ms - (now - g_rs.start) + 500) / 1000);
        g_began_for = g_rs.start;
    }
    localtime_r(&g_began, &e->rec_tm);
}
