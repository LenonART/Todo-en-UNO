/* remote_call.inc - LenonART, 2026-12-19 (ps5-mvfg-next, see NOTICE.md): call a function inside another process with
 * ptrace, the way PS5 ELF loaders put code into a process. This is what the global version needs to get memory inside
 * any game (code space, data pages and the module's region) instead of the fixed places of PPSA38500.
 *
 * How: attach (the whole process stops), save one thread's registers, point it at the function with the arguments in
 * rdi..r9 and a return address of 0 on its stack, let it run: it comes back with a fault at address 0, rax holds the
 * result. Then the saved registers go back and the process is let go. The fault is never delivered to the game.
 * Needs the debugger's rights (raise_rights). GPL-3.0-or-later. */
#include <sys/ptrace.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <machine/reg.h>

#ifndef PT_GETNUMLWPS
#define PT_GETNUMLWPS 27
#endif
#ifndef PT_GETLWPLIST
#define PT_GETLWPLIST 28
#endif

struct rcall {
    pid_t pid;
    pid_t tid;          /* the thread whose registers we drive (FreeBSD per-lwp ptrace) */
    struct reg saved;
    int ok;
    uint64_t last_rsp;  /* the stack pointer the call used (diagnostics) */
    int last_rsp_rc;    /* 0: the return address was written; else the stack write failed */
};

static int rc_ptrace(int req, pid_t pid, void *addr, int data) {
    return (int)__syscall(SYS_ptrace, req, pid, (caddr_t)addr, data);
}

/* 0: attached and stopped, registers saved.
 * A freshly-launched game has threads whose PT_GETREGS comes back with rsp == 0 (not started yet). On FreeBSD/PS5
 * ptrace is per-lwp when you pass an lwpid in place of the pid, so enumerate the threads and pick one with a real,
 * writable stack; that is the thread we drive. */
static int rc_attach(struct rcall *c, pid_t pid) {
    memset(c, 0, sizeof(*c));
    if (rc_ptrace(PT_ATTACH, pid, NULL, 0) != 0)
        return -1;
    int st = 0;
    if (waitpid(pid, &st, 0) != pid || !WIFSTOPPED(st)) {
        (void)rc_ptrace(PT_DETACH, pid, (void *)1, 0);
        return -2;
    }
    c->pid = pid;

    const uint64_t probe = 0;
    static pid_t lwps[4096];   /* Todo en UNO v8: GTA VI has many threads, all of them are looked at */
    const int n = rc_ptrace(PT_GETLWPLIST, pid, lwps, (int)(sizeof(lwps) / sizeof(lwps[0])));
    int chosen = 0;
    for (int i = 0; i < n && !chosen; i++) {
        struct reg rg;
        if (rc_ptrace(PT_GETREGS, lwps[i], &rg, 0) != 0)
            continue;
        const uint64_t rsp = (uint64_t)rg.r_rsp;
        if (!rsp || rsp <= 0x400)
            continue;
        /* must have committed, writable stack a little below rsp */
        if (mdbg_copyin(pid, &probe, (intptr_t)(((rsp - 0x100) & ~UINT64_C(0xf)) - 8), sizeof(probe)) != 0)
            continue;
        c->tid = lwps[i];
        c->saved = rg;
        chosen = 1;
    }
    if (!chosen) {
        /* no thread has a running, writable stack yet: the game is still starting. Let it go cleanly and let the caller
         * retry - do not drive the representative thread (its rsp is 0, the call would only fail and could disturb the
         * early process). Report how many threads we saw so the log shows it is a timing wait, not a real failure. */
        c->tid = n > 0 ? n : 0; /* thread count, surfaced in diagnostics */
        (void)rc_ptrace(PT_DETACH, pid, (void *)1, 0);
        c->pid = 0;
        return -4;
    }
    c->ok = 1;
    return 0;
}

/* fn(a[0..5]) in the process; 0 and *ret = rax when it came back as planned */
static int rc_call(struct rcall *c, uint64_t fn, const uint64_t a[6], uint64_t *ret) {
    if (!c->ok || !fn)
        return -1;
    struct reg r = c->saved;
    /* A freshly-launched game thread has barely any stack committed, so a fixed rsp-0x400 can land in an
     * uncommitted page the kernel writer refuses (EPERM). Walk down from the red zone and use the deepest slot
     * that actually writes: that is the committed boundary, and it leaves the most room for the callee below. */
    const uint64_t zero = 0;
    const uint64_t base = (uint64_t)c->saved.r_rsp;
    static const uint64_t drops[] = {0x400, 0x300, 0x200, 0x180, 0x100, 0xc0, 0x80, 0x40, 0x20, 0x10};
    uint64_t slot = 0;
    int wrote = -2;
    for (unsigned i = 0; i < sizeof(drops) / sizeof(drops[0]); i++) {
        if (base <= drops[i])
            continue;
        const uint64_t cand = ((base - drops[i]) & ~UINT64_C(0xf)) - 8;
        if (mdbg_copyin(c->pid, &zero, (intptr_t)cand, sizeof(zero)) == 0) {
            slot = cand;
            wrote = 0;
            break;
        }
    }
    c->last_rsp = slot;
    c->last_rsp_rc = wrote;
    if (wrote != 0)
        return -2;
    r.r_rsp = (int64_t)slot;
    r.r_rip = (int64_t)fn;
    r.r_rdi = (int64_t)a[0];
    r.r_rsi = (int64_t)a[1];
    r.r_rdx = (int64_t)a[2];
    r.r_rcx = (int64_t)a[3];
    r.r_r8 = (int64_t)a[4];
    r.r_r9 = (int64_t)a[5];
    r.r_rax = 0;
    if (rc_ptrace(PT_SETREGS, c->tid, &r, 0) != 0 || rc_ptrace(PT_CONTINUE, c->pid, (void *)1, 0) != 0)
        return -3;
    /* at launch the thread may be stopped in a syscall or have a signal pending, so it comes back somewhere other than
     * our return address of 0. Put the call's registers back, drop that signal and let it run again (a few times). */
    struct reg out;
    for (int tries = 0; tries < 8; tries++) {
        int st = 0;
        if (waitpid(c->pid, &st, 0) != c->pid || !WIFSTOPPED(st)) {
            c->ok = 0; /* gone or not stopped: nothing more is tried */
            return -4;
        }
        if (rc_ptrace(PT_GETREGS, c->tid, &out, 0) != 0)
            return -5;
        if (out.r_rip == 0) {
            *ret = (uint64_t)out.r_rax;
            return 0;
        }
        if (rc_ptrace(PT_SETREGS, c->tid, &r, 0) != 0 || rc_ptrace(PT_CONTINUE, c->pid, (void *)1, 0) != 0)
            return -3;
    }
    return -6; /* it kept stopping elsewhere: the result is not known */
}

/* the saved registers back, the process let go without the fault */
static int rc_detach(struct rcall *c) {
    if (!c->pid)
        return -1;
    int r = 0;
    if (rc_ptrace(PT_SETREGS, c->tid ? c->tid : c->pid, &c->saved, 0) != 0)
        r = -2;
    if (rc_ptrace(PT_DETACH, c->pid, (void *)1, 0) != 0)
        r = -3;
    c->pid = 0;
    c->ok = 0;
    return r;
}
