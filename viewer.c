/*
 * viewer — View Bookmarks: the bookmarks on the SD card in a popup, newest first. OK on one
 * shows all of it; Back goes back to the console. Started from the mod's page in the console
 * (mod.json "menu").
 *
 * A program of its own, outside dji_glasses: it only reads the CSVs, and a crash ends it, not
 * DJI's UI. The files may have been edited by hand: bmlist.h reads what each line still holds.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "tg_ramiss_bookmark_recording_contract.h"
#define BL_RDBUF TG_BM_VIEW_READ_BYTES
#include "bmlist.h"
#include "sdcard.h"
#include "tg_contract.h"
#include "tg_request.h"
#include "tg_ui.h"

/* Memory: the CSVs are never held. Each bookmark listed costs where it starts (8 bytes), its file
 * (1) and its line in the pane (a tg_ui_item); only the rows around the selection are read and
 * formatted, TG_BM_VIEW_CACHE_ROWS of them, in slots by their place in the list. */
#define HALF ((TG_BM_VIEW_CACHE_ROWS - 1) / 2)   /* rows kept each side of the selection: more than a pane shows */
#define FILES (TG_BM_SD_OLD_MAX + 1)

typedef struct { int num; bl_layout L; } csv_t;   /* num: 0 bookmarks.csv, k bookmarks-old(-k).csv */

static char g_root[200];
static csv_t g_csv[FILES];
static int g_ncsv;
static long long *g_at;            /* where each listed bookmark starts, newest first */
static unsigned char *g_file;      /* and its g_csv */
static tg_ui_item *g_items;
static bl_row g_cache[TG_BM_VIEW_CACHE_ROWS];
static int g_cached[TG_BM_VIEW_CACHE_ROWS];      /* the list place in each slot, -1 none */
static bl_rd g_rd;
static int g_open = -1;            /* the g_csv g_rd reads */

static void csv_path(int num, char *out, size_t n) {
    if (num == 0) snprintf(out, n, "%s/%s", g_root, TG_BM_SD_CSV);
    else if (num == 1) snprintf(out, n, "%s/%s.csv", g_root, TG_BM_SD_OLD);
    else snprintf(out, n, "%s/%s-%d.csv", g_root, TG_BM_SD_OLD, num);
}

/* g_rd on one of the CSVs; 0 when it cannot be read */
static int open_csv(int f) {
    if (g_open == f) return 1;
    if (g_open >= 0) close(g_rd.fd);
    g_open = -1;
    char path[260];
    csv_path(g_csv[f].num, path, sizeof path);
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0) return 0;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) { close(fd); return 0; }
    bl_rd_fd(&g_rd, fd, (long long)st.st_size);
    g_open = f;
    return 1;
}

/* The bookmarks on the card, the newest TG_BM_VIEW_ROWS_MAX: the current file, then those set
 * aside for older columns, newest first (the writer names them bookmarks-old.csv, then -2, -3 ...).
 * Each file is read twice through the one buffer: counted, then where its kept rows start noted.
 * The count; *any: a CSV is there. */
static int index_csvs(int *any) {
    int count[FILES];
    long long total = 0;
    for (int num = 0; num <= TG_BM_SD_OLD_MAX; num = num == 0 ? TG_BM_SD_OLD_MAX : num - 1) {
        g_csv[g_ncsv].num = num;
        if (open_csv(g_ncsv)) {
            *any = 1;
            const long long from = g_rd.size > TG_BM_VIEW_SCAN_BYTES ? g_rd.size - TG_BM_VIEW_SCAN_BYTES : 0;
            bl_layout_of(&g_rd, &g_csv[g_ncsv].L, from);
            count[g_ncsv] = bl_scan(&g_rd, &g_csv[g_ncsv].L, NULL, 0, 0);
            total += count[g_ncsv];
            g_ncsv++;
            if (total >= TG_BM_VIEW_ROWS_MAX) break;
        }
        if (num == 1) break;
    }
    const int n = total < TG_BM_VIEW_ROWS_MAX ? (int)total : TG_BM_VIEW_ROWS_MAX;
    if (!n) return 0;
    g_at = malloc((size_t)n * sizeof *g_at);
    g_file = malloc((size_t)n);
    g_items = calloc((size_t)n + 1, sizeof *g_items);
    if (!g_at || !g_file || !g_items) return -1;
    int k = 0;
    for (int f = 0; f < g_ncsv && k < n; f++) {
        const int keep = count[f] < n - k ? count[f] : n - k;
        if (!keep || !open_csv(f)) continue;
        const int got = bl_scan(&g_rd, &g_csv[f].L, g_at + k, count[f] - keep, keep);
        int kept = got - (count[f] - keep);                                    /* the file may have changed */
        if (kept > keep) kept = keep;
        if (kept < 0) kept = 0;
        for (int lo = k, hi = k + kept - 1; lo < hi; lo++, hi--) {             /* file order -> newest first */
            const long long t = g_at[lo]; g_at[lo] = g_at[hi]; g_at[hi] = t;
        }
        for (int i = 0; i < kept; i++) g_file[k + i] = (unsigned char)f;
        k += kept;
    }
    return k;
}

