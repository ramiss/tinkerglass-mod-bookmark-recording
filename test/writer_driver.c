/* Host driver for writer.c: appends bookmarks to a card folder. stdin, one tab-separated
 * command per line:
 *   add <root> <rec yes|no>           appends a bookmark; answers "number <n>"
 * Log lines are printed as "log <level> <text>". Every answer ends with "--".
 * SPDX-License-Identifier: AGPL-3.0-or-later */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../writer.c"

static void say(char level, const char *component, const char *fmt, ...) {
    (void)component;
    va_list ap;
    va_start(ap, fmt);
    printf("log %c ", level);
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}

static const tg_host host = { .mod_id = "ramiss_bookmark_recording", .log = say };
const tg_host *H = &host;

int main(void) {
    char line[512];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char *cmd = strtok(line, "\t"), *root = strtok(NULL, "\t"), *rec = strtok(NULL, "\t");
        if (cmd && !strcmp(cmd, "add") && root && rec) {
            bm_entry e;
            memset(&e, 0, sizeof e);
            const time_t t = 1797948197; /* 2026-12-22 14:03:17 UTC */
            gmtime_r(&t, &e.tm);
            e.rec = !strcmp(rec, "yes") ? BM_REC_YES : BM_REC_NO;
            e.air = BM_REC_UNKNOWN;
            e.air_elapsed_ms = -1;
            if (e.rec == BM_REC_YES) {
                snprintf(e.file, sizeof e.file, "DCIM/100MEDIA/DJI_0042.MOV");
                e.file_ms = e.elapsed_ms = 205000;
                e.start_known = e.air_have_start = 1;
                const time_t s = t - 205;
                gmtime_r(&s, &e.air_tm);
            }
            const int r = writer_append(root, &e);
            if (r) printf("error %d\n", r);
            else printf("number %d\n", e.number);
        }
        printf("--\n");
        fflush(stdout);
    }
    return 0;
}
