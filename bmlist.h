/*
 * bmlist — bookmarks.csv read back for the View Bookmarks list: its rows, newest first, as the
 * list and its detail view show them. Columns are found by the header's names, so a file from an
 * older version (fewer columns) reads too.
 *
 * The file may have been edited by hand or saved again by a spreadsheet, so every line is read
 * for whatever it still holds and nothing in it stops the others from showing:
 *   - a UTF-8 or UTF-16 byte order mark, UTF-16 itself (its zero bytes), CR LF, LF or CR alone;
 *   - ; or tab in place of , (a spreadsheet's regional CSV), spaces around fields;
 *   - header names in another case; no header at all (the current column order is assumed and
 *     its first line is a bookmark); the header repeated, blank lines, lines of empty cells;
 *   - a quoted cell over several lines, a quote never closed (it ends at the next line that
 *     starts like a bookmark, a digit), cells and lines too long (cut);
 *   - yes/no as Yes, TRUE, 1 ...; dates as 12/22/2026 or 2026/12/22; Windows paths;
 *   - cells missing: what is there is shown.
 *
 * Memory: the file is never held. One pass (bl_scan) notes where each bookmark starts, 8 bytes
 * apiece; a row is read again from there (bl_load) when it comes into view. Both read through
 * bl_rd, one buffer of BL_RDBUF bytes, and split lines the same way.
 *
 * Header-only so a host test can drive it. SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef BM_LIST_H
#define BM_LIST_H

#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { BL_VIDEO, BL_AIR, BL_NO_FILE, BL_TEST };   /* what a row points to */

typedef struct {
    int kind;
    char label[112];   /* "12-22-26  DJI_1465.MOV  00:00:06" */
    char detail[112];  /* "#9  21:34:31  air unit file began by 21:34:26" */
    char title[32];    /* "Bookmark #9" */
    char text[640];    /* the whole bookmark, one fact a line */
} bl_row;

enum { BL_DATE, BL_TIME, BL_NUMBER, BL_GREC, BL_GFILE, BL_OFFSET, BL_AT, BL_AREC, BL_ABEGAN, BL_NOTE, BL_COLS };
/* each column's names, the current one first; and its place in the current header (entry.h) */
static const char *const BL_NAMES[BL_COLS][3] = {
    { "date" }, { "time" }, { "number" }, { "goggles_recording" }, { "goggles_file" }, { "file_offset" },
    { "bookmarked_at", "bookmarked_time", "recording_elapsed" }, { "airunit_recording" }, { "airunit_began_by" },
    { "note" },
};
static const int BL_DEFAULT[BL_COLS] = { 0, 1, 3, 4, 5, 6, 7, 8, 9, 10 };

#define BL_FIELD 160
#define BL_FIELDS 32
#define BL_LINE 2048
#define BL_JOIN 8          /* the most lines one quoted cell may span */

static inline int bl_lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static inline int bl_eq(const char *a, const char *b) {
    for (; *a && bl_lower((unsigned char)*a) == bl_lower((unsigned char)*b); a++, b++) {}
    return !*a && !*b;
}

/* the separator a line uses: the most common of , ; and tab outside quotes */
static inline char bl_delim(const char *s) {
    int c = 0, sc = 0, t = 0, q = 0;
    for (; *s; s++) {
        if (*s == '"') q = !q;
        else if (!q) { c += *s == ','; sc += *s == ';'; t += *s == '\t'; }
    }
    return sc > c && sc >= t ? ';' : t > c && t > sc ? '\t' : ',';
}

/* One line into fields, unquoted ("a,""b" -> a,"b) and trimmed; the count */
static inline int bl_fields(const char *line, char f[][BL_FIELD], int max, char d) {
    int n = 0;
    while (n < max) {
        while (*line == ' ' || (*line == '\t' && d != '\t')) line++;
        char *o = f[n];
        size_t k = 0;
        if (*line == '"') {
            for (line++; *line; line++) {
                if (*line == '"') {
                    if (line[1] != '"') { line++; break; }
                    line++;
                }
                if (k + 1 < BL_FIELD) o[k++] = *line;
            }
        }
        for (; *line && *line != d; line++)                  /* unquoted, or after the closing quote */
            if (k + 1 < BL_FIELD) o[k++] = *line;
        while (k && (o[k - 1] == ' ' || o[k - 1] == '\t')) k--;
        o[k] = 0;
        n++;
        if (*line != d) break;
        line++;
    }
    return n;
}

