/*
 * sdcard — the card's root: a writable mount at one of the contract's roots (the Goggles 3's is
 * DJI's /mnt/media_rw/sdcard0), else the first writable FAT/exFAT mount under the contract's
 * prefixes (for the N3, whose path is not known yet). Read from /proc/mounts each time: the card
 * may be taken out, or lent to a PC over USB, at any moment. Used by the preload and the viewer
 * program, so it needs nothing of the preload's.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "sdcard.h"
#include "tg_ramiss_bookmark_recording_contract.h"

/* /proc/mounts escapes a space in a path as \040 */
static void unescape(char *s) {
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '\\' && s[1] >= '0' && s[1] <= '3' && s[2] >= '0' && s[2] <= '7' && s[3] >= '0' && s[3] <= '7') {
            *o++ = (char)((s[1] - '0') * 64 + (s[2] - '0') * 8 + (s[3] - '0'));
            s += 3;
        } else *o++ = *s;
    }
    *o = 0;
}

typedef struct { char dir[160], type[16]; int rw; } mount_t;

static int mounts(mount_t *m, int max) {
    static char buf[16384];
    const int fd = open("/proc/mounts", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    size_t len = 0;
    ssize_t r;
    while (len < sizeof buf - 1 && (r = read(fd, buf + len, sizeof buf - 1 - len)) > 0) len += (size_t)r;
    close(fd);
    buf[len] = 0;
    int n = 0;
    for (char *save = NULL, *line = strtok_r(buf, "\n", &save); line && n < max; line = strtok_r(NULL, "\n", &save)) {
        char dev[128], dir[160], type[16], opts[128];
        if (sscanf(line, "%127s %159s %15s %127s", dev, dir, type, opts) != 4) continue;
        unescape(dir);
        snprintf(m[n].dir, sizeof m[n].dir, "%s", dir);
        snprintf(m[n].type, sizeof m[n].type, "%s", type);
        m[n].rw = !strncmp(opts, "rw", 2) && (opts[2] == ',' || !opts[2]);
        n++;
    }
    return n;
}

int sd_find(char *root, size_t n) {
    static const char *const roots[] = TG_BM_SD_ROOTS, *const prefixes[] = TG_BM_SD_MOUNT_PREFIXES,
                             *const types[] = TG_BM_SD_FS_TYPES;
    static mount_t m[96];                     /* the worker's only */
    const int k = mounts(m, 96);
    for (int r = 0; r < TG_BM_SD_ROOTS_COUNT; r++)
        for (int i = 0; i < k; i++)
            if (m[i].rw && !strcmp(m[i].dir, roots[r])) { snprintf(root, n, "%s", m[i].dir); return 0; }
    for (int i = 0; i < k; i++) {
        if (!m[i].rw) continue;
        int fs = 0, under = 0;
        for (int t = 0; t < TG_BM_SD_FS_TYPES_COUNT; t++) fs |= !strcmp(m[i].type, types[t]);
        for (int p = 0; p < TG_BM_SD_MOUNT_PREFIXES_COUNT; p++) under |= !strncmp(m[i].dir, prefixes[p], strlen(prefixes[p]));
        if (fs && under) { snprintf(root, n, "%s", m[i].dir); return 0; }
    }
    return -1;
}
