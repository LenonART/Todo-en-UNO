/* menu_dbg.c - LenonART, 2026-12-26 (Todo en UNO v6). GPL-3.0-or-later.
 * The five requests the Mod Menu's loader makes of a debugger, answered by us. Through ps5debug-NG its requests for
 * memory came back empty on firmware 13.60 ("alloc failed" in mod_menu.log) and the game closed. Here: the game is read
 * and written with mdbg, protections are set in the kernel, and memory is the game's own mmap, called with ptrace
 * (remote_call.inc). The wire format is ps5debug's (command, 12-byte header, status words with their bits swapped). */
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <ps5/kernel.h>
#include <ps5/mdbg.h>
#include "menu_dbg.h"
#include "remote_call.inc"
#ifndef PT_STEP
#define PT_STEP 9
#endif

#define OK_WIRE    0x80000000u
#define ERR_WIRE   0xF0000001u
#define PIECE      0x10000u
#define LOW_HINT   0x4000u      /* where the loader's earlier successful runs had their pieces */
#define LOW_MAX    (1u << 20)   /* image, jump pad, scratch; the clips go anywhere */
#define ALLOC_MAX  (32u << 20)   /* the header and footer clips are a few MB each */

static void (*g_say)(const char *);
static volatile pid_t g_game;
static void say(const char *f, ...) {
    char m[200];
    va_list a;
    va_start(a, f);
    vsnprintf(m, sizeof m, f, a);
    va_end(a);
    if (g_say) g_say(m);
}

static int get(int fd, void *b, size_t n) {
    for (uint8_t *p = b; n;) {
        ssize_t k = read(fd, p, n);
        if (k <= 0) return -1;
        p += k, n -= (size_t)k;
    }
    return 0;
}
static int put(int fd, const void *b, size_t n) {
    for (const uint8_t *p = b; n;) {
        ssize_t k = write(fd, p, n);
        if (k <= 0) return -1;
        p += k, n -= (size_t)k;
    }
    return 0;
}
static int status(int fd, int ok) {
    const uint32_t w = ok ? OK_WIRE : ERR_WIRE;
    return put(fd, &w, 4);
}

/* Writing into the game. On firmware 13.60 mdbg_copyin failed (console logs, v11: every write), so the kernel's page
 * walk goes first; either way the bytes are read back before the write counts. Only for pages the game has: a page that
 * was never written has to be faulted in first (game_alloc does). 0 when the bytes are there. */
static int game_write(pid_t pid, uint64_t at, const void *src, size_t len) {
    static int said;
    static uint8_t back[PIECE];
    for (size_t o = 0; o < len;) {
        const size_t n = len - o < PIECE ? len - o : PIECE;
        const uint8_t *s = (const uint8_t *)src + o;
        int way = 0;
        for (int w = 1; w <= 2 && !way; w++) {
            const int r = w == 1 ? kernel_proc_copyin(pid, (void *)s, (intptr_t)(at + o), n)
                                 : mdbg_copyin(pid, s, (intptr_t)(at + o), n);
            if (!r && !mdbg_copyout(pid, (intptr_t)(at + o), back, n) && !memcmp(back, s, n)) way = w;
        }
        if (!way) return -1;
        if (!(said & (1 << way))) said |= 1 << way, say("writing the game with %s", way == 1 ? "the kernel's page walk" : "mdbg");
        o += n;
    }
    return 0;
}

static volatile int g_failed;
static uint64_t g_low = 0x4000u;   /* LOW_HINT: where the next low piece is asked for */
int vr_menu_dbg_failed(void) { return g_failed; }

/* One system call of the game, made by stepping one of its stopped threads over a `syscall` instruction of libkernel.
 * No stack is used. The thread's registers are put back. 0 and the result when the call succeeded. */
static int step_call(pid_t pid, pid_t tid, uint64_t gate, uint64_t nr, const uint64_t a[6], uint64_t *out) {
    struct reg old, now;
    int st = 0, r = -1;
    if (rc_ptrace(PT_GETREGS, tid, &old, 0)) return -1;
    now = old;
    now.r_rip = (int64_t)gate, now.r_rax = (int64_t)nr;
    now.r_rdi = (int64_t)a[0], now.r_rsi = (int64_t)a[1], now.r_rdx = (int64_t)a[2];
    now.r_r10 = (int64_t)a[3], now.r_r8 = (int64_t)a[4], now.r_r9 = (int64_t)a[5];
    if (rc_ptrace(PT_SETREGS, tid, &now, 0)) return -1;
    if (!rc_ptrace(PT_STEP, tid, (void *)1, 0) && waitpid(pid, &st, 0) == pid && WIFSTOPPED(st) &&
        !rc_ptrace(PT_GETREGS, tid, &now, 0) && (uint64_t)now.r_rip == gate + 2 && !(now.r_rflags & 1)) {
        *out = (uint64_t)now.r_rax;
        r = 0;
    }
    (void)rc_ptrace(PT_SETREGS, tid, &old, 0);
    return r;
}

