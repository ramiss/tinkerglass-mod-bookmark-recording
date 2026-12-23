/*
 * sdcard — the SD card's root, for the preload and the bookmark viewer alike.
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef BM_SDCARD_H
#define BM_SDCARD_H

#include <stddef.h>

/* The card's root into `root`: 0, or -1 with no card (or the card lent to a PC over USB) */
int sd_find(char *root, size_t n);

#endif
