/* The launcher's server (src/svc/menu_dbg.c) asked by the Mod Menu loader's own machine code, on a PC.
 * cp ../../src/svc/menu_dbg.[ch] . && gcc -I. -include sys/mman.h prueba.c menu_dbg.c -lpthread -o prueba && ./prueba loader.elf
 * (loader.elf: the loader taken out of menu.elf) */
#include <assert.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include "menu_dbg.h"
#define GAME 97
intptr_t kernel_dynlib_dlsym(pid_t p, uint32_t h, const char *s) { static const uint8_t g[64] = {0x0f, 0x05}; (void)p, (void)h; return strcmp(s, "getpid") ? 1 : (intptr_t)g; }
int kernel_mprotect(pid_t p, intptr_t a, size_t n, int prot) { (void)p; return mprotect((void *)a, (n + 4095) & ~4095ul, prot); }
int kernel_set_ucred_authid(pid_t p, uint64_t a) { (void)p, (void)a; return 0; }
int kernel_set_ucred_caps(pid_t p, const uint8_t *c) { (void)p, (void)c; return 0; }
int mdbg_copyin(pid_t p, const void *s, intptr_t d, size_t n) { assert(p == GAME); memcpy((void *)d, s, n); return 0; }
int kernel_proc_copyin(pid_t p, const void *s, intptr_t d, size_t n) { assert(p == GAME); memcpy((void *)d, s, n); return 0; }
int mdbg_copyout(pid_t p, intptr_t s, void *d, size_t n) { assert(p == GAME); memcpy(d, (void *)s, n); return 0; }
static void say(const char *m) { printf("  server: %s\n", m); }

static uint8_t *ld;
typedef uint64_t (*alloc_f)(uint32_t pid, uint32_t len);
typedef int (*rw_f)(uint32_t pid, uint64_t addr, void *buf, uint32_t len);
typedef int (*prot_f)(uint32_t pid, uint64_t addr, uint32_t len);

int main(int argc, char **argv) {
    assert(argc == 2);
    assert(!vr_menu_dbg_start(GAME, say));
    ld = mmap(NULL, 0x101000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    int f = open(argv[1], O_RDONLY);
    assert(f >= 0 && pread(f, ld, 0xa0b4, 0x4000) == 0xa0b4 && pread(f, ld + 0xc000, 0x10000, 0x10000) > 0);
    void *w = (void *)write, *r = (void *)read;
    memcpy(ld + 0xcb78, &w, 8), memcpy(ld + 0xcb80, &r, 8);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(MENU_DBG_PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    assert(!connect(s, (struct sockaddr *)&a, sizeof a));
    memcpy(ld + 0xfc01c, &s, 4);
    alloc_f al = (alloc_f)(ld + 0x9850);
    rw_f wr = (rw_f)(ld + 0x9ab0), rd = (rw_f)(ld + 0x9f00);
    prot_f pr = (prot_f)(ld + 0x99a0);

    const uint64_t big = al(GAME, 0x100000), ctl = al(GAME, 0x4000);
    assert(big && !(big & 0x3fff ? 0 : 0) && ctl && big != ctl);
    uint8_t *x = malloc(0x100000), *y = malloc(0x100000);
    for (int i = 0; i < 0x100000; i++) x[i] = (uint8_t)(i * 7 + i / 251);
    pr(GAME, big, 0x100000);
    wr(GAME, big, x, 0x100000);
    rd(GAME, big, y, 0x100000);
    assert(!memcmp(x, y, 0x100000) && !memcmp((void *)big, x, 0x100000));
    puts("memory, protect, write and read of 1 MB: ok");

    /* the request at 0x8db9, as main() builds it: memory at 0x9200000000 */
    uint8_t q[28] = {0};
    const uint64_t magic = 0xbdaa000effaabbccull, hint = 0x9200000000ull;
    const uint32_t n16 = 16, pid = GAME, len = 0x4000;
    memcpy(q, &magic, 8), memcpy(q + 8, &n16, 4), memcpy(q + 12, &pid, 4), memcpy(q + 16, &hint, 8), memcpy(q + 24, &len, 4);
    uint32_t st = 0;
    uint64_t at = 0;
    assert(write(s, q, sizeof q) == sizeof q && read(s, &st, 4) == 4 && st == 0x80000000u && read(s, &at, 8) == 8 && at == hint);
    puts("control page at 0x9200000000: ok");

    assert(!al(GAME + 1, 0x4000));   /* another process is refused */
    assert(al(GAME, 0x4000));        /* and the connection still works */
    puts("another process refused: ok");
    return 0;
}
