// All-in-one build: sends the embedded payloads to the ELF loader (port 9021).
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/user.h>
#include <unistd.h>
#include "extras.h"
#include "svc_inject.h"

/* 1 if a socket of this type already holds the port (bound by another process). */
static int port_busy(int type, int port, uint32_t addr) {
    int s = socket(AF_INET, type, 0);
    if (s < 0) return 0;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(addr);
    int r = bind(s, (struct sockaddr *)&a, sizeof a) && errno == EADDRINUSE;  /* no connection: it would notify */
    close(s);
    return r;
}

int vr_ps5debug_running(void) { return port_busy(SOCK_STREAM, 744, INADDR_ANY); }

int vr_framegen_resident(void) {
    char b[32] = {0};
    int fd = open("/data/frame gen next by LenonART/ps5-fg-auto.pid", O_RDONLY);   /* "<pid> <start time>" */
    if (fd < 0) return 0;
    ssize_t n = read(fd, b, sizeof b - 1);
    close(fd);
    int pid = n > 0 ? atoi(b) : 0;
    if (pid <= 0) return 0;
    /* pids are reused and the file outlives a restart: the start time has to match too */
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, pid};
    static uint8_t k[8192];
    size_t len = sizeof k;
    if (sysctl(mib, 4, k, &len, NULL, 0) || len < sizeof(struct kinfo_proc)) return 0;
    const struct kinfo_proc *ki = (const struct kinfo_proc *)k;
    const char *sp = strchr(b, ' ');
    long long start = (long long)ki->ki_start.tv_sec * 1000000LL + ki->ki_start.tv_usec;
    return ki->ki_pid == pid && (!sp || atoll(sp + 1) == start);
}

int vr_extra_running(int id) {
    switch (id) {
    case VR_X_PS5DEBUG: return vr_ps5debug_running();
    case VR_X_FRAMEGEN: return port_busy(SOCK_STREAM, 47913, INADDR_LOOPBACK);   /* held by its payload for other games: both are armed by then */
    case VR_X_YTRADIO:  return port_busy(SOCK_DGRAM, 9118, INADDR_ANY);          /* its control port */
    }
    return 0;
}