/* Each column's place in a header line, -1 where it has none; 0 when the line is no header */
static inline int bl_columns(const char *header, char d, int col[BL_COLS]) {
    char f[BL_FIELDS][BL_FIELD];
    const int n = bl_fields(header, f, BL_FIELDS, d);
    int found = 0;
    for (int c = 0; c < BL_COLS; c++) {
        col[c] = -1;
        for (int i = 0; i < n && col[c] < 0; i++)
            for (int a = 0; a < 3 && BL_NAMES[c][a]; a++)
                if (bl_eq(f[i], BL_NAMES[c][a])) { col[c] = i; found++; break; }
    }
    return col[BL_DATE] >= 0 || found >= 2;
}

static inline int bl_yes(const char *v) { return bl_eq(v, "yes") || bl_eq(v, "y") || bl_eq(v, "true") || !strcmp(v, "1"); }
static inline int bl_no(const char *v) { return bl_eq(v, "no") || bl_eq(v, "n") || bl_eq(v, "false") || !strcmp(v, "0"); }

/* "2026-12-22", "2026/12/22", "12/22/2026", "22/12/26 0:00" ... -> "12-22-26"; anything else as it is */
static inline void bl_date(const char *d, char *out, size_t n) {
    int a, b, c, len = 0;
    char s1, s2;
    if (sscanf(d, "%d%c%d%c%d%n", &a, &s1, &b, &s2, &c, &len) == 5 && s1 == s2 && (s1 == '-' || s1 == '/' || s1 == '.') &&
        (d[len] == 0 || d[len] == ' ')) {
        int y, m, dd;
        if (a > 31) { y = a; m = b; dd = c; }             /* year first */
        else if (a > 12) { dd = a; m = b; y = c; }        /* day first, as much of the world writes it */
        else { m = a; dd = b; y = c; }                    /* month first */
        if (y >= 0 && m >= 1 && m <= 12 && dd >= 1 && dd <= 31) { snprintf(out, n, "%02d-%02d-%02d", m, dd, y % 100); return; }
    }
    snprintf(out, n, "%s", d);
}

/* "2026-12-22 21:34:26" -> "21:34:26" */
static inline const char *bl_clock(const char *v) {
    const char *sp = strrchr(v, ' ');
    return sp ? sp + 1 : v;
}

/* the non-empty ones of a, b, c, two spaces apart */
static inline void bl_join(char *out, size_t n, const char *a, const char *b, const char *c) {
    const char *p[3] = { a, b, c };
    size_t k = 0;
    out[0] = 0;
    for (int i = 0; i < 3; i++) {
        if (!p[i] || !p[i][0] || k >= n) continue;
        const int w = snprintf(out + k, n - k, "%s%s", k ? "  " : "", p[i]);
        k += w > 0 ? (size_t)w : 0;
    }
}

