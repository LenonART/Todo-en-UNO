#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include <ps5/kernel.h>
#include <ps5/mdbg.h>
#include "firmware.h"

/* By mdbg alone. On code it may not read, mdbg_copyout can return 0 and copy nothing, or hand over zeros: so the bytes
 * have to arrive the same over two different fillings, and not be all zero. The memory map cannot answer this: it says
 * "execute only" also for backups whose code reads fine. */
#define LOOK_N 64
static int reads(pid_t pid, intptr_t at) {
    uint8_t a[LOOK_N], b[LOOK_N], any = 0;
    memset(a, 0x5a, sizeof a);
    memset(b, 0xa5, sizeof b);
    if (mdbg_copyout(pid, at, a, sizeof a) || mdbg_copyout(pid, at, b, sizeof b) || memcmp(a, b, sizeof a)) return 0;
    for (unsigned i = 0; i < LOOK_N; i++) any |= a[i];
    return any != 0;
}

/* Inside the program of both 01.002.001 (code ends at 0x8F6C000) and 01.003.001 (0x8ECC000). The
 * second data place is the program's parameters, never zero. */
intptr_t fw_game_base(pid_t pid) {
    const intptr_t at = kernel_dynlib_mapbase_addr(pid, 0);
    return at > 0 ? at : FW_USUAL_BASE;
}
enum fw_code fw_game_code(pid_t pid) {
    static const uint32_t code[] = { 0x1000, 0x1B53B30, 0x4000000, 0x6000000, 0x8000000 };
    static const uint32_t data[] = { 0xA2CAFF0, 0xA349AF0 };
    const intptr_t base = fw_game_base(pid);
    unsigned c = 0, d = 0;
    for (unsigned i = 0; i < 2; i++) d += reads(pid, base + data[i]);
    if (!d) return FW_CODE_UNKNOWN;   /* not even its data: this says nothing about its code */
    for (unsigned i = 0; i < 5; i++) c += reads(pid, base + code[i]);
    return c == 5 ? FW_CODE_OPEN : FW_CODE_PROTECTED;
}

/* n bytes that really arrived (zeros are fine here) */
static int copy(pid_t pid, intptr_t at, uint8_t *a, uint8_t *b, size_t n) {
    memset(a, 0x5a, n);
    memset(b, 0xa5, n);
    return !mdbg_copyout(pid, at, a, n) && !mdbg_copyout(pid, at, b, n) && !memcmp(a, b, n);
}

/* where the code of this version ends; 0: a version we do not know. The program's entry point tells it wherever the game
 * is loaded and whatever has been changed in it. The two places in its data are for when the kernel does not say it; the
 * one of 01.002.001 is a pointer, so it moves with the game, and the generator changes it. */
#define ENTRY_002 0x4366790
#define ENTRY_003 0x421AF60
static uint32_t code_end(pid_t pid) {
    const intptr_t base = fw_game_base(pid), entry = kernel_dynlib_entry_addr(pid, 0) - base;
    uint8_t a[8], b[8];
    if (entry == ENTRY_003) return 0x8ECC000;   /* 01.003.001 */
    if (entry == ENTRY_002) return 0x8F6C000;   /* 01.002.001 */
    if (copy(pid, base + 0xA349AF8, a, b, 4) && !memcmp(a, "ORBI", 4)) return 0x8ECC000;
    const uint64_t acquire = (uint64_t)base + 0x1753B30;
    if (copy(pid, base + 0xA2CAFF0, a, b, 8) && !memcmp(a, &acquire, 8)) return 0x8F6C000;
    return 0;
}

int fw_game_version(pid_t pid) {
    const uint32_t end = code_end(pid);
    return end == 0x8ECC000 ? 3 : end ? 2 : 0;
}

