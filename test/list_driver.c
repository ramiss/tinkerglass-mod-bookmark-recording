/* Host driver for bmlist.h: stdin is a bookmarks.csv (its first line the header); argv[1] the
 * most rows to keep, argv[2] the offset to read from, argv[3] a file to read in place of stdin (stdin may hold zero bytes). One block per row, newest first:
 *   kind <video|air|nofile|test>
 *   label <label>
 *   detail <detail>
 *   title <title>
 *   text <text, line breaks as \n>
 * then "--". SPDX-License-Identifier: AGPL-3.0-or-later */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../bmlist.h"

static char in[1 << 20];
static long long at[1000];
static bl_row rows[1000];
static bl_rd rd;

int main(int argc, char **argv) {
    const size_t n = argc > 3 ? 0 : fread(in, 1, sizeof in, stdin);
    const int max = argc > 1 ? atoi(argv[1]) : 1000;
    const long long from = argc > 2 ? atoll(argv[2]) : 0;    /* as the viewer starts a long file */
    if (argc > 3) {                                          /* read from the file, as the viewer does */
        const int fd = open(argv[3], O_RDONLY);
        struct stat st;
        if (fd < 0 || fstat(fd, &st) < 0) return 2;
        bl_rd_fd(&rd, fd, (long long)st.st_size);
    } else bl_rd_mem(&rd, in, (long long)n);
    bl_layout L;
    bl_layout_of(&rd, &L, from);
    const int total = bl_scan(&rd, &L, NULL, 0, 0);          /* as the viewer: count, then keep the newest */
    const int keep = total < max ? total : max;
    bl_scan(&rd, &L, at, total - keep, keep);
    for (int i = 0; i < keep; i++) bl_load(&rd, &L, at[keep - 1 - i], &rows[i]);
    const int k = keep;
    static const char *const kinds[] = { "video", "air", "nofile", "test" };
    for (int i = 0; i < k; i++) {
        printf("kind %s\nlabel %s\ndetail %s\ntitle %s\ntext ", kinds[rows[i].kind], rows[i].label, rows[i].detail, rows[i].title);
        for (const char *t = rows[i].text; *t; t++) {
            if (*t == '\n') printf("\\n");
            else putchar(*t);
        }
        printf("\n--\n");
    }
    return 0;
}