static inline void bl_row_of(char f[][BL_FIELD], int n, const int col[BL_COLS], bl_row *r) {
    const char *v[BL_COLS];
    for (int c = 0; c < BL_COLS; c++) v[c] = col[c] >= 0 && col[c] < n ? f[col[c]] : "";
    char date[48];
    bl_date(v[BL_DATE], date, sizeof date);
    const char *file = v[BL_GFILE];
    for (const char *p = file; *p; p++) if (*p == '/' || *p == '\\') file = p + 1;
    const int grec = bl_yes(v[BL_GREC]), gno = bl_no(v[BL_GREC]);
    const int arec = bl_yes(v[BL_AREC]), ano = bl_no(v[BL_AREC]);
    const char *at = v[BL_AT][0] ? v[BL_AT] : v[BL_OFFSET];

    if (file[0] && !gno) {                             /* a file named: shown, even with the state lost */
        r->kind = BL_VIDEO;
        bl_join(r->label, sizeof r->label, date, file, v[BL_OFFSET][0] ? v[BL_OFFSET] : at);
    } else if (arec) {
        r->kind = BL_AIR;
        bl_join(r->label, sizeof r->label, date, grec ? "Air unit" : "Air unit only", at);
    } else if (grec) {
        r->kind = BL_NO_FILE;
        bl_join(r->label, sizeof r->label, date, "File not found", at);
    } else {
        r->kind = BL_TEST;
        bl_join(r->label, sizeof r->label, date, gno ? "Test bookmark" : "Recording state unknown", NULL);
    }

    char num[24] = "", began[BL_FIELD + 32] = "";
    if (v[BL_NUMBER][0]) snprintf(num, sizeof num, "#%.20s", v[BL_NUMBER]);
    if (v[BL_ABEGAN][0]) snprintf(began, sizeof began, "air unit file began by %s", bl_clock(v[BL_ABEGAN]));
    bl_join(r->detail, sizeof r->detail, num, v[BL_TIME], began[0] ? began : v[BL_NOTE]);
    snprintf(r->title, sizeof r->title, "Bookmark%s%.20s", v[BL_NUMBER][0] ? " #" : "", v[BL_NUMBER]);

    size_t k = 0;
#define BL_ADD(...) do { if (k < sizeof r->text) { const int w = snprintf(r->text + k, sizeof r->text - k, __VA_ARGS__); \
                         k += w > 0 ? (size_t)w : 0; } } while (0)
    char when[BL_FIELD + 64];
    bl_join(when, sizeof when, date, v[BL_TIME], NULL);
    if (when[0]) BL_ADD("Date: %s\n", when);
    if (file[0] && !gno && v[BL_OFFSET][0]) BL_ADD("Goggles: %s at %s\n", v[BL_GFILE], v[BL_OFFSET]);
    else if (file[0] && !gno) BL_ADD("Goggles: %s\n", v[BL_GFILE]);
    else BL_ADD("Goggles: %s\n", grec ? "recording, file not found" : gno ? "not recording" : "recording state unknown");
    if (at[0]) BL_ADD("Time into the recording: %s\n", at);
    if (arec && v[BL_ABEGAN][0]) BL_ADD("Air unit: recording, its file began at or before %s\n", bl_clock(v[BL_ABEGAN]));
    else if (arec) BL_ADD("Air unit: recording\n");
    else if (ano) BL_ADD("Air unit: not recording\n");
    else if (v[BL_ABEGAN][0]) BL_ADD("Air unit: its file began at or before %s\n", bl_clock(v[BL_ABEGAN]));
    if (v[BL_NOTE][0]) BL_ADD("Note: %s\n", v[BL_NOTE]);
#undef BL_ADD
    k = strlen(r->text);
    if (k && r->text[k - 1] == '\n') r->text[k - 1] = 0;
}

/* a line that is a bookmark: something in it, and not the header again */
static inline int bl_is_row(char f[][BL_FIELD], int n, const int col[BL_COLS]) {
    if (bl_eq(f[0], "date") || (col[BL_DATE] >= 0 && col[BL_DATE] < n && bl_eq(f[col[BL_DATE]], "date"))) return 0;
    for (int i = 0; i < n; i++) if (f[i][0]) return 1;
    return 0;
}

/* ---- reading: a file (or, for tests, memory) through one buffer -------------------------- */

#ifndef BL_RDBUF
#define BL_RDBUF 16384
#endif
#define BL_AHEAD 256       /* the most a line end looks ahead (spaces before a bookmark's digit) */

typedef struct {
    int fd;                /* -1: the text is mem */
    const char *mem;
    long long size;
    long long base;        /* the file offset of buf[0] */
    size_t len;
    char buf[BL_RDBUF];
} bl_rd;

static inline void bl_rd_fd(bl_rd *r, int fd, long long size) { r->fd = fd; r->mem = NULL; r->size = size; r->base = 0; r->len = 0; }
static inline void bl_rd_mem(bl_rd *r, const char *mem, long long size) { r->fd = -1; r->mem = mem; r->size = size; r->base = 0; r->len = 0; }

/* the byte at `at`, -1 past the end */
static inline int bl_raw(bl_rd *r, long long at) {
    if (at < 0 || at >= r->size) return -1;
    if (r->fd < 0) return (unsigned char)r->mem[at];
    if (at < r->base || at >= r->base + (long long)r->len) {
        const long long back = BL_RDBUF / 4 < BL_AHEAD * 2 ? BL_RDBUF / 4 : BL_AHEAD * 2;
        r->base = at > back ? at - back : 0;                  /* keep what a look ahead came from */
        const ssize_t n = pread(r->fd, r->buf, sizeof r->buf, (off_t)r->base);
        r->len = n > 0 ? (size_t)n : 0;
        if (at >= r->base + (long long)r->len) return -1;
    }
    return (unsigned char)r->buf[at - r->base];
}

/* The character at *at, which moves past it. Zero bytes (UTF-16, damage) and byte order marks are
 * skipped, other control characters but line ends and tab read as spaces. -1 at the end. */
