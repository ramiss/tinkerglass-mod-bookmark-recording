/* bookmark — the parts of the mod and what they share. SPDX-License-Identifier: AGPL-3.0-or-later */
#ifndef BM_BOOKMARK_H
#define BM_BOOKMARK_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "tg.h"
#include "tg_ramiss_bookmark_recording_contract.h"
#include "entry.h"
#include "gesture.h"

extern const tg_host *H;

int64_t bm_now_ms(void);                         /* CLOCK_MONOTONIC */
/* <run root>/<name> (tg_contract.h TG_FILE_*): run/<id>'s parent, as the loader gives it */
int bm_run_path(char *out, size_t n, const char *name);
/* 1 while another process holds LOCK_EX on `path`, read from /proc/locks: a look that takes no
 * lock, so it can never make the owner's own flock fail */
int bm_lock_held(const char *path);

/* input.c: a thread reading the buttons. bm_request() runs on it when the gesture completes, with
 * the monotonic time of the gesture's first press. */
void input_start(void);
void input_configure(const gs_cfg *c, int enabled);
int input_devices(void);                         /* input devices with our keys open now */
void bm_request(int64_t from);

/* rec.c: DJI's recorder. rec_step on the worker every TG_BM_REC_POLL_MS. */
void rec_start(void);
int rec_available(void);                         /* its symbols were found */
void rec_step(const char *sd_root, int64_t now);
/* The recordings at monotonic time `at`: e->rec, file, file_ms, elapsed_ms, start_known; e->air, air_tm */
void rec_locate(const char *sd_root, int64_t at, int64_t now, bm_entry *e);

/* sdcard.c: the mounted, writable card's root. 0 found. */
int sd_find(char *root, size_t n);

/* writer.c: append e to both files on the card, numbering it (e->number). 0, or -errno. */
int writer_append(const char *root, bm_entry *e);

/* feedback.c: sound and the on-screen card, on the worker. */
void fb_start(void);
void fb_sound(int choice, int ok);
void fb_card(int position, int kind, const char *line1, const char *line2, int show_ms, int64_t now);
void fb_dot(int kind, int64_t now);           /* the Green dot message, above DJI's REC dot */
int64_t fb_step(int64_t now);                    /* hides the card when due; its deadline, or -1 */

#endif