#define BASE FW_USUAL_BASE
void fw_game_facts(pid_t pid, void (*log)(const char *)) {
    char m[200];
    uint8_t h[16] = {0};
    const intptr_t proc = kernel_get_proc(pid), base = kernel_dynlib_mapbase_addr(pid, 0);
    snprintf(m, sizeof m, "game facts: pid %d, process entry %s, authid %016llx, loaded at %#lx, entry point %#lx, protection there %d, at 0x401000 %d",
             (int)pid, proc ? "found" : "NOT found", (unsigned long long)kernel_get_ucred_authid(pid), (unsigned long)base,
             (unsigned long)kernel_dynlib_entry_addr(pid, 0), base ? kernel_get_vmem_protection(pid, base + 0x1000, 1) : -1,
             kernel_get_vmem_protection(pid, BASE + 0x1000, 1));
    log(m);
    const struct { const char *what; intptr_t at; } p[] = {
        { "its start", base }, { "0x400000", BASE }, { "code", (base ? base : BASE) + 0x1000 }, { "data of 003", (base ? base : BASE) + 0xA349AF0 } };
    for (unsigned i = 0; i < sizeof p / sizeof *p; i++) {
        if (!p[i].at) continue;
        errno = 0;
        memset(h, 0x5a, sizeof h);
        const int r = mdbg_copyout(pid, p[i].at, h, sizeof h), e = errno;
        snprintf(m, sizeof m, "  mdbg at %s (%#lx): %d, errno %d, %02x %02x %02x %02x %02x %02x %02x %02x", p[i].what, (unsigned long)p[i].at, r,
                 r ? e : 0, h[0], h[1], h[2], h[3], h[8], h[9], h[10], h[11]);
        log(m);
    }
}

#define PAGE 0x4000u
/* Protection goes by whole pages, so one open page says nothing about the next. */
static int every_page(pid_t pid, intptr_t base, uint32_t end, void (*log)(const char *)) {
    uint8_t *a = malloc(2 * PAGE);
    unsigned shut = 0, zero = 0, first = 0;
    char m[160];
    if (!a) return 0;
    for (uint32_t at = 0; at < end; at += PAGE) {
        if (!copy(pid, base + (intptr_t)at, a, a + PAGE, PAGE)) { if (!shut++) first = at; continue; }
        uint8_t any = 0;
        for (unsigned i = 0; i < PAGE; i++) any |= a[i];
        zero += !any;
    }
    free(a);
    snprintf(m, sizeof m, "code pages: %u, not readable %u (first at %#x), all zero %u", (unsigned)(end / PAGE), shut, first, zero);
    log(m);
    return !shut && zero <= 64;
}

static int mark_in(const char *file, const char *s) {
    const int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return -1;
    const int bad = write(fd, s, strlen(s)) != (ssize_t)strlen(s) || fsync(fd);
    close(fd);
    return bad ? -1 : 0;
}

static int mark(const char *s) { return mark_in(FW_TRY_FILE, s); }

/* The copy of the game on the console: its files' sizes and dates. "" when none is found. */
static void copy_name(char *o, size_t n) {
    static const char *const files[] = { "/user/app/%s/app.pkg", "/user/patch/%s/patch.pkg", "/user/app/%s/mount.lnk", "/system_ex/app/%s/eboot.bin" };
    static const char *const ids[] = { "PPSA38500", "PPSA01547", "PPSA29660" };
    size_t at = 0;
    o[0] = 0;
    for (unsigned i = 0; i < 3; i++)
        for (unsigned k = 0; k < 4; k++) {
            char p[96];
            struct stat st;
            snprintf(p, sizeof p, files[k], ids[i]);
            if (stat(p, &st) || at + 64 > n) continue;
            at += (size_t)snprintf(o + at, n - at, "%s.%u=%lld,%lld ", ids[i], k, (long long)st.st_size, (long long)st.st_mtime);
        }
}
static int read_file(const char *p, char *b, size_t n) {
    const int fd = open(p, O_RDONLY);
    const ssize_t k = fd < 0 ? -1 : read(fd, b, n - 1);
    if (fd >= 0) close(fd);
    b[k > 0 ? k : 0] = 0;
    return k > 0;
}

