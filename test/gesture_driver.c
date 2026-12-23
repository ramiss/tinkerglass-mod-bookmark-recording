/* Host driver for gesture.h and settings.h. stdin, one tab-separated command per line:
 *   gestures | sounds | positions | messages
 *                                     the choices, one per line
 *   show <message> <recording 0|1>   "none", "card" or "dot"
 *   use <gesture> <hold_ms> <window_ms>
 *                                     configure (unknown name: "unknown", Hold Back is used)
 *   key <name> <value> <t>            a key event: BACK OK UP DOWN LEFT RIGHT; "fire <from>" when done
 *   tick <t>                          "fire <from>" when a hold completes; "due <t>" or "idle" else
 * Every answer ends with "--". SPDX-License-Identifier: AGPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../settings.h"

/* Linux key codes as contract/device.json maps the goggles' buttons */
static const bm_keys K = { 158, 28, 108, 103, 106, 105 };

static unsigned code(const char *n) {
    if (!strcmp(n, "BACK")) return K.back;
    if (!strcmp(n, "OK")) return K.ok;
    if (!strcmp(n, "UP")) return K.up;
    if (!strcmp(n, "DOWN")) return K.down;
    if (!strcmp(n, "LEFT")) return K.left;
    if (!strcmp(n, "RIGHT")) return K.right;
    return 0;
}

int main(void) {
    char line[256];
    gs_state g;
    gs_cfg c;
    bm_gesture("Hold Back", &K, 2000, 500, &c);
    gs_reset(&g, &c);
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char *f[4] = { line, NULL, NULL, NULL };
        for (int i = 1; i < 4 && f[i - 1]; i++) {
            char *t = strchr(f[i - 1], '\t');
            if (t) { *t = 0; f[i] = t + 1; }
        }
        int64_t from = 0;
        if (!strcmp(f[0], "gestures")) for (int i = 0; i < BM_GESTURE_COUNT; i++) printf("%s\n", BM_GESTURES[i]);
        else if (!strcmp(f[0], "sounds")) for (int i = 0; i < 3; i++) printf("%s\n", BM_SOUNDS[i]);
        else if (!strcmp(f[0], "positions")) for (int i = 0; i < 3; i++) printf("%s\n", BM_POSITIONS[i]);
        else if (!strcmp(f[0], "messages")) for (int i = 0; i < 4; i++) printf("%s\n", BM_MESSAGES[i]);
        else if (!strcmp(f[0], "show") && f[2]) {
            static const char *const what[] = { "none", "card", "dot" };
            printf("%s\n", what[bm_message_show(bm_choice(BM_MESSAGES, 4, f[1], BM_MSG_DOT), atoi(f[2]))]);
        }
        else if (!strcmp(f[0], "use") && f[3]) {
            if (!bm_gesture(f[1], &K, atoi(f[2]), atoi(f[3]), &c)) printf("unknown\n");
            gs_reset(&g, &c);
        } else if (!strcmp(f[0], "key") && f[3]) {
            if (gs_key(&g, code(f[1]), atoi(f[2]), atoll(f[3]), &from)) printf("fire %lld\n", (long long)from);
        } else if (!strcmp(f[0], "tick") && f[1]) {
            if (gs_tick(&g, atoll(f[1]), &from)) printf("fire %lld\n", (long long)from);
            else if (gs_deadline(&g) >= 0) printf("due %lld\n", (long long)gs_deadline(&g));
            else printf("idle\n");
        }
        printf("--\n");
        fflush(stdout);
    }
    return 0;
}
