/* Runs before the SDK's own start code, which leaves without a word on a firmware it does not know. Shows that on
 * screen and writes it to /data/mod menu/arranque.log. FW_START_ALWAYS: also on a known one (the test ELF).
 * Nothing here may use a library: only what the loader hands over and system calls. */
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/syscall.h>
#include "firmware.h"

typedef struct {
    int (*dlsym)(int, const char *, void *);
} args_head;
int __crt_syscall_init(void *args);
long __crt_syscall(long n, ...);
uint32_t kernel_get_fw_version(void);
#ifndef FW_START_NEXT
#define FW_START_NEXT "_start"   /* the SDK's; the PC test puts its own here */
#endif
#ifndef FW_START_NAME
#define FW_START_NAME "Todo en UNO"
#endif

static char *add(char *p, const char *s) { while (*s) *p++ = *s++; return p; }
static char *add_hex(char *p, uint32_t v, int digits) {
    while (digits--) *p++ = "0123456789abcdef"[(v >> (4 * digits)) & 15];
    return p;
}

__attribute__((used, visibility("hidden"))) void fw_start(args_head *args) {
    int (*send)(int, void *, size_t, int) = 0;
    char line[160], *p = line;
    if (__crt_syscall_init(args)) return;
    const uint32_t fw = kernel_get_fw_version();
    const int known = fw >= 0x01000000u && fw < FW_KNOWN_END;
#ifndef FW_START_ALWAYS
    if (known) return;
#endif
    p = add(p, FW_START_NAME ": firmware ");
    p = add_hex(p, fw >> 24, 2);
    *p++ = '.';
    p = add_hex(p, fw >> 16, 2);
    p = add(p, known ? ", arrancando" : ", aun sin soporte. No se toca nada");
    *p = 0;
    __crt_syscall(SYS_mkdir, "/data/mod menu", 0777);
    const long fd = __crt_syscall(SYS_open, "/data/mod menu/arranque.log", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) {
        *p = '\n';
        __crt_syscall(SYS_write, fd, line, p - line + 1);
        __crt_syscall(SYS_close, fd);
        *p = 0;
    }
    if (args->dlsym(0x1, "sceKernelSendNotificationRequest", &send) || !send)
        if (args->dlsym(0x2001, "sceKernelSendNotificationRequest", &send)) send = 0;
    if (!send) return;
    char req[0xc30];
    for (volatile char *q = req; q < req + sizeof req; q++) *q = 0;
    add(req + 45, line);
    send(0, req, sizeof req, 0);
}

__asm__(".text\n.global fw_entry\n.type fw_entry,@function\nfw_entry:\n"
        "push %rbx\npush %rdi\nmov %rsp, %rbx\nand $-16, %rsp\ncall fw_start\nmov %rbx, %rsp\npop %rdi\npop %rbx\njmp " FW_START_NEXT "\n");
