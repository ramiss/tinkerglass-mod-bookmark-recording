/*
 * recseg — where in DJI's recording a moment falls: the recording's start (from the recorder's
 * state) and the start of each file it writes. DJI splits a long recording into several files;
 * a new name among the files written since the start marks the next one.
 *
 * Times are CLOCK_MONOTONIC ms: the wall clock may be set while a recording runs (time sync).
 * Header-only so a host test can drive it. SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef BM_RECSEG_H
#define BM_RECSEG_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* RecordManager::getRecState's values (media_rec_record_status_e, mods/analog/record.c) */
enum { RS_IDLE = 1, RS_STARTING, RS_RECORDING, RS_STOPPING };

typedef struct {
    char name[96];           /* "100MEDIA/DJI_0042.MOV"; "" none */
    int64_t t0;
} rs_file;

typedef struct {
    int polled;              /* a state was seen before */
    int recording;
    int start_known;
    int64_t start;
    rs_file cur, prev;
} rs_state;

/* The recorder's state, polled. A recording counts from RECORDING until IDLE: STOPPING still
 * finishes its file. One already running at the first poll began at an unknown earlier time. */
static inline void rs_poll(rs_state *s, int state, int64_t now) {
    const int first = !s->polled;
    s->polled = 1;
    if (state == RS_RECORDING && !s->recording) {
        s->recording = 1;
        s->start = now;
        s->start_known = !first;
        s->cur.name[0] = s->prev.name[0] = 0;
    } else if (state == RS_IDLE || state == RS_STARTING) {
        s->recording = 0;
    }
}

/* The newest file of the recording as a scan found it, `latency` ms after it could have appeared
 * at the latest (the scan period): a new name began half a period before on average. */
static inline void rs_file_seen(rs_state *s, const char *name, int64_t now, int64_t latency) {
    if (!s->recording || !name[0] || !strcmp(name, s->cur.name)) return;
    if (s->cur.name[0] && strcmp(name, s->cur.name) < 0) return;   /* DJI's numbers only grow */
    s->prev = s->cur;
    int64_t t0 = s->cur.name[0] ? now - latency / 2 : s->start;
    if (t0 < s->start) t0 = s->start;
    if (s->cur.name[0] && t0 < s->cur.t0) t0 = s->cur.t0;
    snprintf(s->cur.name, sizeof s->cur.name, "%s", name);
    s->cur.t0 = t0;
}

/* The file `at` falls in, and its place there; 0 when not recording or no file is known. */
static inline int rs_locate(const rs_state *s, int64_t at, const char **name, int64_t *file_ms, int64_t *elapsed_ms) {
    if (!s->recording) return 0;
    *elapsed_ms = at > s->start ? at - s->start : 0;
    const rs_file *f = s->prev.name[0] && at < s->cur.t0 ? &s->prev : &s->cur;
    if (!f->name[0]) { *name = ""; *file_ms = -1; return 1; }
    *name = f->name;
    *file_ms = at > f->t0 ? at - f->t0 : 0;
    return 1;
}

#endif
