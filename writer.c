/*
 * writer — appends a bookmark to bookmarks.csv and bookmarks.txt at the card's root, each with
 * O_APPEND and fsync: the goggles may lose power (a battery pulled) right after a bookmark.
 * The number continues from the CSV's rows or the text file's last bookmark, whichever is more,
 * found each time (the card may have been changed). A CSV whose header is not the current one
 * (columns from an older version) is renamed aside, so a new one starts with the current columns.
 *
 * Runs on the worker. SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bookmark.h"

/* the UTF-8 byte order mark a spreadsheet may put first ("CSV UTF-8"): 3, else 0 */
static size_t bom_len(const char *b, size_t n) {
    return n >= 3 && !memcmp(b, "\xEF\xBB\xBF", 3) ? 3 : 0;
}

/* data rows of the CSV: its lines but the header */
static int rows(const char *path) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    static char buf[65536];
    long total = 0, lines = 0;
    int first = 1, header = 0;
    ssize_t r;
    while (total < TG_BM_SD_COUNT_MAX && (r = read(fd, buf, sizeof buf)) > 0) {
        if (first) { header = !strncmp(buf + bom_len(buf, (size_t)r), "date,", 5); first = 0; }
        for (ssize_t i = 0; i < r; i++) lines += buf[i] == '\n';
        total += r;
    }
    close(fd);
    return (int)(lines - header);
}

/* the number of the text file's last bookmark ("2026-12-22 14:03:17  #3  ..."), 0 for none */
static int last_number(const char *path) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    char buf[1024];
    struct stat st;
    ssize_t r = -1;
    if (fstat(fd, &st) == 0) {
        const off_t at = st.st_size > (off_t)(sizeof buf - 1) ? st.st_size - (off_t)(sizeof buf - 1) : 0;
        r = pread(fd, buf, sizeof buf - 1, at);
    }
    close(fd);
    if (r <= 0) return 0;
    buf[r] = 0;
    while (r > 0 && (buf[r - 1] == '\n' || buf[r - 1] == '\r')) buf[--r] = 0;
    const char *line = strrchr(buf, '\n');
    line = line ? line + 1 : buf;
    const char *hash = strstr(line, "  #");
    if (!hash) return 0;
    const long n = strtol(hash + 3, NULL, 10);
    return n > 0 && n < 1000000 ? (int)n : 0;
}

/* 1: the CSV holds something and its first line is not the current header (a byte order mark before it is fine) */
static int stale_header(const char *path) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    char buf[sizeof BM_CSV_HEADER + 3];
    const ssize_t r = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (r <= 0) return 0;
    buf[r] = 0;
    const char *h = buf + bom_len(buf, (size_t)r);
    const size_t want = strcspn(BM_CSV_HEADER, "\r\n");
    return strncmp(h, BM_CSV_HEADER, want) || (h[want] != '\r' && h[want] != '\n');
}

/* renames an older CSV to the first free bookmarks-old.csv, bookmarks-old-2.csv, ... */
static void set_aside(const char *root, const char *csv) {
    char old[256];
    for (int i = 1; i <= TG_BM_SD_OLD_MAX; i++) {
        if (i == 1) snprintf(old, sizeof old, "%s/%s.csv", root, TG_BM_SD_OLD);
        else snprintf(old, sizeof old, "%s/%s-%d.csv", root, TG_BM_SD_OLD, i);
        if (access(old, F_OK) == 0) continue;
        if (rename(csv, old)) break;
        TG_LOG(H, TG_INFO, "%s had older columns: renamed to %s, a new one is started", TG_BM_SD_CSV, bm_basename(old));
        return;
    }
    TG_LOG(H, TG_WARN, "%s has older columns and could not be renamed: appending to it", TG_BM_SD_CSV);
}

static int write_all(int fd, const char *s, size_t n) {
    while (n) {
        const ssize_t w = write(fd, s, n);
        if (w < 0) { if (errno == EINTR) continue; return -errno; }
        s += w;
        n -= (size_t)w;
    }
    return 0;
}

static int append(const char *path, const char *header, const char *line) {
    const int fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return -errno;
    struct stat st;
    int r = 0;
    if (header && fstat(fd, &st) == 0 && st.st_size == 0) r = write_all(fd, header, strlen(header));
    if (!r) r = write_all(fd, line, strlen(line));
    if (!r && fsync(fd)) r = -errno;
    close(fd);
    return r;
}

int writer_append(const char *root, bm_entry *e) {
    char csv[256], txt[256], row[1024], line[1024];
    snprintf(csv, sizeof csv, "%s/%s", root, TG_BM_SD_CSV);
    snprintf(txt, sizeof txt, "%s/%s", root, TG_BM_SD_TEXT);
    if (stale_header(csv)) set_aside(root, csv);
    const int counted = rows(csv), last = last_number(txt);
    e->number = (counted > last ? counted : last) + 1;
    bm_csv_row(e, row, sizeof row);
    bm_text_line(e, line, sizeof line);
    int r = append(csv, BM_CSV_HEADER, row);
    if (r) return r;
    r = append(txt, NULL, line);
    if (r) TG_LOG(H, TG_WARN, "%s: %s (the CSV has the bookmark)", TG_BM_SD_TEXT, strerror(-r));
    return 0;
}
