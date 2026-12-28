/* prueba-generador.elf: for a console on firmware 14.xx. Tests a first start of the game (firmware.c), then sends the
 * frame generator inside for the next one. No Lossless.dll, no menu, no radio. Everything is on disk, in
 * /data/mod menu, before it is done. */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <ps5/kernel.h>
#include "firmware.h"
#include "../player/game.h"

#define DIR_LOG "/data/mod menu"
#define FG_LOGS "/data/frame gen next by LenonART/ps5-framegen-logs"
#define FG_REPORT FG_LOGS "/ps5-fg-loader.txt"
extern uint8_t fg_start[], fg_end[];
__asm__(".section .rodata\n.global fg_start\n.global fg_end\n.balign 16\nfg_start:\n.incbin \"extra/framegen-tester.elf\"\nfg_end:\n.previous\n");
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
static void logged(const char *s) { put(0, "%s", s); }

static int listening(int port) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    const int r = s >= 0 && bind(s, (struct sockaddr *)&a, sizeof a) && errno == EADDRINUSE;
    if (s >= 0) close(s);
    return r;
}
static int to_loader(const uint8_t *b, size_t n) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(9021);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (s < 0) return -1;
    size_t off = 0;
    if (!connect(s, (struct sockaddr *)&a, sizeof a))
        while (off < n) { const ssize_t k = write(s, b + off, n - off); if (k <= 0) break; off += (size_t)k; }
    close(s);
    return off == n ? 0 : -1;
}

/* the generator writes its reports in its own folder */
static void copy_logs(const char *prefix) {
    DIR *d = opendir(FG_LOGS);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        const char *x = strrchr(e->d_name, '.');
        char from[512], to[512], buf[4096];
        struct stat a, b;
        if (!x || (strcmp(x, ".txt") && strcmp(x, ".log"))) continue;
        snprintf(from, sizeof from, FG_LOGS "/%s", e->d_name);
        snprintf(to, sizeof to, DIR_LOG "/%s%s", prefix, e->d_name);
        if (stat(from, &a) || !S_ISREG(a.st_mode) || a.st_size > 4 * 1024 * 1024) continue;
        if (!stat(to, &b) && b.st_size == a.st_size && b.st_mtime >= a.st_mtime) continue;
        FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
        for (size_t n; out && (n = fread(buf, 1, sizeof buf, in)) > 0;) fwrite(buf, 1, n, out);
        if (out) fclose(out);
        if (in) fclose(in);
    }
    closedir(d);
}
static int generator_done(time_t since) {
    static char b[65536];
    struct stat st;
    FILE *f = stat(FG_REPORT, &st) || st.st_mtime < since ? NULL : fopen(FG_REPORT, "rb");
    if (!f) return 0;
    if (st.st_size > (off_t)sizeof b - 1) fseek(f, -(long)(sizeof b - 1), SEEK_END);
    b[fread(b, 1, sizeof b - 1, f)] = 0;
    fclose(f);
    return strstr(b, "ps5-fg: done") != NULL;
}
static pid_t wait_game(int open, pid_t old, int max_s) {
    for (int t = 0, miss = 0; t < max_s; t += 2, sleep(2)) {
        const pid_t p = game_find_any_gta();
        if (open && p > 0 && p != old) return p;
        miss = p > 0 ? 0 : miss + 1;
        if (!open && miss >= 2) return 1;   /* twice: not a passing error */
    }
    return 0;
}

int main(void) {
    char fw[8];
    mkdir(DIR_LOG, 0777);
    copy_logs("anterior-");   /* of a start that ended in a restart of the console */
    rename(DIR_LOG "/prueba-generador.log", DIR_LOG "/anterior-prueba-generador.log");
    rename(DIR_LOG "/pasos-14.log", DIR_LOG "/anterior-pasos-14.log");
    g_log = fopen(DIR_LOG "/prueba-generador.log", "w");
    const uint32_t v = kernel_get_fw_version();
    fw_text(v, fw);
    put(0, "prueba-generador 1, firmware %s (0x%08x), generator %zu bytes", fw, v, (size_t)(fg_end - fg_start));
    if (v < FW_14) { put(1, "Prueba: esto es solo para firmware 14.xx. No hago nada"); return 0; }
    if (listening(47913)) { put(1, "Prueba: ya hay un generador activo. Reinicia la consola y envia solo este ELF"); return 0; }
    if (!kernel_get_proc(getpid())) { put(1, "Prueba: el kernel no responde. No hago nada"); return 1; }

    put(1, "Prueba firmware %s, paso 1 de 3\nAbre GTA VI y espera en el menu", fw);
    pid_t pid = wait_game(1, 0, 600);
    if (!pid) { put(1, "Prueba: no vi GTA VI abierto. Fin"); return 0; }
    put(0, "game: open, pid %d", (int)pid);
    sleep(FW_SETTLE_S);
    enum fw_code c = FW_CODE_UNKNOWN;
    for (int i = 0; i < 25 && c == FW_CODE_UNKNOWN && game_find_any_gta() == pid; i++) if ((c = fw_game_try(pid, logged)) == FW_CODE_UNKNOWN) sleep(3);
    if (c != FW_CODE_OPEN) fw_game_facts(pid, logged);
    put(0, "game code: %d, %s", (int)c, fw_code_text(c));
    if (c != FW_CODE_OPEN) { put(1, "Prueba firmware %s, fin\nJuego: %s", fw, fw_code_text(c)); return 0; }

    put(1, "Paso 1 bien: el juego deja escribir\nPaso 2 de 3: cierra GTA VI del todo");
    if (!wait_game(0, 0, 600)) { put(1, "Prueba: el juego sigue abierto. Fin"); return 0; }
    put(0, "game: closed. About to send the generator");
    if (to_loader(fg_start, (size_t)(fg_end - fg_start))) { put(1, "Prueba: no pude enviar el generador (puerto 9021)"); return 1; }
    int t = 0;
    while (!listening(47913) && t < 30) { sleep(1); t++; }
    if (t >= 30) { copy_logs(""); put(1, "Prueba: el generador no arranco. Manda la carpeta mod menu"); return 1; }
    sleep(3);

    put(1, "Paso 3 de 3: abre GTA VI, entra en partida\ny juega unos 5 minutos");
    const time_t from = time(NULL);
    if (!(pid = wait_game(1, 0, 900))) { put(1, "Prueba: no vi GTA VI abierto. Fin"); return 0; }
    put(0, "game: open again, pid %d", (int)pid);
    int done = 0;
    for (int s = 0; s < 1200; s += 5, sleep(5)) {
        copy_logs("");
        if (!done && generator_done(from)) {
            done = 1;
            put(1, "El generador termino de cargar\nSi el juego sigue bien, juega un poco y manda la carpeta mod menu");
        }
        if (game_find_any_gta() != pid) { put(1, "Prueba: el juego se cerro a los %d s. Manda la carpeta mod menu", s); break; }
        if (done && s >= 600) { put(1, "Prueba terminada, el juego sigue abierto. Manda la carpeta mod menu"); break; }
    }
    copy_logs("");
    put(0, "end, generator report %s", done ? "finished" : "NOT finished");
    if (g_log) fclose(g_log);
    return 0;
}
