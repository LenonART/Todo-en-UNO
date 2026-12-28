#pragma once
#include <stdint.h>
#include <stdio.h>
#include "../svc/firmware.h"
/* One ELF, two ways in, picked by the console's firmware before anything is sent.
 * Below 14.00 the game's code is open: every part is sent at once and goes in as in v22, the last one seen working on 13.60.
 * On 14.xx the game is looked at first, and the way of v31 is used. */
enum route { ROUTE_CLASSIC, ROUTE_14 };
static inline enum route route_for(uint32_t fw) { return fw >= FW_14 ? ROUTE_14 : ROUTE_CLASSIC; }
static inline const char *route_name(enum route r) { return r == ROUTE_14 ? "ruta 14.xx" : "ruta clasica"; }

/* What became of each part, for one short file that can be sent as it is. */
enum part { PART_DEBUG, PART_SPOTLESS, PART_FRAMEGEN, PART_RADIO, PART_GAME, PART_MENU, PARTS };
struct report { char head[96], part[PARTS][128]; };
static inline int report_text(const struct report *r, char *out, size_t n) {
    static const char *const name[PARTS] = { "debug NG", "Spotless", "generador", "radio", "juego", "mod menu" };
    int k = snprintf(out, n, "%s\n", r->head);
    for (int i = 0; i < PARTS && k > 0 && (size_t)k < n; i++)
        k += snprintf(out + k, n - (size_t)k, "%-9s : %s\n", name[i], r->part[i][0] ? r->part[i] : "aun nada");
    return k;
}
