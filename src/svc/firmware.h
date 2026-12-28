#pragma once
#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>
/* Firmware 14.xx. Two things change there: the SDK's start code ends a payload on a firmware it does not know (before
 * main, without a word), and the console can keep the game's code unreadable. Reading or writing such a page through
 * the kernel's direct map, which kernel_proc_copyout/copyin do when mdbg fails, can restart the console: so on 14.xx
 * the game's code is asked for once with mdbg only, before any part goes into the game. */
#define FW_14        0x14000000u
#define FW_KNOWN_END 0x14430000u   /* the bundled parts know up to 14.42 */

/* "14.42" from 0x1442xxxx */
static inline const char *fw_text(uint32_t fw, char out[8]) {
    snprintf(out, 8, "%x.%02x", (fw >> 24) & 0xffu, (fw >> 16) & 0xffu);
    return out;
}

enum fw_code {
    FW_CODE_UNKNOWN, FW_CODE_OPEN, FW_CODE_PROTECTED,
    FW_CODE_VERSION,     /* readable, but not a game version we have addresses for */
    FW_CODE_NO_WRITE,    /* readable, a write does not arrive */
    FW_CODE_CRASHED      /* the last write test never came back: not tried again */
};
/* UNKNOWN: the game's memory does not answer at all (starting, closing): ask again. */
enum fw_code fw_game_code(pid_t pid);
/* The whole test, for a start of the game that nothing of ours is in yet: every page of its code, then one write into
 * the unused end of its code, by the same way the parts write, undone at once. log has to be on disk when it returns:
 * each step is told before it is made. */
enum fw_code fw_game_try(pid_t pid, void (*log)(const char *));
#ifndef FW_TRY_FILE
#define FW_TRY_FILE "/data/mod menu/escritura-14.txt"   /* "empezada" while a write is on its way */
#endif

/* The game as the kernel has it: where it is loaded, its memory map's start, what mdbg answers. For the log; reads only. */
void fw_game_facts(pid_t pid, void (*log)(const char *));
/* 3 for 01.003.001, 2 for 01.002.001, 0 unknown. By mdbg alone. */
int fw_game_version(pid_t pid);
/* Where the game is loaded: 0x400000 on some consoles, anywhere on others. It says nothing about the
 * copy: what may go in is decided by whether the code can be read and written. */
intptr_t fw_game_base(pid_t pid);
#define FW_USUAL_BASE 0x400000   /* what the generator for GTA VI, Miami YTRadio and game.c are made for */
/* 1 when an earlier run ended with "bien" for the copy of the game that is on the console now: then nothing has to be
 * looked at first, and the parts may wait for the very next start. It counts as begun until fw_known_done, so a console
 * that went down with them inside is looked at again. */
int fw_known_copy(uint32_t fw, void (*log)(const char *));
void fw_known_begun(void);
void fw_known_done(void);

#ifndef FW_USE_FILE
#define FW_USE_FILE "/data/mod menu/entrada-14.txt"   /* "dentro" from the start that has the parts until it proved well */
#endif

/* What the launcher does with the game on 14.xx: nothing goes in until one start of the game was looked at. */
enum fw_act { FW_NOTHING, FW_TELL };
struct fw_gate {
    int pid, looked, open;   /* this start of the game: already decided, its code is readable */
    int armed;               /* the parts were sent before this start: they are in it */
    double since;
};
#define FW_SETTLE_S 15       /* the game maps its code first of all; no hurry */
#define FW_GIVE_UP_S 90
static inline int fw_gate_due(struct fw_gate *g, int pid, int armed, double now) {
    if (pid != g->pid) {
        g->pid = pid;
        g->looked = g->open = 0;
        g->armed = armed;
        g->since = now;
    }
    return pid > 0 && !g->looked && now - g->since >= FW_SETTLE_S;
}
static inline enum fw_act fw_gate_step(struct fw_gate *g, enum fw_code c, double now) {
    if (c == FW_CODE_UNKNOWN && now - g->since < FW_GIVE_UP_S) return FW_NOTHING;
    g->looked = 1;
    g->open = c == FW_CODE_OPEN;
    return FW_TELL;
}
/* on screen */
static inline const char *fw_code_text(enum fw_code c) {
    switch (c) {
    case FW_CODE_OPEN: return "se puede modificar";
    case FW_CODE_PROTECTED: return "copia protegida, su codigo no se deja leer";
    case FW_CODE_VERSION: return "version sin soporte, no lo toco";
    case FW_CODE_NO_WRITE: return "se lee pero no deja escribir, no lo toco";
    case FW_CODE_CRASHED: return "la prueba anterior se corto, no la repito";
    case FW_CODE_UNKNOWN: break;
    }
    return "sin respuesta, no lo toco";
}
/* the Mod Menu goes only into a start that the other parts were waiting for, and whose code is readable */
static inline int fw_gate_menu(const struct fw_gate *g, int pid) { return pid > 0 && g->pid == pid && g->looked && g->open && g->armed; }
