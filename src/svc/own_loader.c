#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include "own_loader.h"
#include "../third_party/elfldr/elfldr.h"

#define LOADER_PORT 9021
#define PS5DEBUG_PORT 744
#define OWN_TRIES 3   /* copies of the loader started in one run */

extern const uint8_t vr_socksrv_start[], vr_socksrv_end[];
__asm__(".section .rodata\n.global vr_socksrv_start\n.global vr_socksrv_end\n.balign 16\nvr_socksrv_start:\n"
        ".incbin \"" VR_SOCKSRV_ELF "\"\nvr_socksrv_end:\n.previous\n");

void vr_klock_hold(void);
void vr_klock_release(void);

static void (*g_say)(const char *);
void vr_loader_log(void (*log)(const char *)) { g_say = log; }
void vr_loader_say(const char *fmt, ...) {
    char m[256];
    va_list a;
    va_start(a, fmt);
    const int n = snprintf(m, sizeof m, "loader: ");
    vsnprintf(m + n, sizeof m - (size_t)n, fmt, a);
    va_end(a);
    if (g_say) g_say(m);
}

/* A socket to the loader, or -1 with errno. */
static int reach(void) {
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(LOADER_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!connect(s, (struct sockaddr *)&a, sizeof a)) return s;
    const int e = errno;
    close(s);
    errno = e;
    return -1;
}

static int hand_over(int s, const uint8_t *b, size_t n) {
    size_t off = 0;
    (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &(int){1}, sizeof(int));
    while (off < n) {
        const ssize_t k = write(s, b + off, n - off);
        if (k <= 0) { vr_loader_say("cut after %zu of %zu bytes, errno %d", off, n, errno); break; }
        off += (size_t)k;
    }
    close(s);
    return off == n ? 0 : -1;
}

/* What the console's loader sets before it uses ptrace. */
static int allow_ptrace(void) {
    uint8_t qa[16], utok, target;
    uint32_t sec;
    if (kernel_get_targetid(&target) || kernel_get_secflags(&sec) || kernel_get_utokflags(&utok) || kernel_get_qaflags(qa)) return -1;
    if (target != 0x82 && kernel_set_targetid(0x82)) return -1;
    if (!(utok & 1) && kernel_set_utokflags(utok | 1)) return -1;
    if ((sec & 0x14) != 0x14 && kernel_set_secflags(sec | 0x14)) return -1;
    if ((qa[1] & 3) != 3 || !(qa[2] & 1)) {
        qa[1] |= 3;
        qa[2] |= 1;
        if (kernel_set_qaflags(qa)) return -1;
    }
    return 0;
}

/* Runs an ELF in a new process of its own, without any port. Its pid, or -1. */
static pid_t start_here(const char *name, const uint8_t *b, size_t n) {
    char *const argv[] = { (char *)name, NULL };
    const pid_t me = getpid();
    uint8_t caps[16];
    pid_t pid = -1;
    if (elfldr_sanity_check(b, n)) { vr_loader_say("%s is not a whole ELF", name); return -1; }
    signal(SIGCHLD, SIG_IGN);   /* what we start is nobody's to wait for */
    vr_klock_hold();   /* it changes this process's credentials, as mdbg does */
    const intptr_t root = kernel_get_proc_rootdir(me), jail = kernel_get_proc_jaildir(me);
    const uint64_t auth = kernel_get_ucred_authid(me);
    if (!root || !auth || kernel_get_ucred_caps(me, caps)) vr_loader_say("our own credentials cannot be read");
    else {
        if (allow_ptrace()) vr_loader_say("ptrace could not be allowed");
        else if (elfldr_raise_privileges(me)) vr_loader_say("no privileges");
        else pid = elfldr_spawn(-1, argv, b, n);
        if (kernel_set_proc_jaildir(me, jail) | kernel_set_proc_rootdir(me, root) | kernel_set_ucred_caps(me, caps) |
            kernel_set_ucred_authid(me, auth)) vr_loader_say("our own credentials were not put back");
    }
    vr_klock_release();
    vr_loader_say("%s started by ourselves: pid %d", name, (int)pid);
    return pid;
}

static int own_loader(void) {
    static int tries;
    if (tries >= OWN_TRIES) return -1;
    tries++;
    vr_loader_say("starting our own copy on port %d", LOADER_PORT);
    if (start_here("elfldr.elf", vr_socksrv_start, (size_t)(vr_socksrv_end - vr_socksrv_start)) <= 0) return -1;
    for (int i = 0; i < 40; i++) {
        usleep(250000);
        const int s = reach();
        if (s >= 0) return s;
    }
    vr_loader_say("our copy does not answer after 10 s, errno %d", errno);
    return -1;
}

int vr_loader_send(const uint8_t *b, size_t n) {
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;   /* the menu goes from its own thread */
    pthread_mutex_lock(&one);
    int s = reach(), r;
    if (s < 0) {
        vr_loader_say("port %d does not answer, errno %d", LOADER_PORT, errno);
        s = own_loader();
    }
    if (s >= 0) r = hand_over(s, b, n);   /* cut half way: not sent twice, the first half may be running */
    else r = start_here("payload.elf", b, n) > 0 ? 0 : -1;
    pthread_mutex_unlock(&one);
    return r;
}

/* 1 held, 0 free, -errno: cannot be told. No connection is made. */
static int held(int port) {
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -errno;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    const int r = !bind(s, (struct sockaddr *)&a, sizeof a) ? 0 : errno == EADDRINUSE ? 1 : -errno;
    close(s);
    return r;
}

void vr_loader_watch(void) {
    static int loader = 2, debug = 2;
    const int l = held(LOADER_PORT), d = held(PS5DEBUG_PORT);
    if (l == loader && d == debug) return;
    loader = l;
    debug = d;
    vr_loader_say("ports now (1 answers, 0 nobody, less: errno): %d %d, ps5debug %d %d; process elfldr.elf: %d", LOADER_PORT, l,
                  PS5DEBUG_PORT, d, (int)elfldr_find_pid("elfldr.elf"));
}
