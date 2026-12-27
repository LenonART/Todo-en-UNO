/* The game, its scripts and ps5debug played by this process; the routine runs for real (x86-64).
 * cc -DROOM_PORT=7440 -DROOM_WAIT_S=1 -Itests/fake -Isrc/svc tests/menu_room_test.c src/svc/menu_room.c -lpthread -o /tmp/t && /tmp/t */
#define _GNU_SOURCE
#include <assert.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
#include "menu_room.h"
static int far, dm_ok, flex_mb, paused, allocs, maps, mmaps;
static volatile int stop, locks;
static uint64_t dms(void) { return 0x309600000; }
static int alloc(int64_t from, int64_t end, uint64_t n, uint64_t al, int type, int64_t *phys) {
    assert(!from && end == 0x309600000 && n == MENU_ROOM_SIZE && al == 0x20000 && type == 12 && !((uintptr_t)__builtin_frame_address(0) & 15));
    allocs++; *phys = 0x306a00000; return dm_ok ? 0 : (int)0x80020023;
}
static int map(void **va, uint64_t n, int prot, int fl, int64_t phys, uint64_t al) {
    assert(prot == 0x33 && fl == (maps ? 0x90 : 0) && phys == 0x306a00000 && al == 0x20000);
    maps++; *va = mmap(far && !fl ? (void *)0x2080e0000 : *va, n, 3, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); memset(*va, 0xAA, n); return 0;
}
static int flex(uint64_t *n) { *n = (uint64_t)flex_mb << 20; return 0; }
static void *gmmap(void *a, size_t n, int p, int f, int fd, long o) { assert(p == 3 && f == 0x1002 && fd == -1 && !o); mmaps++; return mmap(a, n, p, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); }
intptr_t kernel_dynlib_dlsym(pid_t p, uint32_t h, const char *s) {
    (void)p; if (h != 1) return 0;
    return !strcmp(s, "mmap") ? (intptr_t)gmmap : strstr(s, "Flexible") ? (intptr_t)flex : strstr(s, "Map") ? (intptr_t)map : strstr(s, "Allocate") ? (intptr_t)alloc : (intptr_t)dms;
}
static void lock(long a) { assert(a == 77); __atomic_add_fetch(&locks, 1, __ATOMIC_SEQ_CST); }
static uint64_t site;
/* push rbx for alignment, mov edi,77 is done by the caller; the site is the call itself */
static void *script(void *x) { while (!stop) { if (!paused) ((void (*)(long))(site - 1))(77); usleep(500); } return x; }
static void all(int c, void *b, size_t n) { for (size_t o = 0; o < n;) { ssize_t k = read(c, (char *)b + o, n - o); if (k <= 0) pthread_exit(0); o += (size_t)k; } }
static void *ng(void *x) {
    int c = (int)(intptr_t)x; uint32_t h[3], ok = 0x80000000u; uint8_t q[16];
    for (;;) {
        all(c, h, 12); all(c, q, h[2]);
        uint64_t at; uint32_t n; memcpy(&at, q + 4, 8); memcpy(&n, q + 12, 4);
        write(c, &ok, 4);
        if (h[1] == 0xBDAA0002) write(c, (void *)at, n);
        else if (h[1] == 0xBDAA0003) { uint8_t b[1024]; all(c, b, n); if (n == 4) *(volatile uint32_t *)at = *(uint32_t *)b; else memcpy((void *)at, b, n); write(c, &ok, 4); }
        else { static uint64_t low = 0x100000; void *p = mmap((void *)(low += 0x4000), 0x4000, 7, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); write(c, &p, 8); }
    }
    return 0;
}
static void *serve(void *x) { int s = (int)(intptr_t)x; for (;;) { int c = accept(s, 0, 0); pthread_t t; pthread_create(&t, 0, ng, (void *)(intptr_t)c); } return 0; }
static void say(const char *m) { puts(m); }
int main(void) {
    int s = socket(AF_INET, SOCK_STREAM, 0), on = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(ROOM_PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    assert(!bind(s, (struct sockaddr *)&a, sizeof a) && !listen(s, 4));
    pthread_t t; pthread_create(&t, 0, serve, (void *)(intptr_t)s);
    for (int v3 = 0; v3 < 2; v3++) {
        site = v3 ? 0x6F98EDB : 0x707C1FB;
        const uint64_t lk = v3 ? 0x401040 : 0x401050;
        assert(mmap((void *)0x401000, 0x1000, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED);
        assert(mmap((void *)(site & ~0xFFFul), 0x1000, 7, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED);
        uint8_t j[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0}; uint64_t l = (uint64_t)lock; memcpy(j + 2, &l, 8); memcpy((void *)lk, j, 12);
        int32_t rel = (int32_t)(lk - (site + 5)); uint8_t *p = (uint8_t *)site; p[-1] = 0x53; p[0] = 0xE8; memcpy(p + 1, &rel, 4); p[5] = 0x5B; p[6] = 0xC3;
        uint8_t was[8]; memcpy(was, p, 8);
        pthread_t g[4]; stop = 0; for (int i = 0; i < 4; i++) pthread_create(&g[i], 0, script, 0);
        struct { int dm, flex, paused, got, far; } c[] = { {1, 0, 0, 1, 0}, {0, 3, 0, 0, 0}, {0, 64, 0, 1, 0}, {1, 0, 1, 0, 0}, {1, 0, 0, 1, 1} };
        for (int i = 0; i < 5; i++) {
            far = c[i].far, dm_ok = c[i].dm, flex_mb = c[i].flex, paused = c[i].paused, allocs = maps = mmaps = 0;
            uint64_t r = vr_menu_room(9, v3, say);
            assert(!!r == c[i].got && !memcmp(was, p, 8) && allocs == !paused && maps == (dm_ok && !paused) + far && (!r || r == 0x10000000) && mmaps == (flex_mb == 64));
            for (uint64_t o = 0; r && o < MENU_ROOM_SIZE; o++) assert(!((uint8_t *)r)[o]);
            if (r) munmap((void *)r, MENU_ROOM_SIZE);
            const int n = locks; usleep(20000); assert(paused || locks > n);
        }
        paused = 1; usleep(50000);   /* nobody inside while the byte is wrong */
        p[0] = 0xE9; assert(!vr_menu_room(9, v3, say)); p[0] = 0xE8;   /* another tool's jump: left alone */
        stop = 1; paused = 0; for (int i = 0; i < 4; i++) pthread_join(g[i], 0);
    }
    puts("menu_room: ok");
    return 0;
}