/* v25 and v26 left only "bien": taken for this copy, and named from the next test on. */
int fw_known_copy(uint32_t fw, void (*log)(const char *)) {
    char was[1024], now[800], want[1024];
    if (!read_file(FW_TRY_FILE, was, sizeof was) || strncmp(was, "bien\n", 5)) return 0;
    if (read_file(FW_USE_FILE, now, sizeof now) && !strncmp(now, "dentro", 6)) return log("the last start with the parts in it was cut short: the game is looked at first"), 0;
    if (!was[5]) return log("write test: passed in an earlier version"), 1;
    copy_name(now, sizeof now);
    snprintf(want, sizeof want, "bien\n%08x %s\n", (unsigned)fw, now);
    if (strcmp(was, want)) return log("write test: passed, but for another copy of the game or firmware"), 0;
    return log("write test: passed for this copy of the game"), 1;
}
void fw_known_begun(void) { (void)mark_in(FW_USE_FILE, "dentro\n"); }
void fw_known_done(void) { (void)mark_in(FW_USE_FILE, "salio bien\n"); }

#define TRY_N 16
/* kernel_proc_copyin is mdbg first and the kernel's direct map if mdbg refuses. Here one after the other, each told
 * before it is made. 1: the bytes are there */
static int put(pid_t pid, intptr_t base, intptr_t at, const uint8_t *b, void (*log)(const char *), const char *what) {
    uint8_t x[TRY_N], y[TRY_N];
    char m[160];
    snprintf(m, sizeof m, "%s: about to write %d bytes at eboot+%#lx by mdbg", what, TRY_N, (unsigned long)(at - base));
    log(m);
    const int r = mdbg_copyin(pid, b, at, TRY_N);
    if (copy(pid, at, x, y, TRY_N) && !memcmp(x, b, TRY_N)) return log("  arrived by mdbg"), 1;
    if (!r) return log("  mdbg says ok but nothing arrived: the parts could not write either"), 0;
    log("  mdbg refuses. About to write by the kernel's direct map");
    const int k = kernel_proc_copyin(pid, b, at, TRY_N);
    if (copy(pid, at, x, y, TRY_N) && !memcmp(x, b, TRY_N)) return log("  arrived by the direct map"), 1;
    snprintf(m, sizeof m, "  did not arrive (%d)", k);
    log(m);
    return 0;
}

enum fw_code fw_game_try(pid_t pid, void (*log)(const char *)) {
    static const uint8_t pattern[TRY_N] = "PRUEBA-14.xx...";
    uint8_t was[TRY_N], b[TRY_N];
    const enum fw_code c = fw_game_code(pid);
    if (c != FW_CODE_OPEN) return c;
    const intptr_t base = fw_game_base(pid);
    const uint32_t end = code_end(pid);
    if (!end) return log("game version: not 01.002.001 nor 01.003.001"), FW_CODE_VERSION;
    log(end == 0x8ECC000 ? "game version: 01.003.001" : "game version: 01.002.001");
    if (!every_page(pid, base, end, log)) return FW_CODE_PROTECTED;

    char last[16] = {0};
    const int fd = open(FW_TRY_FILE, O_RDONLY);
    if (fd >= 0) { (void)!read(fd, last, sizeof last - 1); close(fd); }
    if (!strncmp(last, "empezada", 8)) return log("the last write test never came back (" FW_TRY_FILE "): not repeated"), FW_CODE_CRASHED;

    const intptr_t at = base + (intptr_t)end - 0x40;
    if (!copy(pid, at, was, b, TRY_N)) return FW_CODE_PROTECTED;
    for (int i = 0; i < TRY_N; i++) if (was[i]) return log("the end of the code is in use: no write test"), FW_CODE_NO_WRITE;
    if (mark("empezada\n")) return log("could not write " FW_TRY_FILE ": no write test"), FW_CODE_NO_WRITE;
    const int in = put(pid, base, at, pattern, log, "test");
    const int out = in && put(pid, base, at, was, log, "undo");
    if (in && out) {
        char now[800], ok[1024];
        copy_name(now, sizeof now);
        snprintf(ok, sizeof ok, "bien\n%08x %s\n", (unsigned)kernel_get_fw_version(), now);
        mark(ok);
        fw_known_done();   /* a new test: what happened before it does not count */
    } else mark("no llega\n");
    return in && out ? FW_CODE_OPEN : FW_CODE_NO_WRITE;
}
