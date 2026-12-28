/* prueba-firmware.elf: says on screen, and in /data/mod menu/prueba-firmware.log, what Todo en UNO needs to know of a
 * console on firmware 14.xx. Reads only: it writes nothing into the game or the kernel. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include "firmware.h"
#include "../player/game.h"

int sceKernelSendNotificationRequest(int, void *, size_t, int);
static FILE *g_log;

static void put(int on_screen, const char *fmt, ...) {
    char m[300];
    va_list a;
    va_start(a, fmt);
    vsnprintf(m, sizeof m, fmt, a);
    va_end(a);
    if (g_log) { fprintf(g_log, "[%lld] %s\n", (long long)time(NULL), m); fflush(g_log); fsync(fileno(g_log)); }
    if (!on_screen) return;
    char req[0xc30] = {0};
    snprintf(req + 45, 1024, "%s", m);
    sceKernelSendNotificationRequest(0, req, sizeof req, 0);
}

static int port_used(int port) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    const int r = s >= 0 && bind(s, (struct sockaddr *)&a, sizeof a);
    if (s >= 0) close(s);
    return r;
}

static void logged(const char *m) { put(0, "%s", m); }

int main(void) {
    char fw[8];
    mkdir("/data/mod menu", 0777);
    g_log = fopen("/data/mod menu/prueba-firmware.log", "w");
    fw_text(kernel_get_fw_version(), fw);
    put(0, "prueba-firmware 2, firmware %s (0x%08x)", fw, kernel_get_fw_version());

    /* our own entry in the kernel's process list, and the credentials it points to */
    const intptr_t me = kernel_get_proc(getpid());
    const uint64_t auth = me ? kernel_get_ucred_authid(getpid()) : 0;
    const int kernel_ok = me && auth;
    put(0, "kernel: process entry %s, authid %016llx", me ? "found" : "NOT found", (unsigned long long)auth);
    put(0, "ports in use: loader 9021 %d, ps5debug 744 %d", port_used(9021), port_used(744));
    put(1, "Prueba firmware %s\nKernel: %s\nAbre GTA VI, espero 10 minutos", fw, kernel_ok ? "OK" : "NO responde");
    if (!kernel_ok) { put(0, "end: no kernel access"); return 1; }

    pid_t pid = 0;
    for (int i = 0; i < 300 && (pid = game_find_any_gta()) <= 0; i++) sleep(2);
    if (pid <= 0) { put(1, "Prueba: no vi GTA VI abierto. Fin"); return 0; }
    put(0, "game: open, pid %d", (int)pid);
    sleep(FW_SETTLE_S);
    enum fw_code c = FW_CODE_UNKNOWN;
    for (int i = 0; i < 25; i++, sleep(3)) {
        if (game_find_any_gta() != pid) { put(1, "Prueba: el juego se cerro antes de terminar"); return 0; }
        if ((c = fw_game_code(pid)) != FW_CODE_UNKNOWN) break;
    }
    fw_game_facts(pid, logged);
    const int v = fw_game_version(pid);
    put(0, "game version: %s", v == 3 ? "01.003.001" : v == 2 ? "01.002.001" : "not told by its memory");
    /* only for the log: 4 = execute only, 5 = readable too. Kept apart, it is 4 for some backups that do read */
    put(0, "game code in the memory map: protection %d", kernel_get_vmem_protection(pid, 0x400000 + 0x1000, 1));
    put(0, "game code by mdbg: %s", c == FW_CODE_OPEN ? "readable" : c == FW_CODE_PROTECTED ? "PROTECTED" : "the game's memory does not answer");
    put(1, "Prueba firmware %s\nKernel: OK\nCodigo del juego: %s", fw,
        c == FW_CODE_OPEN ? "ABIERTO, se deja leer" : c == FW_CODE_PROTECTED ? "PROTEGIDO, los mods no entran" : "sin respuesta, manda el registro");
    put(0, "end");
    if (g_log) fclose(g_log);
    return 0;
}
