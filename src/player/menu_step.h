#pragma once
#include <stdint.h>
/* When to send the Mod Menu (v0.2). Its loader works once, on an open session, and writes to fixed addresses without
 * looking at the game's version: so it is only sent to a game whose own data is the one it expects. Decisions only, no
 * console calls (tests/menu_step_test.c runs them on a PC). */
#define MENU_VERSION_WAIT_S 60    /* the game's data is in place long before this */
#define MENU_SESSION_S      10    /* the player's character has to be there this long without a gap */
#define MENU_FG_WAIT_S      300   /* the generator loads 25 s after the world and takes up to a minute */
#define MENU_FG_SETTLE_S    10    /* "done" already comes some 20 s after its module started */
#define MENU_FG_CLASSIC_S   30    /* below firmware 14.00: as in v22 */
#define MENU_CHECK_S        20    /* after sending */
#define MENU_OPEN_FG_WAIT_S 420   /* 01.003.001 without the generator's "done": the player may sit in menus */
enum menu_act { MENU_WAIT, MENU_SEND, MENU_OPEN_LEONIDA, MENU_OTHER_VERSION, MENU_LOADED, MENU_FAILED };
struct menu_seen {       /* one look at the game */
    int pid;             /* 0: closed */
    int version_ok;      /* 01.002.001, with the places the menu takes still untouched */
    int build_0103;      /* 01.003.001: the user's menu does not fit; Open Leonida has that version's addresses */
    int loaded;          /* the menu is in the game */
    int session;         /* the player's character exists */
    int wait_framegen;   /* the generator was launched for this start */
    uint64_t pad;        /* the game's controller-read pointer (only looked at) */
    int no_memory;       /* the menu's loader asked for memory and got none: it wrote nothing */
    int fg_done;         /* the generator's report of this start says it has finished */
    int classic;         /* firmware below 14.00 (route.h) */
};
struct menu_state { int pid, over, sent, tries; double t_open, t_session, t_sent, t_done; };

static inline enum menu_act menu_step(struct menu_state *s, const struct menu_seen *g, double now) {
    if (g->pid != s->pid) {
        struct menu_state fresh = {0};
        *s = fresh;
        s->pid = g->pid;
        s->t_open = now;
        s->t_session = s->t_done = -1;
    }
    if (!g->pid || s->over) return MENU_WAIT;
    const int settle = g->classic ? MENU_FG_CLASSIC_S : MENU_FG_SETTLE_S;
    if (g->loaded) { s->over = 1; return MENU_LOADED; }
    if (s->sent) {
        if (now - s->t_sent < MENU_CHECK_S) return MENU_WAIT;
        if (g->no_memory && ++s->tries < 3) {   /* nothing of the game was written: it can be asked again */
            s->sent = 0;
            s->t_session = now;   /* a moment before the next go */
            return MENU_WAIT;
        }
        s->over = 1;     /* never twice into the same game */
        return MENU_FAILED;
    }
    if (!g->version_ok) {
        if (now - s->t_open < MENU_VERSION_WAIT_S) return MENU_WAIT;
        if (g->build_0103 && g->wait_framegen) {   /* never both writing into the game at once */
            if (g->fg_done && s->t_done < 0) s->t_done = now;
            if (s->t_done < 0 ? now - s->t_open < MENU_OPEN_FG_WAIT_S : now - s->t_done < settle) return MENU_WAIT;
        }
        s->over = 1;
        return g->build_0103 ? MENU_OPEN_LEONIDA : MENU_OTHER_VERSION;
    }
    if (!g->session) { s->t_session = -1; return MENU_WAIT; }
    if (s->t_session < 0) s->t_session = now;
    if (now - s->t_session < MENU_SESSION_S) return MENU_WAIT;
    if (g->wait_framegen) {
        if (g->fg_done && s->t_done < 0) s->t_done = now;   /* its report, not only its first write, says when */
        if (s->t_done < 0 ? now - s->t_session < MENU_FG_WAIT_S : now - s->t_done < settle) return MENU_WAIT;
    }
    s->sent = 1;
    s->t_sent = now;
    return MENU_SEND;
}
