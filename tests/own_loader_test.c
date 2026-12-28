/* cc -Wall -Itests/stub -Isrc/svc -DVR_EXTRAS -DVR_LAUNCHER -DVR_SOCKSRV_ELF='"README.md"' tests/own_loader_test.c -lpthread -o /tmp/own_loader_test && /tmp/own_loader_test
 * Port 9021 really gone, really answering, and coming back through our own copy. */
#define _GNU_SOURCE
#include <assert.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/types.h>
#ifndef SO_NOSIGPIPE
#define SO_NOSIGPIPE SO_KEEPALIVE
#endif
#include <unistd.h>
#define usleep(x) (usleep)((x) / 50)
#include "../src/svc/own_loader.c"

static int g_spawned, g_serve_on_spawn, g_holds, g_root = 5, g_jail = 6;
static size_t g_got, g_direct;
static uint64_t g_auth = 7;
static uint8_t g_caps[16] = { 1 };
static int listen_(void) {
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(LOADER_PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &(int){1}, sizeof(int));
    assert(!bind(s, (struct sockaddr *)&a, sizeof a) && !listen(s, 5));
    return s;
}
static void *serve(void *arg) {
    const int s = (int)(intptr_t)arg;
    for (int c; (c = accept(s, NULL, NULL)) >= 0; close(c)) {
        static char b[65536];
        size_t n = 0;
        for (ssize_t k; (k = read(c, b, sizeof b)) > 0;) n += (size_t)k;
        if (n) __atomic_store_n(&g_got, n, __ATOMIC_SEQ_CST);
    }
    return NULL;
}
static int g_sock = -1;
static pthread_t g_t;
static void up(void) { g_sock = listen_(); pthread_create(&g_t, NULL, serve, (void *)(intptr_t)g_sock); }
static void down(void) { shutdown(g_sock, SHUT_RDWR); pthread_join(g_t, NULL); close(g_sock); }

void vr_klock_hold(void) { g_holds++; }
void vr_klock_release(void) { g_holds--; }
int elfldr_sanity_check(const uint8_t *b, size_t n) { return !b || !n; }
int elfldr_raise_privileges(pid_t p) { (void)p; g_root = g_jail = 0; g_auth = 9; g_caps[0] = 255; return 0; }
pid_t elfldr_find_pid(const char *n) { (void)n; return -1; }
pid_t elfldr_spawn(int io, char *const argv[], const uint8_t *b, size_t n) {
    assert(io == -1 && g_holds == 1 && !g_jail && b);
    if (strcmp(argv[0], "elfldr.elf")) { g_direct = n; return 100; }
    g_spawned++;
    if (g_serve_on_spawn) up();
    return 99;
}
#define GET(n, t, v) int n(t *o) { *o = v; return 0; }
GET(kernel_get_targetid, uint8_t, 0x82) GET(kernel_get_secflags, uint32_t, 0x14) GET(kernel_get_utokflags, uint8_t, 1)
int kernel_get_qaflags(uint8_t q[16]) { memset(q, 3, 16); return 0; }
int kernel_set_targetid(uint8_t x) { (void)x; abort(); }
int kernel_set_secflags(uint32_t x) { (void)x; abort(); }
int kernel_set_utokflags(uint8_t x) { (void)x; abort(); }
int kernel_set_qaflags(const uint8_t *x) { (void)x; abort(); }
intptr_t kernel_get_proc_rootdir(pid_t p) { (void)p; return g_root; }
intptr_t kernel_get_proc_jaildir(pid_t p) { (void)p; return g_jail; }
int kernel_set_proc_rootdir(pid_t p, intptr_t v) { (void)p; g_root = (int)v; return 0; }
int kernel_set_proc_jaildir(pid_t p, intptr_t v) { (void)p; g_jail = (int)v; return 0; }
uint64_t kernel_get_ucred_authid(pid_t p) { (void)p; return g_auth; }
int kernel_set_ucred_authid(pid_t p, uint64_t a) { (void)p; g_auth = a; return 0; }
int kernel_get_ucred_caps(pid_t p, uint8_t c[16]) { (void)p; memcpy(c, g_caps, 16); return 0; }
int kernel_set_ucred_caps(pid_t p, const uint8_t c[16]) { (void)p; memcpy(g_caps, c, 16); return 0; }
static void say(const char *m) { puts(m); }
static void same(void) { assert(!g_holds && g_root == 5 && g_jail == 6 && g_auth == 7 && g_caps[0] == 1); }

int main(void) {
    const size_t n = 3000000;
    uint8_t *b = calloc(1, n);
    vr_loader_log(say);
    up();
    vr_loader_watch();
    assert(!vr_loader_send(b, n)); down(); assert(g_got == n && !g_spawned);   /* the console's own answers */
    g_got = 0, g_serve_on_spawn = 1;
    assert(!vr_loader_send(b, n)); down(); assert(g_got == n && g_spawned == 1 && !g_direct); same();   /* gone: ours takes over */
    g_serve_on_spawn = 0;
    assert(!vr_loader_send(b, n - 1) && g_spawned == 2 && g_direct == n - 1); same();   /* ours is silent too: a process of its own */
    assert(!vr_loader_send(b, n) && g_spawned == 3 && !vr_loader_send(b, n) && g_spawned == OWN_TRIES);
    puts("own_loader_test ok");
    return 0;
}
