#pragma once
#include <stdio.h>
#include <string.h>
/* What Open Leonida's log (/data/openleonida/loader.log, one start) says so far. No console calls
 * (tests/menu_log_test.c runs it on a PC). */
enum menu_log { MENU_LOG_BUSY, MENU_LOG_IN, MENU_LOG_FAILED };
#define MENU_LOG_QUIET_S 45   /* its loader ends without a last word when a step fails */

/* The same for the generator's part for any game (ps5-fg-global.txt, started anew at each send). */
enum fg_any { FG_ANY_BUSY, FG_ANY_IN, FG_ANY_OUT };
static inline enum fg_any fg_any_read(const char *log) {
    static const char *const out[] = { "the module did not load", "the launch hook did not go in", "frame generation not loaded",
                                       "crash guard:", "a second copy (pid" };
    if (strstr(log, "frame generation loaded")) return FG_ANY_IN;
    for (size_t i = 0; i < sizeof out / sizeof *out; i++) if (strstr(log, out[i])) return FG_ANY_OUT;
    return FG_ANY_BUSY;
}

static inline enum menu_log menu_log_read(const char *log, int quiet_s, char *last, size_t n) {
    static const char *const over[] = { "nothing was written", "already running", "the game did not start",
                                        "timed out waiting for story mode", "game exited", "could not write the trampolines",
                                        "is empty again" };
    const char *line = "";
    size_t len = 0;
    for (const char *p = log; *p;) {
        size_t k = strcspn(p, "\r\n");
        if (k) line = p, len = k;
        p += k;
        p += strspn(p, "\r\n");
    }
    snprintf(last, n, "%.*s", (int)len, line);
    if (strstr(log, "sound in place")) return MENU_LOG_IN;
    for (size_t i = 0; i < sizeof over / sizeof *over; i++) if (strstr(log, over[i])) return MENU_LOG_FAILED;
    if (strstr(last, "giving it time to load") && quiet_s < 90) return MENU_LOG_BUSY;   /* it says nothing for up to a minute */
    if (strstr(last, "not in story mode yet")) return MENU_LOG_BUSY;   /* it waits up to half an hour for the player */
    return quiet_s >= MENU_LOG_QUIET_S ? MENU_LOG_FAILED : MENU_LOG_BUSY;
}