static inline int bl_get(bl_rd *r, long long *at) {
    for (;;) {
        const int c = bl_raw(r, *at);
        if (c < 0) return -1;
        (*at)++;
        if (!c) continue;
        if (c == 0xEF && bl_raw(r, *at) == 0xBB && bl_raw(r, *at + 1) == 0xBF) { *at += 2; continue; }
        if ((c == 0xFF || c == 0xFE) && *at <= 2) continue;            /* UTF-16's mark */
        return c < 0x20 && c != '\n' && c != '\r' && c != '\t' ? ' ' : c;
    }
}
static inline int bl_peek(bl_rd *r, long long at) { return bl_get(r, &at); }

/* whether the line at `at` begins like a bookmark: a digit (its date) after spaces */
static inline int bl_starts_row(bl_rd *r, long long at) {
    int c = ' ';
    for (int i = 0; i < BL_AHEAD && c == ' '; i++) c = bl_get(r, &at);
    return c >= '0' && c <= '9';
}

/* The line at *at into `line` (cut to fit, its end not included); *at moves to the next. 0 at the
 * end. A line ends at LF, CR LF or CR, but not inside a quoted cell: that goes on, the line end a
 * space, for up to BL_JOIN lines and never into a line that begins like a bookmark. */
static inline int bl_record(bl_rd *r, long long *at, char *line, size_t n, char d) {
    line[0] = 0;
    if (bl_peek(r, *at) < 0) return 0;
    size_t k = 0;
    int q = 0, joins = 0, start = 1;
    for (int c; (c = bl_get(r, at)) >= 0;) {
        if (c == '\r' && bl_peek(r, *at) == '\n') continue;
        if (c == '\n' || c == '\r') {
            if (!(q && joins < BL_JOIN && bl_peek(r, *at) >= 0 && !bl_starts_row(r, *at))) break;
            joins++;
            c = ' ';
        } else if (c == '"') {
            if (q && bl_peek(r, *at) == '"') { if (k + 1 < n) line[k++] = (char)c; bl_get(r, at); }   /* "" kept */
            else if (q) q = 0;
            else if (start) q = 1;                                         /* only a cell's first " quotes */
        }
        if (k + 1 < n) line[k++] = (char)c;
        start = c == d || (start && c == ' ');
    }
    line[k] = 0;
    return 1;
}

/* ---- a file's layout, its bookmarks found, one read back ---------------------------------- */

typedef struct {
    int col[BL_COLS];
    char d;                /* , ; or tab */
    long long body;        /* where the bookmarks start */
} bl_layout;

static char bl_line_buf[BL_LINE], bl_f[BL_FIELDS][BL_FIELD];   /* the list program is one thread */

/* The header's columns and separator, and where the bookmarks to read start: after the header,
 * or at the file's start when it names no columns (its first line is a bookmark), and no earlier
 * than the first whole line from `from` (a long file read from its end). */
static inline void bl_layout_of(bl_rd *r, bl_layout *L, long long from) {
    long long at = 0;
    bl_record(r, &at, bl_line_buf, sizeof bl_line_buf, ',');
    L->d = bl_delim(bl_line_buf);
    if (!bl_line_buf[0]) {                                  /* a blank first line: the next one says */
        long long next = at;
        char first[BL_LINE];
        if (bl_record(r, &next, first, sizeof first, ',')) L->d = bl_delim(first);
    }
    const int named = bl_line_buf[0] && bl_columns(bl_line_buf, L->d, L->col);
    if (!named) memcpy(L->col, BL_DEFAULT, sizeof L->col);
    L->body = named || !bl_line_buf[0] ? at : 0;
    if (from > L->body) {
        long long p = from;
        for (int c; (c = bl_get(r, &p)) >= 0 && c != '\n' && c != '\r';) {}
        L->body = p;
    }
}

/* Where each bookmark starts, in file order: the first `skip` passed over, the next up to `max`
 * into at[] (none when at is NULL). The number of bookmarks. */
static inline int bl_scan(bl_rd *r, const bl_layout *L, long long *at, int skip, int max) {
    int count = 0, kept = 0;
    for (long long p = L->body, from = p; bl_record(r, &p, bl_line_buf, sizeof bl_line_buf, L->d); from = p) {
        if (!bl_is_row(bl_f, bl_fields(bl_line_buf, bl_f, BL_FIELDS, L->d), L->col)) continue;
        if (at && count >= skip && kept < max) at[kept++] = from;
        count++;
    }
    return count;
}

/* the bookmark that starts at `at` */
static inline void bl_load(bl_rd *r, const bl_layout *L, long long at, bl_row *row) {
    bl_record(r, &at, bl_line_buf, sizeof bl_line_buf, L->d);
    bl_row_of(bl_f, bl_fields(bl_line_buf, bl_f, BL_FIELDS, L->d), L->col, row);
}

#endif