#ifdef VR_EXTRAS
#define EMBED(sym, file) \
    extern uint8_t sym##_start[], sym##_end[]; \
    __asm__(".section .rodata\n.global " #sym "_start\n.global " #sym "_end\n" \
            ".balign 16384\n" #sym "_start:\n.incbin \"" file "\"\n" #sym "_end:\n.previous\n")
EMBED(vr_x_ps5debug, "extra/ps5debug.elf");
EMBED(vr_x_ps5debug14, "extra/ps5debug14.elf");
EMBED(vr_x_framegen, "extra/framegen.elf");
EMBED(vr_x_menu,     "extra/menu.elf");
EMBED(vr_x_ytradio,  "extra/ytradio.elf");

#define X_DIR "/data/todo-en-uno"
/* keep: written to X_DIR so the resident launcher can send it again after the game closes,
   without holding tens of MB of RAM next to the game. */
static struct { const char *name; uint8_t *b, *e; int sent, keep; } X[] = {
    [VR_X_PS5DEBUG] = { "ps5debug", vr_x_ps5debug_start, vr_x_ps5debug_end, 0, 0 },
    [VR_X_FRAMEGEN] = { "framegen", vr_x_framegen_start, vr_x_framegen_end, 0, 1 },
    [VR_X_MENU]     = { "menu",     vr_x_menu_start,     vr_x_menu_end,     0, 1 },
    [VR_X_YTRADIO]  = { "ytradio",  vr_x_ytradio_start,  vr_x_ytradio_end,  0, 1 },
    [VR_X_PS5DEBUG14] = { "ps5debug (14.xx)", vr_x_ps5debug14_start, vr_x_ps5debug14_end, 0, 0 },   /* 1.3.5; the older one ends before main there */
};

/* 1 if the file at path holds exactly these n bytes. */
static int same_file(const char *path, const uint8_t *b, size_t n) {
    struct stat st;
    if (stat(path, &st) || (size_t)st.st_size != n) return 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    uint8_t buf[1 << 14];   /* not static: the menu goes from its own thread */
    size_t off = 0;
    while (off < n) {
        ssize_t k = read(fd, buf, sizeof buf);
        if (k <= 0 || memcmp(buf, b + off, (size_t)k)) break;
        off += (size_t)k;
    }
    close(fd);
    return off == n;
}

/* Writes b..b+n to path (through a temporary file) unless it is there already. 1 written, 0 same, -1 error. */
static int put_file(const char *path, const uint8_t *b, size_t n) {
    if (same_file(path, b, n)) return 0;
    char tmp[160];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return -1;
    size_t off = 0;
    while (off < n) { ssize_t k = write(fd, b + off, n - off); if (k <= 0) break; off += (size_t)k; }
    close(fd);
    if (off != n || rename(tmp, path)) { unlink(tmp); return -1; }
    return 1;
}

static void path_of(int id, char *p, size_t n) { snprintf(p, n, X_DIR "/%s.elf", X[id].name); }

int vr_extra_bundled(int id) { (void)id; return 1; }
int vr_extra_launch(int id, void (*log)(const char *)) {
    char m[160], p[96];
    size_t sz = (size_t)(X[id].e - X[id].b);
    if (X[id].sent) return vr_extra_relaunch(id, log);
    snprintf(m, sizeof m, "%s: launching via loader (%zu bytes)", X[id].name, sz);
    log(m);
    if (vr_send_to_loader(X[id].b, sz)) {
        snprintf(m, sizeof m, "%s: loader not reachable or transfer cut", X[id].name);
        log(m);
        return -1;
    }
    X[id].sent = 1;
    if (X[id].keep) {
        mkdir(X_DIR, 0777);
        path_of(id, p, sizeof p);
        int w = put_file(p, X[id].b, sz);
        snprintf(m, sizeof m, "%s: copy for later launches %s", X[id].name,
                 w > 0 ? "written to " X_DIR : w == 0 ? "already in " X_DIR : "could not be written: kept in memory");
        log(m);
        if (w < 0) return 0;   /* keep it in memory for vr_extra_relaunch */
    }
    /* Give our copy back (whole 16 KiB pages inside the blob only). */
    if (munmap(X[id].b, sz & ~(size_t)0x3fff)) {
        snprintf(m, sizeof m, "%s: copy kept in memory (errno %d)", X[id].name, errno);
        log(m);
    } else X[id].b = NULL;
    return 0;
}

const uint8_t *vr_extra_bytes(int id, size_t *n) {
    *n = X[id].b ? (size_t)(X[id].e - X[id].b) : 0;
    return X[id].b;
}

/* Sends the bundled ELF with n bytes changed at file offset at. Our copy stays as it is, and in memory. */
int vr_extra_send_with(int id, size_t at, const void *with, size_t n, void (*log)(const char *)) {
    char m[160];
    const size_t sz = (size_t)(X[id].e - X[id].b);
    uint8_t *b = X[id].b && at + n <= sz ? malloc(sz) : NULL;
    if (!b) return -1;
    memcpy(b, X[id].b, sz);
    memcpy(b + at, with, n);
    snprintf(m, sizeof m, "%s: launching via loader (%zu bytes, %zu changed)", X[id].name, sz, n);
    log(m);
    const int r = vr_send_to_loader(b, sz) ? -1 : 0;
    free(b);
    return r;
}

int vr_extra_relaunch(int id, void (*log)(const char *)) {
    char m[160], p[96];
    if (!X[id].sent) return vr_extra_launch(id, log);
    if (X[id].b) {   /* still in memory */
        size_t sz = (size_t)(X[id].e - X[id].b);
        snprintf(m, sizeof m, "%s: launching again from memory (%zu bytes)", X[id].name, sz);
        log(m);
        return vr_send_to_loader(X[id].b, sz) ? -1 : 0;
    }
    if (!X[id].keep) return -1;
    path_of(id, p, sizeof p);
    int fd = open(p, O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_size <= 0) {
        if (fd >= 0) close(fd);
        snprintf(m, sizeof m, "%s: %s missing, not launched again", X[id].name, p);
        log(m);
        return -1;
    }
    size_t n = (size_t)st.st_size, off = 0;
    uint8_t *b = malloc(n);
    while (b && off < n) { ssize_t k = read(fd, b + off, n - off); if (k <= 0) break; off += (size_t)k; }
    close(fd);
    int r = -1;
    if (b && off == n) {
        snprintf(m, sizeof m, "%s: launching again from %s (%zu bytes)", X[id].name, p, n);
        log(m);
        r = vr_send_to_loader(b, n) ? -1 : 0;
    } else {
        snprintf(m, sizeof m, "%s: could not read %s", X[id].name, p);
        log(m);
    }
    free(b);
    return r;
}

#else
int vr_extra_bundled(int id) { (void)id; return 0; }
const uint8_t *vr_extra_bytes(int id, size_t *n) { (void)id; *n = 0; return NULL; }
int vr_extra_launch(int id, void (*log)(const char *)) { (void)id; (void)log; return -1; }
int vr_extra_relaunch(int id, void (*log)(const char *)) { (void)id; (void)log; return -1; }
int vr_extra_send_with(int id, size_t at, const void *with, size_t n, void (*log)(const char *)) { (void)id; (void)at; (void)with; (void)n; (void)log; return -1; }
#endif
