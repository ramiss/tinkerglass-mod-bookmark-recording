/*
 * entry — one bookmark as a CSV row, a line of text and the on-screen card's second line.
 *
 * Lines end in CRLF: the card is read on PCs, mostly Windows, and every tool takes CRLF.
 * Header-only so a host test can drive it. SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef BM_ENTRY_H
#define BM_ENTRY_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { BM_REC_NO, BM_REC_YES, BM_REC_UNKNOWN };

typedef struct {
    struct tm tm;            /* local time of the bookmark (the gesture's first press) */
    long gmtoff;             /* seconds east of UTC */
    int number;              /* 1 for the card's first bookmark */
    int rec;                 /* BM_REC_* */
    char file[128];          /* the goggles' recording, relative to the card's root; "" not found */
    int64_t file_ms;         /* the bookmark's place in that file; -1 unknown */
    int64_t elapsed_ms;      /* since the recording began; -1 unknown */
    int start_known;         /* 0: the recording ran before the mod started, the times are lower bounds */
    int have_start;          /* rec_tm is set */
    struct tm rec_tm;        /* local time the recording began */
} bm_entry;

#define BM_CSV_HEADER "date,time,utc_offset,number,goggles_recording,goggles_file,file_offset,bookmarked_at,airunit_began_by,note\r\n"

/* "HH:MM:SS", or "" for an unknown (negative) time */
static inline void bm_hms(int64_t ms, char *out, size_t n) {
    if (ms < 0) { if (n) out[0] = 0; return; }
    const int64_t s = ms / 1000;
    const int h = s / 3600 > 9999 ? 9999 : (int)(s / 3600);
    snprintf(out, n, "%02d:%02d:%02d", h, (int)(s / 60 % 60), (int)(s % 60));
}

/* "MM:SS" below an hour, else "H:MM:SS": the short form for the card */
static inline void bm_short_time(int64_t ms, char *out, size_t n) {
    const int64_t s = ms < 0 ? 0 : ms / 1000;
    const int h = s / 3600 > 9999 ? 9999 : (int)(s / 3600);
    if (!h) snprintf(out, n, "%02d:%02d", (int)(s / 60), (int)(s % 60));
    else snprintf(out, n, "%d:%02d:%02d", h, (int)(s / 60 % 60), (int)(s % 60));
}

static inline const char *bm_basename(const char *path) {
    const char *b = strrchr(path, '/');
    return b ? b + 1 : path;
}

/* The O4 air unit names a file after the time its recording began, by the goggles' clock. It
 * usually starts a few seconds before the goggles (seen: 1 to 7 s), so its file began at or before
 * the goggles' recording did: "YYYY-MM-DD HH:MM:SS", or "" without a start. The goggles cannot
 * read the air unit's name; tools/match_airunit.py finds the exact file from the bookmark's time. */
static inline void bm_air_began_by(const bm_entry *e, const char *fmt, char *out, size_t n) {
    if (!e->have_start || e->rec != BM_REC_YES) { if (n) out[0] = 0; return; }
    if (!strftime(out, n, fmt, &e->rec_tm) && n) out[0] = 0;
}

static inline const char *bm_note(const bm_entry *e) {
    if (e->rec == BM_REC_UNKNOWN) return "recording state unknown";
    if (e->rec == BM_REC_NO) return "goggles not recording";
    if (!e->file[0]) return "file not found";
    if (!e->start_known) return "recording began before the mod started: times are at least these";
    return "";
}

/* A CSV field: quoted when it holds a comma, a quote or a line break */
static inline size_t bm_csv_field(char *out, size_t n, const char *v) {
    if (!strpbrk(v, ",\"\r\n")) return (size_t)snprintf(out, n, "%s", v);
    size_t k = 0;
    if (k + 1 < n) out[k++] = '"';
    for (; *v && k + 2 < n; v++) {
        if (*v == '"') out[k++] = '"';
        out[k++] = *v;
    }
    if (k + 1 < n) out[k++] = '"';
    if (n) out[k < n ? k : n - 1] = 0;
    return k;
}

static inline void bm_utc_offset(long gmtoff, char *out, size_t n) {
    const long a = gmtoff < 0 ? -gmtoff : gmtoff;
    snprintf(out, n, "%c%02d:%02d", gmtoff < 0 ? '-' : '+', (int)(a / 3600 % 100), (int)(a / 60 % 60));
}

static inline int bm_csv_row(const bm_entry *e, char *out, size_t n) {
    char date[16], tod[16], off[16], fo[32], el[32], air[40], file[280], note[160];
    strftime(date, sizeof date, "%Y-%m-%d", &e->tm);
    strftime(tod, sizeof tod, "%H:%M:%S", &e->tm);
    bm_utc_offset(e->gmtoff, off, sizeof off);
    const int rec = e->rec == BM_REC_YES;
    bm_hms(rec && e->file[0] ? e->file_ms : -1, fo, sizeof fo);
    bm_hms(rec ? e->elapsed_ms : -1, el, sizeof el);
    bm_air_began_by(e, "%Y-%m-%d %H:%M:%S", air, sizeof air);
    bm_csv_field(file, sizeof file, rec ? e->file : "");
    bm_csv_field(note, sizeof note, bm_note(e));
    return snprintf(out, n, "%s,%s,%s,%d,%s,%s,%s,%s,%s,%s\r\n", date, tod, off, e->number,
                    e->rec == BM_REC_YES ? "yes" : e->rec == BM_REC_NO ? "no" : "unknown", file, fo, el, air, note);
}

static inline int bm_text_line(const bm_entry *e, char *out, size_t n) {
    char when[32], fo[32], el[32], air[40];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &e->tm);
    if (e->rec != BM_REC_YES || !e->file[0]) {
        const char *why = e->rec == BM_REC_YES ? "recording, file not found" : bm_note(e);
        return snprintf(out, n, "%s  #%d  %s\r\n", when, e->number, why);
    }
    bm_hms(e->file_ms, fo, sizeof fo);
    bm_hms(e->elapsed_ms, el, sizeof el);
    bm_air_began_by(e, "%H:%M:%S", air, sizeof air);
    const char *approx = e->start_known ? "" : "at least ";
    return snprintf(out, n, "%s  #%d  %s @ %s%s  (recording %s%s%s%s)\r\n", when, e->number, bm_basename(e->file),
                    approx, fo, approx, el, air[0] ? "; air unit file began at or before " : "", air);
}

/* The card's second line: "#3  DJI_0042.MOV  03:25" */
static inline void bm_card_line(const bm_entry *e, char *out, size_t n) {
    if (e->rec == BM_REC_YES && e->file[0]) {
        char t[32];
        bm_short_time(e->file_ms, t, sizeof t);
        snprintf(out, n, "#%d  %s  %s", e->number, bm_basename(e->file), t);
    } else
        snprintf(out, n, "#%d  %s", e->number, e->rec == BM_REC_YES ? "file not found"
                 : e->rec == BM_REC_NO ? "not recording: no video to mark" : bm_note(e));
}

/* The card's title, and whether the bookmark points into a video: a bookmark without one (the
 * goggles not recording, their recorder unknown, its file not found) is saved, but reads as a
 * test or a warning, not as a mark to find later */
static inline const char *bm_card_title(const bm_entry *e, int *points) {
    *points = e->rec == BM_REC_YES && e->file[0];
    return e->rec == BM_REC_NO ? "Test bookmark" : "Bookmark saved";
}

#endif
