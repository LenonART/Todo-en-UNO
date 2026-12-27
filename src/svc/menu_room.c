/* Room for Open Leonida. Its own loader asks the game's mmap for 3.2 MB, and on the user's console that got nothing (v21): the
 * game has little of that kind of memory. The frame generator takes 48 MB of direct memory in the same run without trouble, so
 * this takes direct memory too, with the same arguments (threadblob.c in the generator).
 *
 * ps5debug-NG gives one small page. A routine there is called once by the game's own script thread, in place of the lock call
 * at the start of PLAYER_PED_ID (Open Leonida's loader uses the same place), and then goes on to that lock. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include "menu_room.h"

#ifndef ROOM_PORT
#define ROOM_PORT 744
#endif
#ifndef ROOM_WAIT_S
#define ROOM_WAIT_S 90   /* scripts stand still while the game is paused */
#endif
#define ROOM_HINT 0x10000000u   /* right after the game's image */
#define DATA 0x200

struct room {
    uint32_t started, done;
    uint64_t next;                       /* the lock call that was there */
    uint64_t fn_dms, fn_alloc, fn_map, fn_flex, fn_mmap;
    uint64_t size, va, phys, flex, mapped;
    int32_t rc_alloc, rc_map, rc_flex, pad;
};
_Static_assert(offsetof(struct room, size) == 0x38 && offsetof(struct room, mapped) == 0x58 && offsetof(struct room, rc_flex) == 0x68, "asm");

extern const uint8_t room_code[], room_code_end[];
__asm__(
    ".section .rodata\n.balign 16\nroom_code:\n"
    "  push %rdi\n  push %rsi\n  push %rdx\n  push %rcx\n  push %r8\n  push %r9\n  push %rbx\n"
    "  lea room_code+0x200(%rip), %rbx\n"
    "  mov $1, %eax\n  xchg %eax, (%rbx)\n  test %eax, %eax\n  jnz 9f\n"
    /* sceKernelAvailableFlexibleMemorySize(&flex) */
    "  lea 0x50(%rbx), %rdi\n  call *0x28(%rbx)\n  mov %eax, 0x68(%rbx)\n"
    /* sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size, 0x20000, 12, &phys) */
    "  call *0x10(%rbx)\n  mov %rax, %rsi\n  xor %edi, %edi\n  mov 0x38(%rbx), %rdx\n  mov $0x20000, %ecx\n  mov $12, %r8d\n"
    "  lea 0x48(%rbx), %r9\n  call *0x18(%rbx)\n  mov %eax, 0x60(%rbx)\n  test %eax, %eax\n  jnz 1f\n"
    /* sceKernelMapDirectMemory(&va, size, 0x33, 0, phys, 0x20000) */
    "  lea 0x40(%rbx), %rdi\n  mov 0x38(%rbx), %rsi\n  mov $0x33, %edx\n  xor %ecx, %ecx\n  mov 0x48(%rbx), %r8\n"
    "  mov $0x20000, %r9d\n  call *0x20(%rbx)\n  mov %eax, 0x64(%rbx)\n  test %eax, %eax\n  jnz 1f\n"
    "  mov 0x40(%rbx), %rdi\n  cmp $0x7F000000, %rdi\n  jb 2f\n"
    /* the hint was not followed: the same memory at that place, only if nothing is there (fixed 0x10, no overwrite 0x80) */
    "  movq $0x10000000, 0x40(%rbx)\n  lea 0x40(%rbx), %rdi\n  mov 0x38(%rbx), %rsi\n  mov $0x33, %edx\n  mov $0x90, %ecx\n"
    "  mov 0x48(%rbx), %r8\n  mov $0x20000, %r9d\n  call *0x20(%rbx)\n  mov %eax, 0x64(%rbx)\n  test %eax, %eax\n  jnz 1f\n"
    "  mov 0x40(%rbx), %rdi\n  jmp 2f\n"
    /* no direct memory: mmap(va, size, RW, private anonymous, -1, 0), only where it leaves the game 4 MB */
    "1:cmpl $0, 0x68(%rbx)\n  jne 3f\n  mov 0x38(%rbx), %rsi\n  lea 0x400000(%rsi), %rax\n  cmp %rax, 0x50(%rbx)\n  jb 3f\n"
    "  mov $0x10000000, %edi\n  mov $3, %edx\n  mov $0x1002, %ecx\n  mov $-1, %r8\n  xor %r9d, %r9d\n  call *0x30(%rbx)\n"
    "  cmp $-4096, %rax\n  jae 3f\n  mov %rax, %rdi\n"
    "2:mov %rdi, %rdx\n  mov 0x38(%rbx), %rcx\n  xor %eax, %eax\n  cld\n  rep stosb\n  mov %rdx, 0x58(%rbx)\n"
    "3:movl $1, 4(%rbx)\n"
    "9:mov 8(%rbx), %rax\n  pop %rbx\n  pop %r9\n  pop %r8\n  pop %rcx\n  pop %rdx\n  pop %rsi\n  pop %rdi\n  jmp *%rax\n"
    "room_code_end:\n.previous\n");

