/* Host driver for entry.h and recseg.h. stdin, one tab-separated command per line:
 *   entry <rec yes|no|unknown> <file> <file_ms> <elapsed_ms> <start_known 0|1> <number>
 *         <local "YYYY-mm-dd HH:MM:SS"> <gmtoff s> [<air unit's file began by, local>]
 *         [<air unit yes|no|unknown, default unknown>] [<ms since the air unit began, default -1>]
 *                                     four lines: "csv <row>", "text <line>", "card <line>",
 *                                     "title <card title>|points" (or "|no video")
 *                                     (CRLF shown as \r\n)
 *   header                            the CSV header
 *   poll <state> <t> | seen <name> <t> <latency> | locate <at>
 *                                     recording state: locate answers "<name> <file_ms> <elapsed_ms>
 *                                     <start_known>", "- -1 <elapsed_ms> ..." without a file, or "off"
 * Every answer ends with "--". SPDX-License-Identifier: AGPL-3.0-or-later */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../entry.h"
#include "../recseg.h"

static void show(const char *tag, const char *s) {
    printf("%s ", tag);
    for (; *s; s++) {
        if (*s == '\r') printf("\\r");
        else if (*s == '\n') printf("\\n");
        else putchar(*s);
    }
    printf("\n");
}

static void local(const char *s, struct tm *tm) {
    memset(tm, 0, sizeof *tm);
    strptime(s, "%Y-%m-%d %H:%M:%S", tm);
}

int main(void) {
    char line[512];
    rs_state rs;
    memset(&rs, 0, sizeof rs);
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char *f[12] = { line };
        for (int i = 1; i < 12 && f[i - 1]; i++) {
            char *t = strchr(f[i - 1], '\t');
            if (t) { *t = 0; f[i] = t + 1; }
        }
        if (!strcmp(f[0], "entry") && f[8]) {
            bm_entry e;
            memset(&e, 0, sizeof e);
            e.rec = !strcmp(f[1], "yes") ? BM_REC_YES : !strcmp(f[1], "no") ? BM_REC_NO : BM_REC_UNKNOWN;
            snprintf(e.file, sizeof e.file, "%s", f[2]);
            e.file_ms = atoll(f[3]);
            e.elapsed_ms = atoll(f[4]);
            e.start_known = atoi(f[5]);
            e.number = atoi(f[6]);
            local(f[7], &e.tm);
            e.gmtoff = atol(f[8]);
            if (f[9] && f[9][0]) { local(f[9], &e.air_tm); e.air_have_start = 1; }
            e.air_elapsed_ms = f[11] && f[11][0] ? atoll(f[11]) : -1;
            e.air = f[10] && !strcmp(f[10], "yes") ? BM_REC_YES : f[10] && !strcmp(f[10], "no") ? BM_REC_NO : BM_REC_UNKNOWN;
            char out[1024];
            bm_csv_row(&e, out, sizeof out);
            show("csv", out);
            bm_text_line(&e, out, sizeof out);
            show("text", out);
            bm_card_line(&e, out, sizeof out);
            show("card", out);
            int points;
            const char *title = bm_card_title(&e, &points);
            printf("title %s|%s\n", title, points ? "points" : "no video");
        } else if (!strcmp(f[0], "header")) {
            show("header", BM_CSV_HEADER);
        } else if (!strcmp(f[0], "poll") && f[2]) {
            rs_poll(&rs, atoi(f[1]), atoll(f[2]));
        } else if (!strcmp(f[0], "seen") && f[3]) {
            rs_file_seen(&rs, f[1], atoll(f[2]), atoll(f[3]));
        } else if (!strcmp(f[0], "locate") && f[1]) {
            const char *name;
            int64_t fm, el;
            if (!rs_locate(&rs, atoll(f[1]), &name, &fm, &el)) printf("off\n");
            else printf("%s %lld %lld %d\n", name[0] ? name : "-", (long long)fm, (long long)el, rs.start_known);
        }
        printf("--\n");
        fflush(stdout);
    }
    return 0;
}