/* the row at place i of the list, read from the card when it is not kept */
static const bl_row *row_at(int i) {
    bl_row *r = &g_cache[i % TG_BM_VIEW_CACHE_ROWS];
    if (g_cached[i % TG_BM_VIEW_CACHE_ROWS] == i) return r;
    if (open_csv(g_file[i])) bl_load(&g_rd, &g_csv[g_file[i]].L, g_at[i], r);
    else *r = (bl_row){ .kind = BL_TEST, .label = "Cannot read the SD card", .title = "Bookmark", .text = "The SD card could not be read." };
    g_cached[i % TG_BM_VIEW_CACHE_ROWS] = i;
    return r;
}

/* The console again, on the Mods list where it was, once this popup is gone: an app started from
 * the console closes it, and Back here means back there. core.menu starts it as it starts any app. */
static void back_to_console(void) {
    const char *by = getenv("TG_LAUNCHED_BY"), *run = getenv("TG_RUN_ROOT");
    if (!by || strcmp(by, "menu")) return;
    char prefix[300], path[TG_REQUEST_PATH];
    snprintf(prefix, sizeof prefix, "%s/%s", run && *run ? run : TG_PATH_RUN, TG_FILE_LAUNCH);
    if (tg_request_put(prefix, "bookmarks", "core.settings\n", 14, path, sizeof path) < 0)
        fprintf(stderr, "bookmarks: cannot reopen the console\n");
}

/* The pane draws a fixed-height row for each item and reads only those it shows, which end at the
 * selection: the rows within HALF of it are filled in, the others left blank. */
static void draw(tg_ui *ui, int n, int sel, const char *why, const char *count) {
    static tg_ui_item note;
    for (int i = 0; i < n; i++) {
        const int near = i >= sel - HALF && i <= sel + HALF;
        const bl_row *r = near ? row_at(i) : NULL;
        g_items[i] = (tg_ui_item){ .label = r ? r->label : "", .detail = r && r->detail[0] ? r->detail : NULL,
                                   .kind = TG_ITEM_SUBMENU,
                                   .dot = !r ? 0 : r->kind == BL_TEST ? TG_UI_DOT_AMBER
                                        : r->kind == BL_NO_FILE ? TG_UI_DOT_GREY : TG_UI_DOT_GREEN };
    }
    note = (tg_ui_item){ .label = why, .kind = TG_ITEM_NOTE };
    const tg_ui_tab tab = { .label = "Saved", .icon = TG_ICON_PICTURE, .value = count };
    const tg_ui_screen screen = { .tabs = &tab, .ntabs = 1, .tab = 0, .focus = 1,
                                  .head = { .title = "View Bookmarks", .status = "Newest first" },
                                  .items = n ? g_items : &note, .n = n ? n : 1, .sel = sel,
                                  .hint = "BACK  close" };
    tg_ui_pane(ui, &screen);
    tg_ui_present(ui);
}

int main(void) {
    char count[16] = "";
    const char *why = NULL;
    int n = 0, any = 0;
    for (int i = 0; i < TG_BM_VIEW_CACHE_ROWS; i++) g_cached[i] = -1;
    if (sd_find(g_root, sizeof g_root)) why = "No SD card (or it is lent to a PC over USB)";
    else if ((n = index_csvs(&any)) < 0) { n = 0; why = "Not enough memory to list the bookmarks"; }
    else if (!n) why = any ? "No bookmarks could be read from bookmarks.csv" : "No bookmarks yet";
    if (n) snprintf(count, sizeof count, "%d", n);

    tg_ui *ui = tg_ui_open_popup("ramiss_bookmark_recording");
    if (!ui) return 1;
    tg_ui_load_palette(ui);                  /* the console's theme */
    tg_ui_key_sounds(ui);
    int sel = 0, back = 0;
    for (;;) {
        draw(ui, n, sel, why, count);
        const int k = tg_ui_key(ui, -1);
        if (k == TG_UI_EXIT) break;
        if (k == TG_UI_BACK || k == TG_UI_LEFT) { back = 1; break; }
        if (k == TG_UI_UP && sel > 0) sel--;
        else if (k == TG_UI_DOWN && sel < n - 1) sel++;
        else if (k == TG_UI_OK && n) {
            const bl_row *r = row_at(sel);
            if (tg_ui_detail(ui, r->title, r->text, 0) < 0) break;
        }
    }
    tg_ui_close(ui);
    if (g_open >= 0) close(g_rd.fd);
    if (back) back_to_console();
    return 0;
}