static void (*g_log)(const char *);
#define SAY(...) do { char m_[200]; snprintf(m_, sizeof m_, __VA_ARGS__); g_log(m_); } while (0)

/* ps5debug's protocol: header {magic, command, length}, then the request; it answers with a status first */
#define OK 0x80000000u
static int put(int s, const void *b, size_t n) {
    for (size_t o = 0; o < n;) { ssize_t k = write(s, (const char *)b + o, n - o); if (k <= 0) return -1; o += (size_t)k; }
    return 0;
}
static int get(int s, void *b, size_t n) {
    for (size_t o = 0; o < n;) { ssize_t k = read(s, (char *)b + o, n - o); if (k <= 0) return -1; o += (size_t)k; }
    return 0;
}
static int ask(int s, uint32_t cmd, const void *q, uint32_t n) {
    const uint32_t h[3] = { 0xFFAABBCCu, cmd, n };
    uint32_t st = 0;
    return put(s, h, sizeof h) || put(s, q, n) || get(s, &st, 4) || st != OK ? -1 : 0;
}
struct rw { uint32_t pid; uint64_t at; uint32_t n; } __attribute__((packed));
static int game_read(int s, pid_t pid, uint64_t at, void *b, uint32_t n) {
    const struct rw q = { (uint32_t)pid, at, n };
    return ask(s, 0xBDAA0002u, &q, sizeof q) || get(s, b, n) ? -1 : 0;
}
/* 0 only when it is there afterwards */
static int game_write(int s, pid_t pid, uint64_t at, const void *b, uint32_t n) {
    const struct rw q = { (uint32_t)pid, at, n };
    uint8_t back[1024];
    uint32_t st = 0;
    if (n > sizeof back || ask(s, 0xBDAA0003u, &q, sizeof q) || put(s, b, n) || get(s, &st, 4)) return -1;
    return game_read(s, pid, at, back, n) || memcmp(back, b, n) ? -1 : 0;
}
static uint64_t game_page(int s, pid_t pid) {
    const struct { uint32_t pid, n; } q = { (uint32_t)pid, 0x4000 };
    uint64_t at = 0;
    return ask(s, 0xBDAA000Bu, &q, sizeof q) || get(s, &at, 8) ? 0 : at;
}
static uint64_t sym(pid_t pid, const char *name) {
    static const uint32_t lib[] = { 0x2001, 0x1 };
    intptr_t f = 0;
    for (int i = 0; i < 2 && f <= 0; i++) f = kernel_dynlib_dlsym(pid, lib[i], name);
    if (f <= 0) SAY("menu room: %s not found in the game", name);
    return f > 0 ? (uint64_t)f : 0;
}

