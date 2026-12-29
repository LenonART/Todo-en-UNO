/* cc -no-pie -Wall -Itests/stub -Isrc/svc -DFW_TRY_FILE='"/tmp/escritura-14.txt"' -DFW_USE_FILE='"/tmp/entrada-14.txt"' tests/firmware_test.c src/svc/firmware.c -o /tmp/firmware_test && /tmp/firmware_test
 * (tests/stub/ps5/mdbg.h and kernel.h only declare what is used) */
#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define FW_START_NEXT "after_start"
#include "../src/svc/firmware_start.c"

static uint32_t g_fw;
static char g_shown[200], g_file[200];
static int g_dlsym_bad, g_started;
uint32_t kernel_get_fw_version(void) { return g_fw; }
int __crt_syscall_init(void *a) { return a == NULL; }
long __crt_syscall(long n, ...) {
    va_list a;
    va_start(a, n);
    if (n == SYS_open) return va_end(a), 7;
    if (n == SYS_write) {
        (void)va_arg(a, long);
        const char *s = va_arg(a, const char *);
        const long k = va_arg(a, long);
        memcpy(g_file, s, (size_t)k), g_file[k] = 0;
    }
    va_end(a);
    return 0;
}
static int send_(int d, void *r, size_t n, int b) {
    assert(!d && !b && n == 0xc30 && ((uintptr_t)__builtin_frame_address(0) & 15) == 0);
    strcpy(g_shown, (char *)r + 45);
    return 0;
}
static int dlsym_(int h, const char *name, void *out) {
    if (strcmp(name, "sceKernelSendNotificationRequest") || (g_dlsym_bad && h == 1)) return -1;
    *(void **)out = (void *)send_;
    return 0;
}
__asm__(".text\n.global _entry_test\n_entry_test:\npush %rbx\nmov %rsp,%rbx\nand $-16,%rsp\nsub %rsi,%rsp\ncall fw_entry\nmov %rbx,%rsp\npop %rbx\nret\n");
void _entry_test(void *args, long skew);
static args_head g_args = { dlsym_ };
void after_start(void *args) { g_started += args == &g_args; }
static void start(uint32_t fw, long skew) {
    g_fw = fw, g_shown[0] = g_file[0] = 0;
    const int before = g_started;
    _entry_test(&g_args, skew);
    assert(g_started == before + 1);   /* the SDK's own start always follows, with the loader's arguments */
}

/* the game's memory: which ranges answer mdbg, and whether it says "ok" without copying */
static int g_data, g_code, g_liar;   /* liar 1: says ok, copies nothing; 2: hands over zeros */
static uint32_t g_end = 0x8F6C000, g_shut;   /* one page that does not read */
static uint8_t g_tail[16];
static int g_mdbg_in, g_direct_in;    /* 0 arrives, 1 refused, 2 says ok and nothing arrives */
static int g_writes, g_marked_first = 1;
static char g_try[200];
static int started(void) {
    char b[16] = {0};
    int fd = open(FW_TRY_FILE, O_RDONLY);
    if (fd >= 0) { (void)!read(fd, b, 15); close(fd); }
    return !strcmp(b, "empezada\n");
}
static intptr_t g_base = 0x400000, g_entry = 0x100;
int mdbg_copyout(pid_t pid, intptr_t at, void *b, size_t n) {
    assert(pid == 50);
    const uint32_t rva = (uint32_t)(at - (g_base ? g_base : 0x400000));
    const int data = rva >= 0x9000000, ok = (data ? g_data : g_code) && !(g_shut && rva / 0x4000 == g_shut / 0x4000);
    if (ok || g_liar == 2) memset(b, ok ? 0x5a : 0, n);   /* 0x5a: also one of the fillings */
    if (ok && rva == 0xA2CAFF0 && n == 8 && g_end == 0x8F6C000) {
        const uint64_t v = (uint64_t)(g_base ? g_base : 0x400000) + 0x1753B30;   /* a pointer: it moves with the game */
        memcpy(b, &v, 8);
    }
    if (ok && rva == 0xA349AF8 && n == 4 && g_end == 0x8ECC000) memcpy(b, "ORBI", 4);
    if (ok && rva == g_end - 0x40 && n == 16) memcpy(b, g_tail, 16);
    return ok || g_liar ? 0 : -1;
}
static int write_(int how, intptr_t at, const void *b, size_t n) {
    assert(n == 16 && at == (g_base ? g_base : 0x400000) + (intptr_t)g_end - 0x40);   /* never anywhere else */
    g_writes++;
    g_marked_first &= started() && strstr(g_try, "bout to write");
    if (!how) memcpy(g_tail, b, n);
    return how == 1 ? -1 : 0;
}
int mdbg_copyin(pid_t pid, const void *b, intptr_t at, size_t n) { (void)pid; return write_(g_mdbg_in, at, b, n); }
int kernel_proc_copyin(pid_t pid, const void *b, intptr_t at, size_t n) { (void)pid; return write_(g_direct_in, at, b, n); }
intptr_t kernel_get_proc(pid_t pid) { (void)pid; return 1; }
uint64_t kernel_get_ucred_authid(pid_t pid) { (void)pid; return 1; }
intptr_t kernel_dynlib_mapbase_addr(pid_t pid, uint32_t h) { (void)pid; (void)h; return g_base; }
intptr_t kernel_dynlib_entry_addr(pid_t pid, uint32_t h) { (void)pid; (void)h; return g_base + g_entry; }
int kernel_get_vmem_protection(pid_t pid, intptr_t at, size_t n) { (void)pid; (void)n; return at >= g_base ? 4 : -1; }
static void put_file(const char *p, const char *t) { FILE *f = fopen(p, "w"); fputs(t, f); fclose(f); }
static void log_(const char *s) { strcpy(g_try, s); }
static enum fw_code try_(int mdbg, int direct) {
    g_mdbg_in = mdbg, g_direct_in = direct, g_writes = 0;
    return fw_game_try(50, log_);
}