/* mmap, then every page of it written once by the game itself (clock_gettime puts 16 bytes there): an untouched page
 * has nothing behind it to write into. The thread used is one that has just come back from a system call of its own
 * (PT_TO_SCX): its registers are then exactly its user state and can be put back. A thread taken while it sleeps inside
 * the kernel gets that system call's result overwritten, and the game dies (v11 and v14b on the console). The other
 * threads stay suspended meanwhile. 0: done, -1: not possible here, -2: memory made but its pages not all touched. */
static int step_mmap(pid_t pid, const uint64_t a[6], uint64_t *out) {
    static const uint32_t lib[2] = {0x2001, 0x1};
    static pid_t lwp[4096];
    uint64_t f = 0, gate = 0;
    uint8_t code[64];
    for (int i = 0; i < 2 && !f; i++) f = (uint64_t)kernel_dynlib_dlsym(pid, lib[i], "getpid");
    if (!f || mdbg_copyout(pid, (intptr_t)f, code, sizeof code)) return -1;
    for (unsigned i = 0; i + 1 < sizeof code && !gate; i++)
        if (code[i] == 0x0f && code[i + 1] == 0x05) gate = f + i;
    if (!gate) return -1;
    if (rc_ptrace(PT_ATTACH, pid, NULL, 0)) { say("alloc: the game could not be attached"); return -1; }
    int st = 0, r = -1;
    pid_t tid = 0;
    if (waitpid(pid, &st, 0) == pid && WIFSTOPPED(st)) {
        int sig = 0;
        for (int k = 0; k < 16 && !tid; k++) {
            struct ptrace_lwpinfo in;
            if (rc_ptrace(PT_TO_SCX, pid, (void *)1, sig) || waitpid(pid, &st, 0) != pid || !WIFSTOPPED(st)) break;
            sig = WSTOPSIG(st) == SIGTRAP || WSTOPSIG(st) == SIGSTOP ? 0 : WSTOPSIG(st);   /* the game's own are passed on */
            if (!sig && !rc_ptrace(PT_LWPINFO, pid, &in, (int)sizeof in) && (in.pl_flags & PL_FLAG_SCX)) tid = in.pl_lwpid;
        }
    }
    if (tid) {
        const int n = rc_ptrace(PT_GETLWPLIST, pid, lwp, 4096);
        for (int i = 0; i < n; i++)
            if (lwp[i] != tid) (void)rc_ptrace(PT_SUSPEND, lwp[i], NULL, 0);
        if (!step_call(pid, tid, gate, 477 /* mmap */, a, out)) {
            r = 0;
            for (uint64_t o = 0; o < a[1] && !r; o += 0x4000) {
                const uint64_t t[6] = {0 /* CLOCK_REALTIME */, *out + o};
                uint64_t ret = 0;
                if (step_call(pid, tid, gate, 232 /* clock_gettime */, t, &ret)) r = -2;
            }
        }
        for (int i = 0; i < n; i++)
            if (lwp[i] != tid) (void)rc_ptrace(PT_RESUME, lwp[i], NULL, 0);
        say("alloc: at a system call's end: %s (%d threads)", r ? "not done" : "done", n);
    } else {
        say("alloc: no thread came out of a system call to call with");
    }
    (void)rc_ptrace(PT_DETACH, pid, (void *)1, 0);
    return r;
}

/* len bytes of the game's own memory, read and write; 0 when it could not be had */
static uint64_t game_alloc(pid_t pid, uint64_t hint, uint32_t len) {
    static const uint32_t lib[2] = {0x2001, 0x1};
    uint64_t fn = 0, at = 0;
    for (int i = 0; i < 2 && !fn; i++) fn = (uint64_t)kernel_dynlib_dlsym(pid, lib[i], "mmap");
    if (!fn) { say("alloc: mmap not found in the game"); return 0; }
    len = (len + 0x3fffu) & ~0x3fffu;
    const int low = !hint && len <= LOW_MAX;
    if (low) hint = g_low;   /* each one after the last: not every kernel searches upwards from a taken place */
    const uint64_t args[6] = {hint, len, 3 /* read, write */, 0x1002 /* private, anonymous */, (uint64_t)-1, 0};
    const int r = step_mmap(pid, args, &at);
    if (r || at == (uint64_t)-1 || at < 0x4000) return 0;
    if (low && at < 0x7f000000u) g_low = at + len;
    else if (low) say("alloc: %#llx is not in the low 2 GB", (unsigned long long)at);
    if (kernel_mprotect(pid, (intptr_t)at, len, 7)) say("alloc: %#llx could not be made executable", (unsigned long long)at);
    return at;
}

