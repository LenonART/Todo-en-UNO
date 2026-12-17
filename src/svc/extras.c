// All-in-one build: sends the embedded payloads to the ELF loader (port 9021).
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
#include "extras.h"
#include "svc_inject.h"

#ifdef VR_EXTRAS
#define EMBED(sym, file) \
    extern uint8_t sym##_start[], sym##_end[]; \
    __asm__(".section .rodata\n.global " #sym "_start\n.global " #sym "_end\n" \
            ".balign 16384\n" #sym "_start:\n.incbin \"" file "\"\n" #sym "_end:\n.previous\n")
EMBED(vr_x_ps5debug, "extra/ps5debug.elf");
EMBED(vr_x_framegen, "extra/framegen.elf");
EMBED(vr_x_leonida,  "extra/leonida.elf");
EMBED(vr_x_ytradio,  "extra/ytradio.elf");

static struct { const char *name; uint8_t *b, *e; int sent; } X[] = {
    [VR_X_PS5DEBUG] = { "ps5debug", vr_x_ps5debug_start, vr_x_ps5debug_end, 0 },
    [VR_X_FRAMEGEN] = { "framegen", vr_x_framegen_start, vr_x_framegen_end, 0 },
    [VR_X_LEONIDA]  = { "leonida",  vr_x_leonida_start,  vr_x_leonida_end,  0 },
    [VR_X_YTRADIO]  = { "ytradio",  vr_x_ytradio_start,  vr_x_ytradio_end,  0 },
};

int vr_extra_bundled(int id) { (void)id; return 1; }
int vr_extra_launch(int id, void (*log)(const char *)) {
    char m[96];
    size_t sz = (size_t)(X[id].e - X[id].b);
    if (X[id].sent) return 0;
    snprintf(m, sizeof m, "%s: launching via loader (%zu bytes)", X[id].name, sz);
    log(m);
    if (vr_send_to_loader(X[id].b, sz)) {
        snprintf(m, sizeof m, "%s: loader not reachable or transfer cut", X[id].name);
        log(m);
        return -1;
    }
    X[id].sent = 1;
    /* GTA6-FM stays resident: give our copy back (whole 16 KiB pages inside the blob only). */
    if (munmap(X[id].b, sz & ~(size_t)0x3fff)) {
        snprintf(m, sizeof m, "%s: copy kept in memory (errno %d)", X[id].name, errno);
        log(m);
    }
    return 0;
}
#else
int vr_extra_bundled(int id) { (void)id; return 0; }
int vr_extra_launch(int id, void (*log)(const char *)) { (void)id; (void)log; return -1; }
#endif

int vr_ps5debug_running(void) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return 0;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(744);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    int r = bind(s, (struct sockaddr *)&a, sizeof a) && errno == EADDRINUSE;  /* no connection: it would notify */
    close(s);
    return r;
}