int main(void) {
    const uint32_t quiet[] = { 0x04500005, 0x13600007, 0x14000000, 0x14230001, 0x14420000 };
    for (unsigned i = 0; i < 5; i++) {
        start(quiet[i], 0);
#ifdef FW_START_ALWAYS
        assert(strstr(g_shown, "arrancando") && strstr(g_file, "arrancando\n"));
#else
        assert(!g_shown[0] && !g_file[0]);
#endif
    }
    for (g_dlsym_bad = 0; g_dlsym_bad < 2; g_dlsym_bad++)
        for (long skew = 0; skew < 16; skew += 8) {
            start(0x15000000, skew);
            assert(!strcmp(g_shown, FW_START_NAME ": firmware 15.00, aun sin soporte. No se toca nada"));
            assert(!strncmp(g_file, g_shown, strlen(g_shown)) && g_file[strlen(g_shown)] == '\n');
        }
    char t[8];
    assert(!strcmp(fw_text(0x14420001, t), "14.42") && !strcmp(fw_text(0x04500005, t), "4.50"));

    for (g_liar = 0; g_liar < 3; g_liar++) {
        g_data = 0, g_code = 0; assert(fw_game_code(50) == FW_CODE_UNKNOWN);
        g_data = 1, g_code = 0; assert(fw_game_code(50) == FW_CODE_PROTECTED);
        g_data = 1, g_code = 1; assert(fw_game_code(50) == FW_CODE_OPEN);
    }

    static const uint8_t zero[16];
    unlink(FW_TRY_FILE);
    g_data = g_code = 1, g_liar = 0;
    for (int v = 0; v < 2; v++) {
        g_end = v ? 0x8ECC000 : 0x8F6C000;
        assert(try_(0, 0) == FW_CODE_OPEN && g_writes == 2 && !memcmp(g_tail, zero, 16));
        assert(try_(1, 0) == FW_CODE_OPEN && g_writes == 4 && !memcmp(g_tail, zero, 16) && !started());
        assert(try_(2, 0) == FW_CODE_NO_WRITE && g_writes == 1);   /* the parts would stop there too */
        assert(try_(1, 1) == FW_CODE_NO_WRITE && g_writes == 2 && !started());
    }
    assert(g_marked_first);
    g_shut = 0x5000000; assert(try_(0, 0) == FW_CODE_PROTECTED && !g_writes); g_shut = 0;
    g_tail[3] = 1; assert(try_(0, 0) == FW_CODE_NO_WRITE && !g_writes); g_tail[3] = 0;
    g_end = 0x7000000; assert(try_(0, 0) == FW_CODE_VERSION && !g_writes); g_end = 0x8F6C000;
    FILE *f = fopen(FW_TRY_FILE, "w"); fputs("empezada\n", f); fclose(f);
    assert(try_(0, 0) == FW_CODE_CRASHED && !g_writes);
    unlink(FW_TRY_FILE);

    /* a copy that passed the test is known at the next run */
    unlink(FW_USE_FILE);
    assert(!fw_known_copy(0x14420001, log_));
    g_fw = 0x14420001;
    assert(try_(1, 0) == FW_CODE_OPEN && fw_known_copy(0x14420001, log_) && !fw_known_copy(0x14230001, log_));
    fw_known_begun(); assert(!fw_known_copy(0x14420001, log_));   /* the console went down with the parts inside */
    fw_known_done(); assert(fw_known_copy(0x14420001, log_));
    fw_known_begun(); assert(try_(1, 0) == FW_CODE_OPEN && fw_known_copy(0x14420001, log_));   /* tested again: known again */
    put_file(FW_TRY_FILE, "bien\n14420001 PPSA38500.0=1,2 \n"); assert(!fw_known_copy(0x14420001, log_));   /* another copy */
    put_file(FW_TRY_FILE, "bien\n"); assert(fw_known_copy(0x14420001, log_));   /* v25 and v26 */
    put_file(FW_TRY_FILE, "no llega\n"); assert(!fw_known_copy(0x14420001, log_));
    unlink(FW_TRY_FILE); unlink(FW_USE_FILE);
    g_end = 0x8ECC000; assert(fw_game_version(50) == 3); g_end = 0x8F6C000; assert(fw_game_version(50) == 2);
    /* loaded somewhere else */
    g_data = g_code = 0; assert(try_(0, 0) == FW_CODE_UNKNOWN && !g_writes);
    g_base = 0x5d690000; assert(try_(0, 0) == FW_CODE_UNKNOWN && !g_writes && fw_game_base(50) == g_base);
    g_data = 1; g_end = 0x8ECC000;   /* a copy seen on 2026-12-28: moved, its data reads, its code does not */
    for (g_liar = 0; g_liar < 3; g_liar++) assert(try_(0, 0) == FW_CODE_PROTECTED && !g_writes && fw_game_version(50) == 3);
    g_liar = 0, g_code = 1;          /* 14.23: moved too, but its code reads. The write test goes to its real place */
    assert(try_(1, 0) == FW_CODE_OPEN && g_writes == 4 && !memcmp(g_tail, zero, 16) && !started());
    assert(try_(1, 1) == FW_CODE_NO_WRITE && g_writes == 2);
    g_end = 0x8F6C000, g_base = 0x50780000;   /* 14.42, 01.002.001 (2026-12-28): v33 did not know it there */
    assert(try_(1, 0) == FW_CODE_OPEN && fw_game_version(50) == 2);
    g_end = 0x7000000;   /* its data says nothing (the generator is in): the entry point does */
    g_entry = 0x4366790; assert(fw_game_version(50) == 2);
    g_entry = 0x421AF60; assert(fw_game_version(50) == 3);
    g_entry = 0x100; assert(fw_game_version(50) == 0);
    g_data = g_code = 0, g_end = 0x8F6C000;
    g_base = 0; assert(try_(0, 0) == FW_CODE_UNKNOWN && !g_writes);
    g_base = 0x400000, g_data = g_code = 1;

    struct fw_gate g = {0};
    assert(!fw_gate_due(&g, 50, 0, 100) && !fw_gate_due(&g, 50, 0, 114) && fw_gate_due(&g, 50, 0, 115));
    assert(fw_gate_step(&g, FW_CODE_UNKNOWN, 115) == FW_NOTHING && fw_gate_due(&g, 50, 0, 117));
    assert(fw_gate_step(&g, FW_CODE_OPEN, 117) == FW_TELL);
    assert(!fw_gate_due(&g, 50, 1, 300) && !fw_gate_menu(&g, 50));   /* told once; the menu waits for the next start */
    assert(!fw_gate_due(&g, 0, 0, 400) && !fw_gate_menu(&g, 0));
    assert(!fw_gate_due(&g, 60, 1, 500) && !fw_gate_menu(&g, 60) && fw_gate_due(&g, 60, 1, 520));
    assert(fw_gate_step(&g, FW_CODE_OPEN, 520) == FW_TELL && fw_gate_menu(&g, 60) && !fw_gate_menu(&g, 50));
    assert(!fw_gate_due(&g, 70, 1, 600) && fw_gate_step(&g, FW_CODE_PROTECTED, 620) == FW_TELL && !fw_gate_menu(&g, 70));
    assert(!fw_gate_due(&g, 80, 0, 700) && fw_gate_step(&g, FW_CODE_UNKNOWN, 791) == FW_TELL && !fw_gate_due(&g, 80, 0, 800));
    g_data = g_code = 0; fw_game_facts(50, log_); g_base = 0; fw_game_facts(50, log_);
    puts("firmware_test ok");
    return 0;
}