struct __attribute__((packed)) rw_req { uint32_t pid; uint64_t addr; uint32_t len; };
struct __attribute__((packed)) pr_req { uint32_t pid; uint64_t addr; uint32_t len, prot; };
struct __attribute__((packed)) al_req { uint32_t pid, len; };
struct __attribute__((packed)) hi_req { uint32_t pid; uint64_t hint; uint32_t len; };

/* one request; -1 ends the connection */
static int serve_one(int fd) {
    static uint8_t buf[PIECE];
    uint32_t h[3];
    uint8_t body[32];
    if (get(fd, h, sizeof h) || h[0] != 0xFFAABBCCu || h[2] > sizeof body || get(fd, body, h[2])) return -1;
    const pid_t game = g_game;
    switch (h[1]) {
    case 0xBDAA0002u:      /* read */
    case 0xBDAA0003u: {    /* write */
        struct rw_req q;
        if (h[2] != sizeof q) return -1;
        memcpy(&q, body, sizeof q);
        const int mine = (pid_t)q.pid == game && q.len <= ALLOC_MAX;
        if (status(fd, mine) || !mine) return -1;
        int bad = 0;
        for (uint32_t o = 0; o < q.len;) {
            const uint32_t n = q.len - o < PIECE ? q.len - o : PIECE;
            if (h[1] == 0xBDAA0002u) {
                if (mdbg_copyout(game, (intptr_t)(q.addr + o), buf, n)) memset(buf, 0, n), bad = 1;
                if (put(fd, buf, n)) return -1;
            } else {
                if (get(fd, buf, n)) return -1;
                if (game_write(game, q.addr + o, buf, n)) bad = 1;
            }
            o += n;
        }
        if (bad) say("%s %#llx +%u failed", h[1] == 0xBDAA0002u ? "read" : "write", (unsigned long long)q.addr, q.len);
        return h[1] == 0xBDAA0002u ? 0 : status(fd, !bad);
    }
    case 0xBDAA0008u: {    /* protect */
        struct pr_req q;
        if (h[2] != sizeof q) return -1;
        memcpy(&q, body, sizeof q);
        const int ok = (pid_t)q.pid == game && !kernel_mprotect(game, (intptr_t)q.addr, q.len, (int)q.prot);
        if (!ok) say("protect %#llx +%u failed", (unsigned long long)q.addr, q.len);
        return status(fd, ok);
    }
    case 0xBDAA000Bu:      /* memory */
    case 0xBDAA000Eu: {    /* memory at a place */
        uint32_t pid, len;
        uint64_t hint = 0;
        if (h[1] == 0xBDAA000Bu) {
            struct al_req q;
            if (h[2] != sizeof q) return -1;
            memcpy(&q, body, sizeof q), pid = q.pid, len = q.len;
        } else {
            struct hi_req q;
            if (h[2] != sizeof q) return -1;
            memcpy(&q, body, sizeof q), pid = q.pid, len = q.len, hint = q.hint;
        }
        const uint64_t at = (pid_t)pid == game && len && len <= ALLOC_MAX ? game_alloc(game, hint, len) : 0;
        if (!at) g_failed++;
        say("alloc %u bytes (asked at %#llx): %#llx", len, (unsigned long long)hint, (unsigned long long)at);
        if (status(fd, at != 0)) return -1;
        /* asked at a place, the address follows a refusal too (as ps5debug-NG does): the loader waits for it */
        return at || h[1] == 0xBDAA000Eu ? put(fd, &at, 8) : 0;
    }
    default:
        say("unknown request %#x", h[1]);
        return status(fd, 0);
    }
}

static void *server(void *arg) {
    const int s = (int)(intptr_t)arg;
    for (;;) {
        const int fd = accept(s, NULL, NULL);
        if (fd < 0) { sleep(1); continue; }
        while (!serve_one(fd)) {}
        close(fd);
    }
    return NULL;
}

int vr_menu_dbg_start(pid_t pid, void (*log)(const char *)) {
    static int up;
    static const uint8_t caps[16] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    if (g_game != pid) g_low = LOW_HINT;
    g_say = log, g_game = pid;
    (void)kernel_set_ucred_authid(getpid(), 0x4800000000010003ull);   /* the debugger's rights: mdbg and ptrace */
    (void)kernel_set_ucred_caps(getpid(), caps);
    if (up) return 0;
    const int s = socket(AF_INET, SOCK_STREAM, 0), on = 1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(MENU_DBG_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    pthread_t t;
    if (s < 0) return -1;
    (void)setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 2) || pthread_create(&t, NULL, server, (void *)(intptr_t)s)) {
        close(s);
        return -1;
    }
    pthread_detach(t);
    up = 1;
    return 0;
}