static uint64_t room(int s, pid_t pid, int v3) {
    const uint64_t site = v3 ? 0x6F98EDBu : 0x707C1FBu, lock = v3 ? 0x401040u : 0x401050u;
    struct room r = { .next = lock, .size = MENU_ROOM_SIZE, .va = ROOM_HINT, .rc_alloc = -1, .rc_map = -1, .rc_flex = -1 };
    uint8_t call[5] = {0}, page[DATA + sizeof r] = {0};
    int32_t was, to;
    const size_t len = (size_t)(room_code_end - room_code);

    if (!(r.fn_dms = sym(pid, "sceKernelGetDirectMemorySize")) || !(r.fn_alloc = sym(pid, "sceKernelAllocateDirectMemory")) ||
        !(r.fn_map = sym(pid, "sceKernelMapDirectMemory")) || !(r.fn_flex = sym(pid, "sceKernelAvailableFlexibleMemorySize")) ||
        !(r.fn_mmap = sym(pid, "mmap"))) return 0;
    if (game_read(s, pid, site, call, sizeof call)) { SAY("menu room: the game could not be read"); return 0; }
    memcpy(&was, call + 1, 4);
    if (call[0] != 0xE8 || site + 5 + (uint64_t)(int64_t)was != lock) {
        SAY("menu room: %#llx is not the game's own call (%02x %08x)", (unsigned long long)site, call[0], (unsigned)was);
        return 0;
    }
    const uint64_t at = game_page(s, pid);
    if (at < 0x4000 || at >= 0x7FF00000u || (at & 0xFFF)) { SAY("menu room: no small page (%#llx)", (unsigned long long)at); return 0; }
    if (len > DATA) return 0;
    memcpy(page, room_code, len);
    memcpy(page + DATA, &r, sizeof r);
    if (game_write(s, pid, at, page, sizeof page)) { SAY("menu room: the small page %#llx could not be written", (unsigned long long)at); return 0; }
    SAY("menu room: routine at %#llx, waiting for the game's scripts", (unsigned long long)at);
    to = (int32_t)(int64_t)(at - (site + 5));   /* site + 1 is 4-byte aligned in both versions: one store */
    int bad = game_write(s, pid, site + 1, &to, 4);
    for (int t = 0; !bad && !r.done && t < ROOM_WAIT_S * 20; t++) {
        usleep(50000);
        if (game_read(s, pid, at + DATA, &r, sizeof r) || r.next != lock) { r.done = 0; break; }   /* closed: it reads as zeros */
    }
    if (game_write(s, pid, site + 1, &was, 4)) SAY("menu room: the game's call was not put back");
    if (bad) { SAY("menu room: the call could not be changed"); return 0; }
    if (!r.done) { SAY("menu room: the game's scripts did not run in %d s (paused, or closed)", ROOM_WAIT_S); return 0; }
    SAY("menu room: flexible free %llu KiB (rc %#x) | direct rc %#x, map rc %#x, phys %#llx | got %#llx",
        (unsigned long long)(r.flex >> 10), (unsigned)r.rc_flex, (unsigned)r.rc_alloc, (unsigned)r.rc_map,
        (unsigned long long)r.phys, (unsigned long long)r.mapped);
    if (r.mapped && r.mapped + r.size > 0x7FF00000u) { SAY("menu room: too far from the game's code"); return 0; }
    return r.mapped;
}

uint64_t vr_menu_room(pid_t pid, int v3, void (*log)(const char *)) {
    g_log = log;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(ROOM_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const struct timeval tv = { .tv_sec = 30 };
    if (s >= 0) setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    uint64_t at = 0;
    if (s < 0 || connect(s, (struct sockaddr *)&a, sizeof a)) SAY("menu room: ps5debug-NG does not answer on %d", ROOM_PORT);
    else at = room(s, pid, v3);
    if (s >= 0) close(s);
    return at;
}
