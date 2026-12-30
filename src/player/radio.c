// GTA6-FM: internet radio & local music player for GTA VI on jailbroken PS5.
// Integrates with the game's radio wheel as a "Custom" station.
//   music:    /data/gta6-fm/  and  /mnt/usb0..7/radio/
//   stations: /data/gta6-fm/stations.txt  (Name=http://host:port/path)
//   settings: /data/gta6-fm/radio.txt     (mode=car|always, shuffle=1, volume=35)
//   control:  UDP 0.0.0.0:1855 (also 9112 when free) or /data/gta6-fm/cmd.txt:
//             next | prev | pause | resume | stop | vol N | mode car|always | diag | status
//             spotify on|off|play|pause|next|prev|volume N|status|devices|station|login
//   spotify:  SPOTIFY=spotify:// in stations.txt is a Spotify Connect station (rueda abierta: Cuadrado)
//   log:      /data/gta6-fm/radio.log
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "../svc/own_loader.h"
#include "decoders.h"
#include "stream.h"
#include "game.h"
#include <ps5/kernel.h>
#include "firmware.h"
#include "spotify.h"
#include "../svc/svc_inject.h"
#include "../svc/spotless_launch.h"
#include "../svc/extras.h"
#include "menu_log.h"
#include "menu_side.h"
#include "route.h"
#include "../svc/menu_room.h"
#include "../svc/menu_given.h"
#ifdef VR_EXTRAS
#endif

#define LOG_DIR "/data/mod menu"
#define DIR_      "/data/gta6-fm"
/* Own UDP block 1853-1857 (9110/9112/9118/9119 are shared with VI-Patch radio and
   Miami YTRadio, whose single-instance lock on 9118 would clash with ours). */
#define HTTP_PORT_  1853   /* TCP: Spotify page + Spotless bridge (spotify.c) */
#define SVC_PORT    1854   /* UDP: audio service (radio_svc.c, svc_inject.c) */
#define CTL_PORT    1855   /* UDP: commands */
#define LOCK_PORT   1856   /* UDP: single-instance lock */
#define LOG_PORT    1857   /* UDP: service log */
#define WATCH_PORT  1856   /* TCP: all-in-one launcher staying resident (one copy) */
#define CTL_LEGACY  9112   /* old command port, also served when free (Mod Menu) */
#define MAXT      4096
#define CHUNK     2048
#define PKT       512
#define HIGH      (48000 * 8 / 10)

int sceKernelSendNotificationRequest(int, void *, size_t, int);

struct vr_hdr { char magic[4]; uint8_t type, flags; uint16_t reserved; uint32_t seq; };

static FILE *g_log;
static int g_sock = -1, g_logsock = -1;
static struct sockaddr_in g_to;
static uint32_t g_seq;

static int g_fw14;   /* firmware 14.xx (firmware.h) */
static void L(const char *fmt, ...) {
    if (!g_log) return;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    fprintf(g_log, "[%ld.%03ld] ", (long)ts.tv_sec, ts.tv_nsec / 1000000);
    va_list a;
    va_start(a, fmt);
    vfprintf(g_log, fmt, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
    if (g_fw14) fsync(fileno(g_log));   /* 14.xx: a console that restarts must leave its last step on disk */
}
static void Ls(const char *s) { L("%s", s); }

static void show(const char *msg);
static const char *g_problem;   /* all-in-one: the first thing that did not start, told in the one message */
static void notify(const char *fmt, ...) {
    char msg[256];
    va_list a;
    va_start(a, fmt);
    vsnprintf(msg, sizeof msg, fmt, a);
    va_end(a);
    L("NOTE %s", msg);
    if (!vr_extra_bundled(VR_X_YTRADIO)) show(msg);
}
static void show(const char *msg) {
    struct __attribute__((packed)) {
        int32_t f[11];
        uint8_t use_icon;
        char message[1024];
        char icon[1024];
        char pad[1027];
    } req;
    _Static_assert(sizeof(req) == 0xc30, "");
    memset(&req, 0, sizeof req);
    snprintf(req.message, sizeof req.message, "%s", msg);
    sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
}
static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void pkt(uint8_t type, const void *data, int bytes) {
    static uint8_t b[sizeof(struct vr_hdr) + PKT * 4];
    struct vr_hdr h = {{'V', 'R', 'A', 'D'}, type, 0, 0, g_seq++};
    memcpy(b, &h, sizeof h);
    if (bytes) memcpy(b + sizeof h, data, bytes);
    sendto(g_sock, b, sizeof h + bytes, 0, (struct sockaddr *)&g_to, sizeof g_to);
}
static void pkt_begin(pid_t game_pid) {
    static uint8_t b[sizeof(struct vr_hdr)];
    struct vr_hdr h = {{'V', 'R', 'A', 'D'}, 1, 0, 0, (uint32_t)game_pid};
    memcpy(b, &h, sizeof h);
    sendto(g_sock, b, sizeof h, 0, (struct sockaddr *)&g_to, sizeof g_to);
}
static void set_volume(int v) { uint32_t u = v < 0 ? 0 : v > 100 ? 100 : (uint32_t)v; pkt(5, &u, 4); }
static void write_nowplaying(const char *name) {
    FILE *f = fopen(DIR_ "/nowplaying.txt", "w");
    if (f) { fprintf(f, "%.30s", name); fclose(f); }
    char buf[64];
    memset(buf, 0, sizeof buf);
    snprintf(buf, sizeof buf, "%.63s", name);
    pkt(10, buf, 64);
}

static long ping(void) {
    pkt(4, NULL, 0);
    char r[64];
    ssize_t n = recv(g_sock, r, sizeof r - 1, 0);
    if (n <= 4 || memcmp(r, "PONG", 4)) return -1;
    r[n] = 0;
    return strtol(r + 5, NULL, 10);
}
static void drain_service_log(void) {
    char b[600];
    ssize_t n;
    while (g_logsock >= 0 && (n = recv(g_logsock, b, sizeof b - 1, MSG_DONTWAIT)) > 0) {
        b[n] = 0;
        if (n && b[n - 1] == '\n') b[n - 1] = 0;
        L("%s", b);
    }
}

// ---------------- settings + playlist ----------------
static int g_shuffle = 1, g_volume = 35, g_mode_car = 1;
static int g_spotless = VR_SPOTLESS_AUTO;
static int g_framegen = 1, g_ps5debug = 1, g_menu = 1, g_ytradio = 1;   /* all-in-one build: which bundled payloads to launch */
static int g_user_pause;
static int g_spotify_mode;
static double g_spotify_ui_t;
static char g_last_spotify_ui[128];
static void load_settings(void) {
    FILE *f = fopen(DIR_ "/radio.txt", "r");
    if (!f) {
        if ((f = fopen(DIR_ "/radio.txt", "w"))) {
            fprintf(f, "# GTA6-FM settings.\n"
                       "# Put music (mp3/flac/wav/ogg) in /data/gta6-fm/ or USB:/radio/\n"
                       "# Add stations in /data/gta6-fm/stations.txt\n"
                       "# mode=car: only in vehicles, mode=always: everywhere\n"
                       "mode=car\n"
                       "shuffle=1\n"
                       "volume=35\n"
                       "# autostart=0: wait for Custom station in wheel; 1: play right away\n"
                       "autostart=0\n"
                       "# spotless=auto: patch the PS5 Spotify app (sign-in without PSN) until it\n"
                       "# succeeds once; spotless=1: run at every start; spotless=0: never\n"
                       "spotless=auto\n"
                       "# all-in-one ELF: 1 = also start that payload, 0 = do not\n"
                       "# ps5debug_extra=1: start ps5debug-NG first; 0: do not\n"
                       "ps5debug_extra=1\n"
                       "framegen=1\n"
                       "menu=1\n"
                       "# ytradio=1: Miami YTRadio (YouTube Music) is the radio and GTA6-FM only\n"
                       "# launches; ytradio=0: GTA6-FM's own radio with local music (no Spotify station)\n"
                       "ytradio=1\n");
            fclose(f);
        }
        return;
    }
    char l[128];
    while (fgets(l, sizeof l, f)) {
        if (!strncmp(l, "shuffle=", 8)) g_shuffle = atoi(l + 8) != 0;
        else if (!strncmp(l, "volume=", 7)) g_volume = atoi(l + 7);
        else if (!strncmp(l, "mode=", 5)) g_mode_car = strncmp(l + 5, "always", 6) != 0;
        else if (!strncmp(l, "autostart=", 10)) (void)0; /* GTA6-FM always autoplays */
        else if (!strncmp(l, "framegen=", 9)) g_framegen = atoi(l + 9) != 0;
        else if (!strncmp(l, "ps5debug_extra=", 15)) g_ps5debug = atoi(l + 15) != 0;
        else if (!strncmp(l, "menu=", 5)) g_menu = atoi(l + 5) != 0;
        else if (!strncmp(l, "leonida=", 8)) g_menu = atoi(l + 8) != 0;   /* its name up to v3 */
        else if (!strncmp(l, "ytradio=", 8)) g_ytradio = atoi(l + 8) != 0;
        else if (!strncmp(l, "spotless=", 9))
            g_spotless = !strncmp(l + 9, "auto", 4) ? VR_SPOTLESS_AUTO : atoi(l + 9) ? VR_SPOTLESS_ALWAYS : VR_SPOTLESS_OFF;
    }
    fclose(f);
}
static char *g_tracks[MAXT];
static int g_nt;
static void scan(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && g_nt < MAXT) {
        if (e->d_name[0] == '.' || !vr_is_audio(e->d_name)) continue;
        char p[512];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        g_tracks[g_nt++] = strdup(p);
    }
    closedir(d);
}
static void load_stations(void) {
    FILE *f = fopen(DIR_ "/stations.txt", "r");
    if (!f) {
        if ((f = fopen(DIR_ "/stations.txt", "w"))) {
            fprintf(f, "# GTA6-FM internet radio stations.\n"
                       "# One per line: Station Name=http://host:port/path\n"
                       "# Lines starting with # are ignored.\n"
                       "# HTTP only - HTTPS will not work.\n"
                       "# SPOTIFY=spotify:// adds the Spotify Connect station (needs spotify.txt).\n#\n"
                       "SPOTIFY=spotify://\n"
                       "THE LYNX CLASSIC ROCK=http://rock-lynxradio.radioca.st/stream\n"
                       "90s90s Hits=http://streams.90s90s.de/pop/mp3-192/streams.90s90s.de/\n"
                       "101 SMOOTH JAZZ=http://jking.cdnstream1.com/b22139_128mp3\n"
                       "Bassdrive DnB=http://bassdrive.radioca.st:8702/\n"
                       "Radio 105=http://icecast.unitedradio.it/Radio105.mp3\n"
                       "Nightwave Plaza=http://radio.plaza.one/mp3\n"
                       "Hard Rock Heaven=http://hydra.cdnstream.com/1521_128\n"
                       "Your Classical Relax=http://relax.stream.publicradio.org/relax.mp3\n");
            fclose(f);
        }
        if (!(f = fopen(DIR_ "/stations.txt", "r"))) return;   /* just written: its stations count from this run */
    }
    char l[512];
    while (fgets(l, sizeof l, f) && g_nt < MAXT) {
        size_t len = strlen(l);
        while (len && (l[len - 1] == '\n' || l[len - 1] == '\r')) l[--len] = 0;
        if (!len || l[0] == '#') continue;
        if (strstr(l, "spotify://")) { g_tracks[g_nt++] = strdup(l); continue; }
        char *url = strstr(l, "http://");
        if (!url) url = strstr(l, "https://");
        if (!url) continue;
        char *eq = strchr(l, '=');
        if (eq && eq < url) {
            g_tracks[g_nt++] = strdup(l);
        } else {
            g_tracks[g_nt++] = strdup(url);
        }
    }
    fclose(f);
}
static int cmp(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

// Virtual "Spotify" station: an entry with a spotify:// URL in the playlist.
// Selecting it pauses the local radio and plays the PS5 Spotify app via Connect.
#define SPOTIFY_URL   "spotify://"
#define SPOTIFY_ENTRY "SPOTIFY=" SPOTIFY_URL
static int g_sp_idx = -1;
static int is_spotify_track(const char *t) { return t && strstr(t, SPOTIFY_URL) != NULL; }
static void place_spotify_station(void) {
    int at = -1;
    for (int j = 0; j < g_nt; j++) if (is_spotify_track(g_tracks[j])) { at = j; break; }
    if (at < 0) {                     /* always offer it: manual mode needs no setup */
        if (g_nt >= MAXT) return;
        g_tracks[g_nt] = strdup(SPOTIFY_ENTRY);
        at = g_nt++;
    }
    // Spotify always goes first in the list so L2/R2 on the wheel reaches it predictably.
    char *x = g_tracks[at];
    memmove(&g_tracks[1], &g_tracks[0], sizeof g_tracks[0] * (size_t)at);
    g_tracks[0] = x;
    g_sp_idx = 0;
}

static const char *url_of(const char *track) {
    const char *url = strstr(track, "http://");
    if (!url) url = strstr(track, "https://");
    if (!url) return track;
    char *eq = strchr(track, '=');
    if (eq && eq < url) return eq + 1;
    return url;
}
static const char *title_of(const char *p, char *out, size_t n) {
    if (is_spotify_track(p)) {
        const char *eq = strchr(p, '=');
        size_t nlen = eq ? (size_t)(eq - p) : 0;
        if (!nlen) { snprintf(out, n, "SPOTIFY"); return out; }
        if (nlen >= n) nlen = n - 1;
        memcpy(out, p, nlen);
        out[nlen] = 0;
        return out;
    }
    const char *url = strstr(p, "http://");
    if (!url) url = strstr(p, "https://");
    char *eq = strchr(p, '=');
    if (eq && url && eq < url) {
        size_t nlen = (size_t)(eq - p);
        if (nlen >= n) nlen = n - 1;
        memcpy(out, p, nlen);
        out[nlen] = 0;
        return out;
    }
    const char *b = strrchr(p, '/');
    snprintf(out, n, "%s", b ? b + 1 : p);
    char *dot = strrchr(out, '.');
    if (dot) *dot = 0;
    return out;
}

// ---------------- commands ----------------
enum { C_NONE, C_NEXT, C_PREV, C_STOP, C_SPOTIFY };
static int g_paused;
static int g_auto_pause;
static int g_custom_active;
static int g_inveh = -1;
static char g_title[256];
static double g_start_time;
static int g_tracks_played;
static int g_stream_errors;
static int g_decode_errors;
static int g_svc_lost;
static int g_game_ok;
static pid_t g_nohooks;   /* 01.003.001: our own radio, nothing written into this game */
static double g_gpoll, g_vpoll;
static void apply_pause(void) {
    int eff = g_user_pause || g_auto_pause || g_spotify_mode;
    if (eff == g_paused) return;
    g_paused = eff;
    L("apply_pause: %s (user=%d auto=%d)", eff ? "PAUSE" : "RESUME", g_user_pause, g_auto_pause);
    pkt(eff ? 6 : 7, NULL, 0);
    if (eff) {
        char empty[64] = {0};
        pkt(10, empty, 64);
        if (!g_spotify_mode) game_update_name(NULL);   /* Spotify keeps its own label */
    } else if (g_title[0]) {
        write_nowplaying(g_title);
        game_update_name(g_title);
    }
}
static void apply_mode(void) {
    if (g_game_ok) {
        int c = game_poll_custom();
        g_custom_active = c == 1;
        if (c == 0) {
            g_auto_pause = 1;
        } else if (c == 1) {
            g_auto_pause = g_mode_car && g_inveh != 1;
        } else {
            g_auto_pause = g_mode_car;
        }
    } else {
        g_auto_pause = g_mode_car && g_inveh != 1;
    }
    apply_pause();
}
static void update_spotify_ui(void) {
    if (!g_spotify_mode || now_s() - g_spotify_ui_t < 0.75) return;
    g_spotify_ui_t = now_s();
    char np[128];
    if (!vr_spotify_api_ready() || !vr_spotify_nowplaying(np, sizeof np)) {
        /* Manual mode: use the track the injected Spotify script reports, if any. */
        char br[110];
        if (vr_spotify_bridge_alive() && vr_spotify_bridge_nowplaying(br, sizeof br) >= 0 && br[0])
            snprintf(np, sizeof np, "SPOTIFY: %s", br);
        else
            snprintf(np, sizeof np, "SPOTIFY");
    }
    if (strcmp(np, g_last_spotify_ui)) {
        snprintf(g_last_spotify_ui, sizeof g_last_spotify_ui, "%s", np);
        write_nowplaying(np);
        L("Spotify now playing: %s", np);
    }
    /* Every tick: the wheel text object may only become writable later, and the
       game can reset it; game_update_name() only writes when the text differs. */
    game_update_name(np);
}

static double g_readd_t;
static int poll_game(void) {
    double t = now_s();
    if (g_nohooks) {
        if (game_pad_skip()) return C_NEXT;
        if (t - g_gpoll < 0.5) return C_NONE;
        g_gpoll = t;
        if (game_find_any_gta() != g_nohooks) return C_STOP;
        int v = game_in_vehicle();
        if (v >= 0 && v != g_inveh) { L("vehicle: %s", v ? "in" : "out"); g_inveh = v; }
        apply_mode();
        return C_NONE;
    }
    /* Pad every loop pass (20-50 ms): a quick R2/L2 tap on the open wheel is shorter than 0.25 s. */
    if (g_game_ok) {
        int pad = game_poll_pad();
        if (pad == 1) return C_NEXT;
        if (pad == -1) return C_PREV;
        if (pad == 2 && g_sp_idx >= 0) return C_SPOTIFY;   /* no station in the all-in-one */
    }
    if (t - g_gpoll < 0.25) return C_NONE;
    g_gpoll = t;
    if (g_game_ok && t - g_vpoll >= 0.25) {
        g_vpoll = t;
        int v = game_in_vehicle();
        if (v >= 0 && v != g_inveh) { L("vehicle: %s", v ? "in" : "out"); g_inveh = v; }
    }
    int was_custom = g_custom_active;
    apply_mode();
    if (g_custom_active && !was_custom) {
        L("Custom station selected -> resume");
        notify("Custom radio playing");
    } else if (!g_custom_active && was_custom) {
        L("Custom station deselected -> pause");
    }
    if (g_game_ok && g_custom_active) {
        if (g_spotify_mode) update_spotify_ui();
        else game_update_name(g_title);
    }
    if (g_game_ok && t - g_readd_t >= 10.0) {
        g_readd_t = t;
        if (game_check_readd()) {
            for (int retry = 0; retry < 15; retry++) {
                if (game_add_custom() == 0) break;
                usleep(2000000);
            }
        }
    }
    return C_NONE;
}
static double g_cmd_t;
static int g_ctl = -1, g_ctl_main = -1, g_ctl_legacy = -1;
static int g_cur;
static void set_reply(char *reply, size_t reply_size, const char *value) {
    if (reply && reply_size) snprintf(reply, reply_size, "%s", value ? value : "");
}
static int do_cmd(const char *c, char *reply, size_t reply_size) {
    if (!strncmp(c, "spotify", 7) && (c[7] == 0 || c[7] == ' ')) {
        const char *sub = c + 7;
        while (*sub == ' ') sub++;
        if (!strcmp(sub, "station") || !strcmp(sub, "open")) {
            set_reply(reply, reply_size, "OK|Sintonizando la emisora SPOTIFY");
            return C_SPOTIFY;
        }
        if (!strcmp(sub, "on")) {
            char state[512];
            int rc = vr_spotify_command("status", state, sizeof state);
            if (rc || strncmp(state, "STATE|1|1|", 9)) {
                set_reply(reply, reply_size, rc ? state : "ERR|PS5_NOT_FOUND|No se detecta PS5 en Spotify Connect; abre Spotify y selecciónala en el bridge");
                return C_NONE;
            }
            g_spotify_mode = 1;
            apply_pause();
            g_last_spotify_ui[0] = 0;
            update_spotify_ui();
            set_reply(reply, reply_size, "OK|Spotify mode ON; radio local pausada");
            notify("Spotify mode ON");
            return C_NONE;
        }
        if (!strcmp(sub, "off") || !strcmp(sub, "stop")) {
            char ignored[256];
            (void)vr_spotify_command("pause", ignored, sizeof ignored);
            g_spotify_mode = 0;
            g_last_spotify_ui[0] = 0;
            apply_mode();
            set_reply(reply, reply_size, "OK|Spotify mode OFF; radio local reanudada");
            notify("Spotify mode OFF");
            return C_NONE;
        }
        char result[512];
        int rc = vr_spotify_command(sub, result, sizeof result);
        if (!rc && (!strncmp(sub, "play", 4) || !strncmp(sub, "next", 4) ||
                    !strncmp(sub, "prev", 4) || !strncmp(sub, "volume", 6))) {
            g_spotify_mode = 1;
            apply_pause();
            g_last_spotify_ui[0] = 0;
            update_spotify_ui();
        }
        set_reply(reply, reply_size, result);
        if (rc) L("Spotify command failed: %s", result);
        else L("Spotify command: %s", sub);
        return C_NONE;
    }
    if (!strcmp(c, "spotless")) {
        int rc = vr_spotless_launch(VR_SPOTLESS_ALWAYS, Ls);
        set_reply(reply, reply_size, rc > 0 ? "OK|Spotless lanzado: abre Spotify en su pantalla de login" : "ERR|Spotless no se pudo lanzar");
        return C_NONE;
    }
    if (!strncmp(c, "mode", 4)) {
        const char *m = c + 4; while (*m == ' ') m++;
        g_mode_car = strncmp(m, "always", 6) != 0;
        apply_mode();
        notify("mode: %s", g_mode_car ? "in vehicles" : "everywhere");
        return C_NONE;
    }
    if (!strncmp(c, "next", 4)) return C_NEXT;
    if (!strncmp(c, "prev", 4)) return C_PREV;
    if (!strncmp(c, "stop", 4)) return C_STOP;
    if (!strncmp(c, "pause", 5)) { g_user_pause = 1; apply_pause(); notify("paused"); }
    else if (!strncmp(c, "resume", 6)) {
        g_user_pause = 0; g_auto_pause = 0; g_mode_car = 0;
        apply_pause();
        notify("playing (always-on)");
    }
    else if (!strncmp(c, "vol", 3)) { g_volume = atoi(c + 3); set_volume(g_volume); notify("volume %d", g_volume); }
    return C_NONE;
}
static void do_diag(struct sockaddr_in *from, socklen_t fl) {
    long svc_q = ping();
    double up = now_s() - g_start_time;
    int ns = 0;
    for (int j = 0; j < g_nt; j++)
        if (vr_is_stream(url_of(g_tracks[j]))) ns++;
    char d[2048];
    int n = snprintf(d, sizeof d,
        "=== GTA6-FM diag ===\n"
        "uptime: %.0fs\n"
        "state: %s (user_pause=%d auto_pause=%d)\n"
        "mode: %s\n"
        "track: %d/%d  \"%s\"\n"
        "playlist: %d total (%d local, %d streams), shuffle=%d\n"
        "volume: %d\n"
        "game: pid %d, vehicle=%s, custom=%s, caves=%s\n"
        "svc ping: %s (buf=%ld frames)\n"
        "tracks played: %d\n"
        "stream errors: %d\n"
        "decode errors: %d\n"
        "svc lost count: %d\n",
        up,
        g_paused ? "paused" : "playing", g_user_pause, g_auto_pause,
        g_mode_car ? "car" : "always",
        g_cur + 1, g_nt, g_title,
        g_nt, g_nt - ns, ns, g_shuffle,
        g_volume,
        (int)game_get_pid(),
        g_inveh == 1 ? "yes" : g_inveh == 0 ? "no" : "unknown",
        g_custom_active ? "ACTIVE" : "no",
        g_game_ok ? "installed" : "none",
        svc_q >= 0 ? "OK" : "FAIL", svc_q,
        g_tracks_played,
        g_stream_errors,
        g_decode_errors,
        g_svc_lost);
    sendto(g_ctl, d, n, 0, (struct sockaddr *)from, fl);
    L("diag requested, replied %d bytes", n);
}
static int poll_cmd(void) {
    int r = C_NONE;
    char c[128];
    struct sockaddr_in from;
    socklen_t fl = sizeof from;
    ssize_t n;
    for (int k = 0; k < 2 && r == C_NONE; k++) {
    g_ctl = k ? g_ctl_legacy : g_ctl_main;   /* replies go back through the socket that got the command */
    fl = sizeof from;
    while (r == C_NONE && g_ctl >= 0 && (n = recvfrom(g_ctl, c, sizeof c - 1, MSG_DONTWAIT, (struct sockaddr *)&from, &fl)) > 0) {
        c[n] = 0;
        while (n && (c[n - 1] == '\n' || c[n - 1] == '\r')) c[--n] = 0;
        L("ctl: %s", c);
        if (!strncmp(c, "status", 6)) {
            char a[400];
            int m = snprintf(a, sizeof a, "%s %d/%d vol %d mode %s %s spotify=%s",
                             g_paused ? "paused" : "playing", g_cur + 1, g_nt,
                             g_volume, g_mode_car ? "car" : "always", g_title,
                             g_spotify_mode ? "on" : "off");
            sendto(g_ctl, a, m, 0, (struct sockaddr *)&from, fl);
            continue;
        }
        if (!strncmp(c, "diag", 4)) {
            do_diag(&from, fl);
            continue;
        }
        char reply[512] = {0};
        int is_spotify = !strncmp(c, "spotify", 7) || !strcmp(c, "spotless");
        r = do_cmd(c, reply, sizeof reply);
        if (is_spotify && reply[0])
            sendto(g_ctl, reply, strlen(reply), 0, (struct sockaddr *)&from, fl);
    }
    }
    update_spotify_ui();
    if (r != C_NONE || now_s() - g_cmd_t < 0.5) return r;
    g_cmd_t = now_s();
    drain_service_log();
    FILE *f = fopen(DIR_ "/cmd.txt", "r");
    if (!f) return C_NONE;
    if (!fgets(c, sizeof c, f)) c[0] = 0;
    fclose(f);
    unlink(DIR_ "/cmd.txt");
    return do_cmd(c, NULL, 0);
}

static int wait_room(void) {
    for (;;) {
        int c = poll_cmd();
        if (!c) c = poll_game();
        if (c) return c;
        if (g_paused) { usleep(20000); continue; }
        long q = ping();
        if (q < 0) {
            g_svc_lost++;
            if (g_svc_lost <= 3 || (g_svc_lost % 100) == 0)
                L("ping failed (svc_lost=%d)", g_svc_lost);
            return C_NONE;
        }
        if (q < HIGH) return C_NONE;
        usleep(20000);
    }
}

static int play(const char *path) {
    unsigned rate = 0, ch = 0;
    vr_dec *d = vr_open(path, &rate, &ch);
    if (!d) {
        L("cannot open %s", path);
        g_decode_errors++;
        usleep(500000);
        int pending = poll_cmd();
        return pending ? pending : C_NEXT;
    }
    g_tracks_played++;
    title_of(path, g_title, sizeof g_title);
    if (!g_paused)
        write_nowplaying(g_title);
    L("playing %s (%u Hz, %u ch)", path, rate, ch);
    static int16_t in[CHUNK * 8];
    static int16_t src[(CHUNK + 1) * 2];
    static int16_t out[PKT * 2];
    double step = rate / 48000.0, pos = 0;
    int k = 0, have_last = 0, cmd = C_NONE;
    for (;;) {
        long got = vr_read(d, in, CHUNK);
        if (got <= 0) break;
        if (!have_last) { src[0] = 0; src[1] = 0; }
        for (long i = 0; i < got; i++) {
            int l = in[i * ch], r = ch > 1 ? in[i * ch + 1] : l;
            src[2 * (i + 1)] = (int16_t)l;
            src[2 * (i + 1) + 1] = (int16_t)r;
        }
        if (!have_last) { src[0] = src[2]; src[1] = src[3]; have_last = 1; }
        for (; pos < (double)got; pos += step) {
            int i = (int)pos;
            double f = pos - i;
            out[2 * k] = (int16_t)((1 - f) * src[2 * i] + f * src[2 * i + 2]);
            out[2 * k + 1] = (int16_t)((1 - f) * src[2 * i + 1] + f * src[2 * i + 3]);
            if (++k == PKT) {
                if ((cmd = wait_room())) goto done;
                pkt(2, out, PKT * 4);
                k = 0;
            }
        }
        pos -= (double)got;
        src[0] = src[2 * got];
        src[1] = src[2 * got + 1];
    }
    if (k) pkt(2, out, k * 4);
done:
    vr_close(d);
    return cmd;
}

static int play_stream(const char *url) {
    unsigned rate = 0, ch = 0;
    char stitle[256];
    vr_stream *s = vr_stream_open(url, &rate, &ch, stitle, sizeof stitle);
    if (!s) {
        L("cannot open stream %s", url);
        g_stream_errors++;
        usleep(500000);
        int pending = poll_cmd();
        return pending ? pending : C_NEXT;
    }
    g_tracks_played++;
    if (!g_title[0])
        snprintf(g_title, sizeof g_title, "%s", stitle);
    if (!g_paused)
        write_nowplaying(g_title);
    L("streaming %s (%u Hz, %u ch)", url, rate, ch);
    static int16_t in[CHUNK * 8];
    static int16_t src[(CHUNK + 1) * 2];
    static int16_t out[PKT * 2];
    double step = rate / 48000.0, pos = 0;
    int k = 0, have_last = 0, cmd = C_NONE;
    int title_cnt = 0;
    for (;;) {
        long got = vr_stream_read(s, in, CHUNK);
        if (got <= 0) break;
        if (!have_last) { src[0] = 0; src[1] = 0; }
        for (long i = 0; i < got; i++) {
            int l = in[i * ch], r = ch > 1 ? in[i * ch + 1] : l;
            src[2 * (i + 1)] = (int16_t)l;
            src[2 * (i + 1) + 1] = (int16_t)r;
        }
        if (!have_last) { src[0] = src[2]; src[1] = src[3]; have_last = 1; }
        for (; pos < (double)got; pos += step) {
            int i = (int)pos;
            double f = pos - i;
            out[2 * k] = (int16_t)((1 - f) * src[2 * i] + f * src[2 * i + 2]);
            out[2 * k + 1] = (int16_t)((1 - f) * src[2 * i + 1] + f * src[2 * i + 3]);
            if (++k == PKT) {
                if ((cmd = wait_room())) goto done;
                pkt(2, out, PKT * 4);
                k = 0;
            }
        }
        pos -= (double)got;
        src[0] = src[2 * got];
        src[1] = src[2 * got + 1];
        if (++title_cnt >= 50) {
            title_cnt = 0;
            const char *t = vr_stream_title(s);
            if (strcmp(g_title, t)) {
                snprintf(g_title, sizeof g_title, "%s", t);
                if (!g_paused)
                    write_nowplaying(g_title);
                L("now playing: %s", g_title);
            }
        }
    }
    if (k) pkt(2, out, k * 4);
done:
    L("stream ended (%s)", vr_stream_alive(s) ? "command" : "disconnected");
    vr_stream_close(s);
    return cmd;
}

// ---------------- Spotify station ----------------
// The audio comes from the PS5 Spotify app (Spotify Connect); the game's Custom
// station stays silent while it plays. Spotify follows the same rules as the radio:
// it pauses when you leave the vehicle or tune another station, and resumes after.
static void spotify_manual_hint(void) {
    notify("SPOTIFY: abre la app Spotify y controla la musica con el boton PS > Musica");
}

static int play_spotify(void) {
    char r[512];
    g_tracks_played++;
    snprintf(g_title, sizeof g_title, "SPOTIFY");
    g_spotify_mode = 1;            /* silences GTA6-FM; the Custom slot is silent in game */
    g_last_spotify_ui[0] = 0;
    apply_pause();
    int api = vr_spotify_api_ready();
    if (api) notify("Emisora SPOTIFY");
    else spotify_manual_hint();
    L("Spotify station tuned (%s)", api ? "API control" : "manual, no Premium/API");
    int sp_on = -1, cmd = C_NONE, warned = 0, hold = 0;
    double retry_t = 0;
    for (;;) {
        cmd = poll_cmd();
        if (!cmd) cmd = poll_game();
        if (cmd == C_SPOTIFY) {           /* already on Spotify: Square on the wheel */
            if (vr_spotify_is_configured() && !vr_spotify_is_authorized()) {
                (void)vr_spotify_command("login", r, sizeof r);
                L("Spotify login: %s", r);
            } else if (!vr_spotify_api_ready()) {
                spotify_manual_hint();
            } else {
                hold = !hold;
                notify("%s", hold ? "Spotify en pausa" : "Spotify reproduciendo");
            }
            cmd = C_NONE;
        }
        if (cmd) break;
        if (!g_spotify_mode) { cmd = C_NEXT; break; }   /* "spotify off" leaves the station */

        int now_api = vr_spotify_api_ready();
        if (now_api != api) {             /* e.g. Premium became active, or got blocked */
            api = now_api;
            sp_on = -1;
            g_last_spotify_ui[0] = 0;
            L("Spotify station: switched to %s", api ? "API control" : "manual mode");
            if (api) notify("Spotify: control automatico activado");
            else spotify_manual_hint();
        }
        int want = !hold && !g_user_pause && !g_auto_pause;
        if (api && want != sp_on && now_s() >= retry_t) {
            int rc = vr_spotify_command(want ? "play" : "pause", r, sizeof r);
            if (rc) {
                L("Spotify station: %s failed: %s", want ? "play" : "pause", r);
                if (want && !warned && vr_spotify_api_ready()) { notify("Spotify: %.120s", r); warned = 1; }
                retry_t = now_s() + 5.0;
            } else {
                sp_on = want;
                warned = 0;
                L("Spotify station: %s", want ? "play" : "pause");
            }
        }
        update_spotify_ui();
        usleep(50000);
    }
    if (api && sp_on == 1) (void)vr_spotify_command("pause", r, sizeof r);
    g_spotify_mode = 0;
    g_last_spotify_ui[0] = 0;
    L("Spotify station left");
    return cmd;
}

#define MENU_PATCHES DIR_ "/leonida-patches"
#define MENU_IN_FG   DIR_ "/menu-en-generador"  /* left by v5 and v6 */
#define FG_DIR        "/data/frame gen next by LenonART"
#define TRAINER_SWITCH FG_DIR "/ps5-fg-trainer"
#define TRAINER_ASKED  FG_DIR "/ps5-fg-trainer-pedido"
#define FG_REPORT      FG_DIR "/ps5-framegen-logs/ps5-fg-loader.txt"
#define SHARED_GAME  DIR_ "/juego-compartido"   /* the generator (native/one/neighbours.h) keeps clear of YTRadio's places */
static volatile int g_fg_sent;   /* the generator is armed for the next start */
// All-in-one build. Order matters: ps5debug first (the Mod Menu goes in through it), then the generator,
// which has to be waiting before the game opens. The Mod Menu goes last, into an open session (menu_thread).
/* one step of the start: in the log and on screen */
static void step(const char *msg) {
    L("STEP %s", msg);
    show(msg);
}
/* Firmware 14.xx (firmware.h): the generator, the radio and the menu wait until the game's code was seen to be open. */
static int g_fw14_go;   /* seen readable in this session: the parts may be sent before the next start */
static struct fw_gate g_gate;
static int g_hidden;   /* this start of the game hides its code: only the menu goes in */
/* The short file for the player to send: what became of each part (route.h). Written whole each time. */
#define REPORT_FILE LOG_DIR "/estado.txt"
static struct report g_report;
static pthread_mutex_t g_report_lock = PTHREAD_MUTEX_INITIALIZER;
static void report_write(void) {
    char b[1024];
    const int n = report_text(&g_report, b, sizeof b);
    FILE *f = fopen(REPORT_FILE, "w");
    if (!f) return;
    fwrite(b, 1, n < (int)sizeof b ? (size_t)n : sizeof b - 1, f);
    fclose(f);
}
static void report(enum part p, const char *fmt, ...) {
    pthread_mutex_lock(&g_report_lock);
    va_list a;
    va_start(a, fmt);
    vsnprintf(g_report.part[p], sizeof g_report.part[p], fmt, a);
    va_end(a);
    for (char *c = g_report.part[p]; *c; c++) if (*c == '\n') *c = ' ';
    report_write();
    pthread_mutex_unlock(&g_report_lock);
}
/* On some consoles the game is loaded at another address every time. The generator's part for any game finds its way there; Miami
 * YTRadio and game.c do not, so the radio goes through the menu and the menu finds the session by itself. */
#ifdef VR_EXTRAS
void vr_klock_hold(void);
void vr_klock_release(void);
#else
static void vr_klock_hold(void) {}
static void vr_klock_release(void) {}
#endif
static intptr_t game_base(pid_t pid) {
    vr_klock_hold();   /* it reads the kernel without the lock's wrappers (klock.c), and several threads ask */
    const intptr_t at = fw_game_base(pid);
    vr_klock_release();
    return at;
}
static int game_moved(pid_t pid) {
    if (pid <= 0 || game_base(pid) == FW_USUAL_BASE) return 0;
    if (g_fw14) return 1;
    sleep(1);   /* below 14.00 no console showed this yet: one odd answer while the game starts is not enough */
    return game_base(pid) != FW_USUAL_BASE;
}
#define YT_MENU_ONLY "/data/vi-ytm/solo-menu.txt"   /* there: YTRadio never looks at the game, its sound goes to the menu */
static void ytradio_menu_only(int on) {
    remove(YT_MENU_ONLY);
    if (!on) return;
    mkdir("/data/vi-ytm", 0777);
    FILE *f = fopen(YT_MENU_ONLY, "w");
    if (f) fclose(f);
    else L("ytradio: could not write " YT_MENU_ONLY);
}

static void launch_extras(void) {
    if (!vr_extra_bundled(VR_X_PS5DEBUG)) return;
    char fw[8];
    fw_text(kernel_get_fw_version(), fw);
    const enum route way = route_for(kernel_get_fw_version());
    g_fw14 = way == ROUTE_14;
    L("firmware %s (0x%08x): %s", fw, kernel_get_fw_version(),
      g_fw14 ? "route 14.xx, the game is looked at first" : "classic route, the order, waits and memory of v22");
    snprintf(g_report.head, sizeof g_report.head, "Todo en UNO v39, firmware %s, %s", fw, route_name(way));
    report(PART_GAME, "aun no se ha abierto");
    if (!g_fw14) ytradio_menu_only(0);   /* the radio looks at the game by itself here */
    int open = game_find_any_gta() > 0;
    /* v5 and v6 had the generator switch its TRAINER on for 01.003.001; Open Leonida does that job now */
    remove(MENU_IN_FG);
    if (!access(TRAINER_ASKED, F_OK)) {   /* we switched it on, not the player */
        remove(TRAINER_SWITCH);
        remove(TRAINER_ASKED);
    }
    remove(MENU_PATCHES);   /* left by v3: this menu has no code in the game's padding, game.c keeps its usual layout */
    if (g_ytradio) {
        FILE *f = fopen(SHARED_GAME, "w");
        if (f) fclose(f);
        L("shared game: %s", f ? "the generator goes around YTRadio" : "could not write " SHARED_GAME);
    } else remove(SHARED_GAME);
    char first[96];
    snprintf(first, sizeof first, "Todo en UNO: firmware %s, %s\nArrancando paso a paso", fw, route_name(way));
    step(first);
    if (vr_ps5debug_running()) L("ps5debug: already running, not launched again");
    else if (!g_ps5debug) L("ps5debug: off in radio.txt");
    else if (vr_extra_launch(g_fw14 ? VR_X_PS5DEBUG14 : VR_X_PS5DEBUG, Ls)) g_problem = "ps5debug";
    else {
        int up = 0;
        for (int i = 0; i < 40 && !up; i++) { usleep(500000); up = vr_ps5debug_running(); }
        L("ps5debug: %s", up ? "listening on port 744" : "no answer on port 744 after 20 s");
        if (!up) g_problem = "ps5debug";
    }
    report(PART_DEBUG, vr_ps5debug_running() ? "listo" : g_ps5debug ? "no respondio" : "apagado en radio.txt");
    step(vr_ps5debug_running() ? "1/4 debug NG: listo" : g_ps5debug ? "1/4 debug NG: NO respondio" : "1/4 debug NG: apagado en radio.txt");
    if (g_ytradio) {
        const int r = vr_spotless_launch(g_spotless, Ls);
        report(PART_SPOTLESS, r < 0 ? "no se pudo lanzar" : r ? "enviado" : "ya estaba instalado");
        step(r < 0 ? "2/4 Spotless: NO se pudo lanzar" : r ? "2/4 Spotless: enviado" : "2/4 Spotless: ya estaba instalado");
        sleep(3);
    }
    if (g_fw14 && !open && fw_known_copy(kernel_get_fw_version(), Ls)) g_fw14_go = 1;   /* straight to the next start */
    if (g_fw14 && !g_fw14_go) {
        L("firmware 14.xx: generator, radio and menu not sent yet");
        report(PART_FRAMEGEN, "en espera, primero se revisa el juego");
        step("3/4 generador: en espera, primero reviso el juego (firmware 14.xx)");
        return;
    }
    int armed = g_framegen && vr_extra_running(VR_X_FRAMEGEN);
    if (g_framegen) {
        if (open) {
            L("framegen: GTA VI is already open, not launched: it goes in when the game closes");
            g_problem = "cierra el juego y vuelve a abrirlo para el generador";
        } else if (vr_extra_launch(VR_X_FRAMEGEN, Ls)) g_problem = "el generador no se pudo lanzar";
        else {   /* it stays resident and sends its two payloads itself: let both arrive before the next one */
            int t = 0;
            while (!(armed = vr_extra_running(VR_X_FRAMEGEN)) && t < 25) { sleep(1); t++; }
            L("framegen: %s", armed ? "resident and armed" : "sent, but not armed after 25 s (see its own logs)");
            if (!armed) g_problem = "el generador no respondio";
            g_fg_sent = 1;
            sleep(3);
        }
    }
    report(PART_FRAMEGEN, !g_framegen ? "apagado en radio.txt" : armed ? "listo, espera al juego" : "no quedo listo");
    step(!g_framegen ? "3/4 generador: apagado en radio.txt" : armed ? "3/4 generador: listo" : "3/4 generador: NO esta listo");
    /* The radio is Miami YTRadio: it hooks the same wheel sites and hidden station as our own
       game hooks, so with it on GTA6-FM installs nothing in the game (see main). */
    if (g_ytradio && g_fw14) L("ytradio: sent once the game is open and was looked at");
    else if (g_ytradio && vr_extra_running(VR_X_YTRADIO)) L("ytradio: already running, not launched again");
    else if (g_ytradio && vr_extra_launch(VR_X_YTRADIO, Ls)) g_problem = "la radio no se pudo lanzar";
    if (g_ytradio && !g_fw14) report(PART_RADIO, g_problem && strstr(g_problem, "radio") ? "no se pudo lanzar" : "enviada, espera al juego");
}

static char g_fg_report[65536];   /* the menu thread's own, as fg_report_done last read it */
static int fg_report_says(const char *what) { return strstr(g_fg_report, what) != NULL; }
/* 1 when the generator's report, written since the game opened, says it is done */
static int fg_report_done(time_t since) {
    char *const b = g_fg_report;
    b[0] = 0;
    struct stat st;
    int fd = open(FG_REPORT, O_RDONLY);
    if (fd < 0) return 0;
    ssize_t n = 0;
    if (!fstat(fd, &st) && st.st_mtime >= since) {
        if (st.st_size > (off_t)sizeof g_fg_report - 1) lseek(fd, -(off_t)(sizeof g_fg_report - 1), SEEK_END);
        n = read(fd, b, sizeof g_fg_report - 1);
    }
    close(fd);
    if (n <= 0) return 0;
    b[n] = 0;
    return strstr(b, "ps5-fg: done") != NULL;
}

/* Sends the Mod Menu once per game, when the session is open and the generator has finished loading. */
#define MIRROR_FG       "/data/frame gen next by LenonART/ps5-framegen-logs"
#define MIRROR_OTHER    "/data/frame gen next by LenonART/otros-juegos/ps5-framegen-logs"
#define MIRROR_SPOTLESS "/data/spotless/watcher.log"
#define MENU_LOG        "/data/openleonida/loader.log"
#define MENU_SETTINGS   "/data/openleonida/settings.ini"
#define MENU_SIDE_DONE  "/data/todo-en-uno/menu-izquierda"
#define FG_SWITCH       "/data/frame gen next by LenonART/ps5-fg-menukey-"
/* Every log in one folder. The generator and Spotless keep writing where they always did (the launcher reads the
 * generator's report there); this copies their text logs into LOG_DIR each time they change. */
static void mirror_one(const char *from, const char *to) {
    struct stat a, b;
    if (stat(from, &a) || !S_ISREG(a.st_mode) || a.st_size > 4 * 1024 * 1024) return;
    if (!stat(to, &b) && b.st_size == a.st_size && b.st_mtime >= a.st_mtime) return;
    FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
    char buf[4096];
    for (size_t n; out && (n = fread(buf, 1, sizeof buf, in)) > 0;) fwrite(buf, 1, n, out);
    if (out) fclose(out);
    if (in) fclose(in);
}
static void mirror_dir(const char *dir, const char *prefix) {
    DIR *d = opendir(dir);
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        const char *x = strrchr(e->d_name, '.');
        if (!x || (strcmp(x, ".txt") && strcmp(x, ".log"))) continue;
        if (!strcmp(e->d_name, "ps5-fg-arranque-abierto.txt")) continue;   /* a mark that comes and goes: an old copy misleads */
        char from[512], to[512];
        snprintf(from, sizeof from, "%s/%s", dir, e->d_name);
        snprintf(to, sizeof to, LOG_DIR "/%s%s", prefix, e->d_name);
        mirror_one(from, to);
    }
    closedir(d);
}
static void mirror_logs(void) {
    remove(LOG_DIR "/ps5-fg-arranque-abierto.txt");   /* copied by v36, v37 and v38 */
    mirror_dir(MIRROR_FG, "");
    mirror_dir(MIRROR_OTHER, "otros-juegos-");
    mirror_one(MIRROR_SPOTLESS, LOG_DIR "/spotless-watcher.log");
    mirror_one("/data/vi-ytm/payload.log", LOG_DIR "/ytradio-juego.log");
    mirror_one("/data/vi-ytm/radio.log", LOG_DIR "/ytradio.log");
}
static void *mirror_thread(void *arg) {
    (void)arg;
    for (;; sleep(10)) mirror_logs();
    return NULL;
}

/* Open Leonida's settings, whole; "" when there are none yet. */
static const char *menu_settings(char *b, size_t n) {
    FILE *f = fopen(MENU_SETTINGS, "rb");
    size_t k = f ? fread(b, 1, n - 1, f) : 0;
    if (f) fclose(f);
    b[k] = 0;
    return b;
}
/* Settings saved by an earlier version keep the menu on the right, under the generator's. Moved once: a side picked
 * later in its own Settings stays. */
static void menu_side(void) {
    static char b[65536];
    struct stat st;
    if (!stat(MENU_SIDE_DONE, &st)) return;
    if (!stat(MENU_SETTINGS, &st)) {
        if (st.st_size >= (off_t)sizeof b) return;
        menu_settings(b, sizeof b);
        if (side_to_left(b)) {
            FILE *f = fopen(MENU_SETTINGS ".nuevo", "wb");
            const size_t n = strlen(b);
            int ok = f && n == (size_t)st.st_size && fwrite(b, 1, n, f) == n;
            if (f && fclose(f)) ok = 0;
            if (!ok || rename(MENU_SETTINGS ".nuevo", MENU_SETTINGS)) {
                L("menu: could not move it to the left");
                remove(MENU_SETTINGS ".nuevo");
                return;
            }
            L("menu: saved settings had it on the right, now on the left");
        }
    }
    FILE *f = fopen(MENU_SIDE_DONE, "wb");
    if (f) fclose(f);
}
/* How each menu opens, with the buttons picked in its own settings. */
static const char *fg_howto(void) {
    struct stat st;
    const int hold = !stat(FG_SWITCH "hold", &st), l3r3 = !stat(FG_SWITCH "l3r3", &st), l3r3h = !stat(FG_SWITCH "l3r3-hold", &st);
    if (hold + l3r3 + l3r3h != 1) return "L1 + R1 y clic en el panel tactil";
    return hold ? "manten L1 + R1 + panel tactil 1 s" : l3r3 ? "L3 + R3" : "manten L3 + R3 1 s";
}
static const char *menu_howto(void) {
    static char b[65536];
    menu_settings(b, sizeof b);
    return side_get(b, "open_left", 0) || side_get(b, "open_right", 0) ? "los botones que elegiste" : "R3 + cruceta derecha";
}

/* Follows Open Leonida's own log until it says the menu is in, or that it is not going to be. */
static void menu_result(int pid) {
    static char b[32768];
    size_t size = 0;
    double changed = now_s(), start = changed;
    char last[120], m[200];
    for (;; sleep(1)) {
        size_t n = 0;
        FILE *f = fopen(MENU_LOG, "r");
        if (f) {
            n = fread(b, 1, sizeof b - 1, f);
            fclose(f);
        }
        b[n] = 0;
        if (n != size) size = n, changed = now_s();
        const enum menu_log r = menu_log_read(b, (int)(now_s() - changed), last, sizeof last);
        if (r == MENU_LOG_IN) {
            L("menu: in the game after %d s", (int)(now_s() - start));
            report(PART_MENU, "dentro del juego");
            snprintf(m, sizeof m, "4/4 mod menu OK. Todo listo\nOpen Leonida: %s\nFrame Gen: %s", menu_howto(), fg_howto());
            show(m);
            return;
        }
        if (game_find_any_gta() != pid) {
            L("menu: the game closed while it was going in (last: %s)", last);
            report(PART_MENU, "el juego se cerro al cargarlo (ultimo: %s)", last);
            show("4/4 mod menu FALLO: el juego se cerro al cargarlo");
            return;
        }
        if (r == MENU_LOG_FAILED) {
            L("menu: not in (last: %s)", last[0] ? last : "nothing written");
            report(PART_MENU, "no entro: %s", last[0] ? last : "sin respuesta");
            snprintf(m, sizeof m, "4/4 mod menu FALLO: %s", last[0] ? last : "sin respuesta");
            show(m);
            return;
        }
    }
}

/* Miami YTRadio (01.002.001) takes the game's sound slot only while it is untouched, and Open Leonida can go on top of it but
 * not the other way round: the radio gets a minute to go first. 0 when the menu may go. */
#define RADIO_FIRST_S 60
static int menu_sound_ready(int pid) {
    int v = game_sound_slot(pid);
    for (int t = 0; v == SOUND_GAME && g_ytradio && !game_is_0103(pid) && t < RADIO_FIRST_S; t += 2) {
        sleep(2);
        if (game_find_any_gta() != pid) return -1;
        v = game_sound_slot(pid);
    }
    L("menu: sound slot: %s", v == SOUND_GAME ? "the game's own" : v == SOUND_YTRADIO ? "Miami YTRadio, the menu goes on top" : "unknown");
    if (!game_is_0103(pid)) report(PART_RADIO, v == SOUND_YTRADIO ? "dentro del juego" : v == SOUND_GAME ? "no entro en el juego" : "otra herramienta tiene el sonido");
    return v == SOUND_OTHER ? -1 : 0;
}
/* The menu brings memory of its own (its loader shares some of its with the game). Below 14.00 it is first given direct
 * memory of the game, which is what worked in v22; with none it goes as it is. */
static int menu_send(int pid) {
#ifdef VR_EXTRAS
    size_t n = 0;
    const uint8_t *elf = vr_extra_bytes(VR_X_MENU, &n);
    const size_t place = !g_fw14 && elf && !game_moved(pid) ? menu_given_at(elf, n) : 0;
    if (place) {
        const struct menu_given give = { vr_menu_room(pid, game_is_0103(pid), Ls), MENU_ROOM_SIZE };
        if (give.address) return vr_extra_send_with(VR_X_MENU, place, &give, sizeof give, Ls);
        L("menu: no memory of the game, its loader brings its own");
    }
#endif
    return vr_extra_send_with(VR_X_MENU, 0, "", 0, Ls);
}
/* A copy whose code the console hides (a bought one on 14.xx). Only the menu knows a way in that leaves the code alone:
 * its own loader waits for story mode, asks kstuff and says so on the screen when it does not answer. */
static void menu_alone(int pid) {
    L("menu: sent, it finds the game and waits for story mode by itself (pid %d)", pid);
    menu_side();
    remove(MENU_LOG);
    if (menu_send(pid)) show("Mod menu: no se pudo lanzar");
    else menu_result(pid);
}
#define FG_ANY_REPORT  MIRROR_OTHER "/ps5-fg-global.txt"
#define FG_ANY_WAIT_S  150
#define FG_MOVED_OPTICAL "/data/frame gen next by LenonART/ps5-fg-moved-optico-v30"   /* moved.h in the generator: the full one failed there */
#define FG_REACH 0x71838000   /* moved.h mv_reach: the whole game below 2 GiB */
/* The generator's part for any game: it goes in some 20 s after the game registers its picture. -1 closed, 0 not in, 1 in */
static int fg_any_result(int pid) {
    static char b[32768];
    for (const double from = now_s(); now_s() - from < FG_ANY_WAIT_S; sleep(2)) {
        size_t n = 0;
        FILE *f = fopen(FG_ANY_REPORT, "r");
        if (f) {
            n = fread(b, 1, sizeof b - 1, f);
            fclose(f);
        }
        b[n] = 0;
        if (game_find_any_gta() != pid) return -1;
        const enum fg_any r = fg_any_read(b);
        if (r != FG_ANY_BUSY) return r == FG_ANY_IN;
    }
    return 0;
}
/* A copy at another address whose code can be read and written: generator (for any game) first, then the menu. */
static void menu_moved(int pid) {
    L("moved copy: pid %d at %#lx", pid, (unsigned long)game_base(pid));
    const time_t opened = time(NULL) - 60;
    if (g_framegen && g_fg_sent && game_base(pid) < FG_REACH && access(FG_MOVED_OPTICAL, F_OK)) {
        /* the full one: it goes in once the world is there, and says "done" either way */
        L("moved copy: waiting for the full generator");
        const double from = now_s();
        int done = 0;
        while (!(done = fg_report_done(opened)) && now_s() - from < MENU_OPEN_FG_WAIT_S) {
            sleep(2);
            if (game_find_any_gta() != pid) { L("menu: the game closed before the generator was in"); return; }
        }
        const int in = done && fg_report_says("module loader returned 0");
        report(PART_FRAMEGEN, in ? "completo, dentro del juego" : done ? "no entro (ps5-fg-loader.txt)" : "no ha terminado");
        L("moved copy: full generator %s", in ? "in" : done ? "not in, see ps5-fg-loader.txt" : "has not said it is done");
        char m[200];
        snprintf(m, sizeof m, in ? "3/4 generador completo dentro\nPara abrir su menu: %s" : "3/4 generador completo: no entro en este inicio%.0s", fg_howto());
        show(m);
        sleep(MENU_FG_SETTLE_S);
    } else if (g_framegen && g_fg_sent) {
        const int in = fg_any_result(pid);
        if (in < 0) { L("menu: the game closed before the generator was in"); return; }
        report(PART_FRAMEGEN, in ? "flujo optico, dentro del juego" : "no entro (otros-juegos-ps5-fg-global.txt)");
        L("moved copy: generator %s", in ? "in" : "not in, see otros-juegos-ps5-fg-global.txt");
        if (!access(FG_MOVED_OPTICAL, F_OK)) L("moved copy: optical flow, the full generator failed here before (delete " FG_MOVED_OPTICAL " to try it again)");
        show(in ? "3/4 generador dentro (flujo optico x2)\nAhora va el menu. Entra en modo historia"
                : "3/4 generador: no entro en este inicio\nAhora va el menu. Entra en modo historia");
        sleep(5);
    }
    if (game_find_any_gta() == pid) menu_alone(pid);
}
static void *menu_thread(void *arg) {
    struct menu_state st = {0};
    time_t opened = 0;
    int pid = 0, told = 0, said = 0, hidden_done = 0, moved_done = 0;
    double since = 0, logged = 0;
    (void)arg;
    for (;; sleep(2)) {
        struct menu_seen g;
        const int hidden = g_fw14 ? __atomic_load_n(&g_hidden, __ATOMIC_ACQUIRE) : 0;
        if (hidden && hidden != hidden_done) {
            hidden_done = hidden;   /* never twice into the same game */
            menu_alone(hidden);
            continue;
        }
        if (g_fw14 && !fw_gate_menu(&g_gate, g_gate.pid)) continue;
        const int any = game_find_any_gta();
        if (game_moved(any)) {   /* game.c looks at the usual place: never here */
            if (any != moved_done) moved_done = any, menu_moved(any);
            continue;
        }
        game_menu_look(&g);
        g.wait_framegen = g_framegen && g_fg_sent;
        if (g.pid != pid) pid = g.pid, opened = time(NULL) - 4;
        g.classic = !g_fw14;
        g.fg_done = g.pid && g.wait_framegen && fg_report_done(opened);
        if (g.pid && !since) since = logged = now_s(), told = 0;
        if (!g.pid) since = 0;
        if (g.fg_done && said != g.pid) {
            char m[200];
            said = g.pid;
            report(PART_FRAMEGEN, fg_report_says("module loader returned 0") ? "dentro del juego" : "termino, pero no dice que entrara (ps5-fg-loader.txt)");
            snprintf(m, sizeof m, "Frame Gen activo\nPara abrir su menu: %s", fg_howto());
            show(m);
        }
        const enum menu_act act = menu_step(&st, &g, now_s());
        if (act == MENU_WAIT && g.pid && !st.sent && !st.over && now_s() - logged >= 30) {
            logged = now_s();
            L("menu: waiting, %d s: version %d, session %d, generator %s", (int)(logged - since), g.version_ok, g.session,
              !g.wait_framegen ? "not awaited" : g.fg_done ? "done" : "not done");
            report(PART_MENU, "esperando %d s: version %s, partida %s, generador %s", (int)(logged - since), g.version_ok ? "reconocida" : "aun no reconocida",
                   g.session ? "abierta" : "aun no vista", !g.wait_framegen ? "no se espera" : g.fg_done ? "terminado" : "sin terminar");
            if (logged - since >= 60 && told++ < 4) {
                show(!g.session ? "4/4 mod menu: esperando, aun no veo la partida" : "4/4 mod menu: esperando al generador");
            }
        }
        switch (act) {
        case MENU_WAIT: break;
        case MENU_SEND:
            show("4/4 mod menu: cargando, puede pausar unos segundos");
            L("menu: session open (pid %d)", g.pid);
            if (menu_sound_ready(g.pid)) {
                L("menu: not sent, nothing written");
                report(PART_MENU, "no se envio: otra herramienta ocupa el sonido del juego");
                show("4/4 mod menu FALLO: otra herramienta ocupa el sonido del juego");
                st.over = 1;
                break;
            }
            menu_side();
            remove(MENU_LOG);   /* its loader only adds to it: one start, one log */
            if (menu_send(g.pid)) show("4/4 mod menu FALLO: no se pudo lanzar");
            else menu_result(g.pid);
            st.over = 1;   /* never twice into the same game */
            break;
        case MENU_LOADED:
            L("menu: in the game");
            show("4/4 mod menu listo");
            break;
        case MENU_FAILED:
            L("menu: not in the game after %d s, see menu.log", MENU_CHECK_S);
            show("Mod Menu: no entro en el juego (carpeta /data/mod menu)");
            break;
        case MENU_OPEN_LEONIDA: break;   /* v9: one menu for both versions, this does not happen */
        case MENU_OTHER_VERSION:
            L("menu: this game is not GTA VI 01.002.001 as shipped: not sent, nothing written");
            report(PART_MENU, "version del juego no reconocida, no se envio nada");
            show("4/4 mod menu: no reconozco esta version del juego");
            break;
        }
    }
    return NULL;
}

/* All-in-one: one copy stays resident. 0 if this is it, -1 if one is already running. */
static int watch_lock(void) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return 0;
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(WATCH_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!bind(s, (struct sockaddr *)&a, sizeof a) && !listen(s, 1)) return 0;   /* left open on purpose */
    int busy = errno == EADDRINUSE;
    close(s);
    return busy ? -1 : 0;
}

/* The game closed: the radio ends with it, so it is sent again now (and the generator if it is not there),
   before the next start. Nothing is sent twice: each one is checked first (port or lock). */
#define FW14_STEP2 "PASO 2 de 2: abre GTA VI OTRA VEZ y entra en partida\nAhora si entran los mods"
static void rearm_extras(void) {
    if (g_fw14 && !g_fw14_go) { L("firmware 14.xx: no parts wait for the next start (it is looked at again)"); return; }
    /* The generator is a resident launcher: it arms itself again. Sent here only if it was never sent (the game was
       open at the start) or its process is gone; a second copy would end the first one. */
    if (g_framegen) {
        if (vr_framegen_resident()) { g_fg_sent = 1; L("framegen: resident, it arms itself again"); }
        else if (game_find_any_gta() > 0) L("framegen: the game is open again already, not sent");
        else if (vr_extra_relaunch(VR_X_FRAMEGEN, Ls)) notify("Generador: no se pudo relanzar (carpeta /data/mod menu)");
        else { g_fg_sent = 1; sleep(10); }
    }
    if (g_ytradio) {
        if (g_fw14) L("ytradio: sent once the game is open and was looked at");
        else if (vr_extra_running(VR_X_YTRADIO)) L("ytradio: still running, it takes the next start");
        else if (vr_extra_relaunch(VR_X_YTRADIO, Ls)) notify("Miami YTRadio: no se pudo relanzar (carpeta /data/mod menu)");
    }
    if (g_ps5debug && !vr_ps5debug_running()) L("ps5debug: port 744 no longer answers (not sent again)");
    L("NOTE ready for the next start");
    if (g_fw14) show(FW14_STEP2);
    else show("Todo en UNO listo para la proxima partida");
}

/* The radio of 01.003.001. Miami YTRadio only knows 01.002.001, so this is GTA6-FM's own player: local music and
 * internet stations through the PS5's audio service, on in vehicles. Returns when the game is closed. */
static void radio_0103(pid_t pid) {
    static int ready, failed;
    /* v14: off. Its speaker service injects into SceShellUI, and on 13.60 the console stopped opening the game
     * after v12 first got that far (stations.txt is read since then). */
    L("radio 003: off in this build (pid %d)", (int)pid);
    return;
    if (failed) return;
    if (!ready) {
        failed = 1;   /* cleared when everything is up */
        scan(DIR_);
        for (int u = 0; u < 8; u++) { char p[32]; snprintf(p, sizeof p, "/mnt/usb%d/radio", u); scan(p); }
        load_stations();
        int n = 0;   /* no Spotify station here */
        for (int i = 0; i < g_nt; i++) if (!is_spotify_track(g_tracks[i])) g_tracks[n++] = g_tracks[i];
        g_nt = n;
        if (!g_nt) { L("radio 003: no music or stations in " DIR_); return; }
        if (vr_inject_service(Ls) < 0) { L("radio 003: the speaker service could not start"); return; }
        g_sock = socket(AF_INET, SOCK_DGRAM, 0);
        struct timeval tv = {.tv_sec = 0, .tv_usec = 200 * 1000};
        setsockopt(g_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        memset(&g_to, 0, sizeof g_to);
        g_to.sin_family = AF_INET;
        g_to.sin_port = htons(SVC_PORT);
        g_to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ready = 1, failed = 0;
    }
    L("radio 003: on for pid %d (%d tracks and stations), %s; L3 + left = next", (int)pid, g_nt,
      g_mode_car ? "in vehicles" : "everywhere");
    game_use_0103(pid);
    g_nohooks = pid, g_inveh = -1;
    set_volume(g_volume);
    pkt_begin(pid);
    apply_mode();
    for (int i = 0, bad = 0;;) {
        g_cur = i;
        const char *turl = url_of(g_tracks[i]);
        title_of(g_tracks[i], g_title, sizeof g_title);
        const double from = now_s();
        int c = vr_is_stream(turl) ? play_stream(turl) : play(turl);
        if (c == C_STOP) break;
        bad = now_s() - from < 1 ? bad + 1 : 0;
        if (bad > 3) sleep(2);   /* nothing opens: not in a tight loop */
        if (game_find_any_gta() != pid) break;
        if (c == C_NEXT || c == C_PREV) pkt(8, NULL, 0);
        i = c == C_PREV ? (i + g_nt - 1) % g_nt : (i + 1) % g_nt;
    }
    pkt(8, NULL, 0);
    pkt(3, NULL, 0);
    g_nohooks = 0;
    L("radio 003: off");
}

/* 14.xx, once per start of the game */
static void look_at_code(pid_t pid) {
    if (!fw_gate_due(&g_gate, pid, g_fw14_go, now_s())) return;
    /* a start that has the parts in it is only looked at: the write test is for a clean one */
    const enum fw_code c = g_gate.armed ? fw_game_code(pid) : fw_game_try(pid, Ls);
    if (fw_gate_step(&g_gate, c, now_s()) == FW_NOTHING) return;
    char m[200];
    g_fw14_go = g_gate.open;
    L("firmware 14.xx: pid %d, code %d (%s), parts %s", (int)pid, (int)c, fw_code_text(c), g_gate.armed ? "already in this start" : "not in this start");
    if (!g_gate.open) fw_game_facts(pid, Ls);
    report(PART_GAME, "revisado: %s", fw_code_text(c));
    const int v = fw_game_version(pid), hidden = c == FW_CODE_PROTECTED && v, link = hidden || v != 2 || game_moved(pid);
    if (g_ytradio && ((g_gate.open && g_gate.armed) || hidden)) {
        /* its hooks are for 01.002.001; everywhere else it only gives its sound to the menu's own station */
        if (vr_extra_running(VR_X_YTRADIO)) L("ytradio: already running");
        else {
            ytradio_menu_only(link);
            L("ytradio: %s", link ? "for the menu's station only" : "into the game");
            report(PART_RADIO, link ? "enviada, suena por la emisora del menu" : "enviada");
            if (vr_extra_relaunch(VR_X_YTRADIO, Ls)) show("Miami YTRadio: no se pudo lanzar (carpeta /data/mod menu)");
        }
    }
    if (hidden) {
        report(PART_FRAMEGEN, "no puede entrar, el juego oculta su codigo");
        L("protected copy of 01.00%d.001 at %#lx: the generator cannot go in, the menu can", v, (unsigned long)game_base(pid));
        show("Copia protegida: el generador no puede entrar\nEl menu si, con kstuff cargado. Entra en modo historia");
        __atomic_store_n(&g_hidden, (int)pid, __ATOMIC_RELEASE);
        return;
    }
    if (g_gate.open && g_gate.armed) return;
    if (g_gate.open) snprintf(m, sizeof m, "PASO 1 de 2 listo. AUN NO hay mods en el juego\nCierra GTA VI del todo y espera el aviso del paso 2");
    else snprintf(m, sizeof m, "Firmware 14.xx, juego: %s%s", fw_code_text(c), c == FW_CODE_PROTECTED ? "\nVersion del juego desconocida, no entra nada" : "");
    show(m);
}

static void stay_resident(void) {
    pid_t seen = game_find_any_gta();
    int miss = 0, told = g_fw14_go ? 0 : 3, inside = 0;
    double closed = now_s(), in_since = 0, looked = now_s();
    int looks = 0;
    L("resident: watching GTA VI (now %s)", seen > 0 ? "open" : "closed");
    if (seen > 0 && !g_fw14) report(PART_GAME, "abierto (pid %d)", (int)seen);   /* opened while the parts were being sent */
    for (;;) {
        sleep(2);
        pid_t p = game_find_any_gta();
        if (p > 0) looks = 0, looked = now_s();
        else if (looks < 10 && now_s() - looked >= 60) {   /* a log that ends here has to say what the console was running */
            char apps[300], m[400];
            game_list_apps(apps, sizeof apps);
            snprintf(m, sizeof m, "resident: GTA VI not seen, %d min. Running: %s", ++looks, apps);
            L("%s", m);
            looked = now_s();
        }
        if (g_fw14) vr_loader_watch();   /* it takes both ports for a moment to look: not on consoles that never needed it */
        if (inside && (p <= 0 || now_s() - in_since >= 120)) {   /* the console is still here */
            inside = 0;
            fw_known_done();
        }
        if (p > 0) {
            if (p != seen) {
                L("game: GTA VI open (pid %d)", (int)p);
                report(PART_GAME, "abierto (pid %d)", (int)p);
                if (g_fw14 && g_fw14_go) fw_known_begun(), inside = 1, in_since = now_s();
            }
            seen = p;
            miss = 0;
            if (g_fw14) look_at_code(p);
            (void)radio_0103;   /* v17: the 01.003.001 radio is off, this thread does not look into the game */
        } else if (seen > 0 && ++miss >= 2) {   /* two looks in a row: not a passing sysctl error */
            L("game: GTA VI closed (pid %d)", (int)seen);
            report(PART_GAME, "se cerro (pid %d)", (int)seen);
            seen = 0;
            miss = 0;
            if (g_fw14) (void)fw_gate_due(&g_gate, 0, 0, now_s());   /* forget that start */
            rearm_extras();
            told = g_fw14_go ? 0 : 3;
            closed = now_s();
        } else if (g_fw14 && seen <= 0 && told < 3 && now_s() - closed >= 60) {   /* the second start is easily missed */
            told++;
            closed = now_s();
            L("firmware 14.xx: still waiting for the next start");
            show(FW14_STEP2);
        }
    }
}

int main(void) {
#ifdef VR_EXTRAS
    void vr_klock_start(void);
    vr_klock_start();   /* before any thread */
#endif
    mkdir(DIR_, 0777);
    if (vr_extra_bundled(VR_X_YTRADIO) && watch_lock()) {
        /* sent again: nothing is launched a second time (that is what brought kernel panics) */
        show("Todo en UNO ya esta abierto: no hace falta enviarlo otra vez");
        return 0;
    }
    if (vr_extra_bundled(VR_X_YTRADIO)) mkdir(LOG_DIR, 0777);
    g_log = fopen(vr_extra_bundled(VR_X_YTRADIO) ? LOG_DIR "/radio.log" : DIR_ "/radio.log", "w");
    if (vr_extra_bundled(VR_X_MENU)) {
        pthread_t m;
        mkdir(LOG_DIR, 0777);
        if (!pthread_create(&m, NULL, mirror_thread, NULL)) pthread_detach(m);
    }
    g_start_time = now_s();
    L(vr_extra_bundled(VR_X_YTRADIO) ? "Todo en UNO v39 (GTA6-FM v2.0)" : "GTA6-FM v2.0");
    vr_loader_log(Ls);
    load_settings();

    /* First of all, also when GTA6-FM is already running: the generator has to be
       waiting before the game opens, and it arms for one launch only. */
    launch_extras();
    if (vr_extra_bundled(VR_X_MENU) && g_menu) {
        pthread_t t;
        if (pthread_create(&t, NULL, menu_thread, NULL)) L("menu: its thread did not start");
        else pthread_detach(t);
    }
    if (vr_extra_bundled(VR_X_YTRADIO) && g_ytradio) {
        /* All-in-one: the radio is Miami YTRadio. GTA6-FM only launches: Spotless (sign-in of
           the PS5 Spotify app) and nothing in the game, no Spotify station. */
        L("ytradio on: GTA6-FM radio off, launcher done");
        char one[200];
        if (g_problem) snprintf(one, sizeof one, "Todo en UNO con un fallo: %s (carpeta /data/mod menu)", g_problem);
        else if (g_fw14_go) snprintf(one, sizeof one, "Todo en UNO listo. Abre GTA VI y entra en partida\nEsta vez ya entran los mods");
        else if (g_fw14) snprintf(one, sizeof one, "PASO 1 de 2: abre GTA VI y espera en el menu\nEn esta vez no entran mods, solo reviso el juego");
        else snprintf(one, sizeof one, g_menu ? "Abre el juego y entra en partida. Luego viene el 4/4" : "Todo en UNO listo. El menu esta apagado en radio.txt");
        L("NOTE %s", one);
        show(one);
        stay_resident();
        return 0;
    }
    notify("GTA6-FM loaded — waiting for GTA VI");

    int lock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in la;
    memset(&la, 0, sizeof la);
    la.sin_family = AF_INET;
    la.sin_port = htons(LOCK_PORT);
    la.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int locked = lock >= 0 && !bind(lock, (struct sockaddr *)&la, sizeof la);
    if (lock >= 0 && !locked) {   /* an earlier copy: ask it to stop and take its place */
        int q = socket(AF_INET, SOCK_DGRAM, 0);   /* not `lock`: sending would bind it to a random port */
        struct sockaddr_in to = la;
        to.sin_port = htons(CTL_PORT);
        for (int t = 0; t < 20 && !locked; t++) {
            if (q >= 0 && t % 5 == 0) sendto(q, "stop", 4, 0, (struct sockaddr *)&to, sizeof to);
            usleep(500000);
            locked = !bind(lock, (struct sockaddr *)&la, sizeof la);
        }
        if (q >= 0) close(q);
    }
    if (!locked) { notify("radio already running"); return 1; }

    g_logsock = socket(AF_INET, SOCK_DGRAM, 0);
    la.sin_port = htons(LOG_PORT);
    if (bind(g_logsock, (struct sockaddr *)&la, sizeof la)) { close(g_logsock); g_logsock = -1; }

    struct sockaddr_in ca;
    memset(&ca, 0, sizeof ca);
    ca.sin_family = AF_INET;
    ca.sin_addr.s_addr = htonl(INADDR_ANY);
    g_ctl_main = socket(AF_INET, SOCK_DGRAM, 0);
    ca.sin_port = htons(CTL_PORT);
    if (bind(g_ctl_main, (struct sockaddr *)&ca, sizeof ca)) { L("control port %d busy", CTL_PORT); close(g_ctl_main); g_ctl_main = -1; }
    g_ctl_legacy = socket(AF_INET, SOCK_DGRAM, 0);
    ca.sin_port = htons(CTL_LEGACY);
    if (bind(g_ctl_legacy, (struct sockaddr *)&ca, sizeof ca)) {
        L("old control port %d in use by another payload: left to it", CTL_LEGACY);
        close(g_ctl_legacy); g_ctl_legacy = -1;
    }
    L("ports: http %d, service %d, control %d%s, lock %d, log %d", HTTP_PORT_, SVC_PORT, CTL_PORT,
      g_ctl_legacy >= 0 ? " (+9112)" : "", LOCK_PORT, LOG_PORT);

    /* All-in-one: no Spotify station (its audio cannot reach the radio; the Spotify app works natively). */
    int no_sp = vr_extra_bundled(VR_X_YTRADIO);
    if (!no_sp) (void)vr_spotify_init(Ls);   /* optional: without client_id/Premium the station runs in manual mode */
    scan(DIR_);
    for (int u = 0; u < 8; u++) { char p[32]; snprintf(p, sizeof p, "/mnt/usb%d/radio", u); scan(p); }
    load_stations();
    if (!g_nt) { notify("no music or stations found in " DIR_); return 1; }
    qsort(g_tracks, g_nt, sizeof g_tracks[0], cmp);
    if (g_shuffle) {
        srand((unsigned)time(NULL));
        for (int i = g_nt - 1; i > 0; i--) { int j = rand() % (i + 1); char *x = g_tracks[i]; g_tracks[i] = g_tracks[j]; g_tracks[j] = x; }
    }
    if (!no_sp) place_spotify_station();
    if (!g_nt) { notify("no music or stations found in " DIR_); return 1; }
    if (g_sp_idx >= 0) L("Spotify station in list at index %d", g_sp_idx);
    { int ns = 0; for (int j = 0; j < g_nt; j++) if (vr_is_stream(url_of(g_tracks[j]))) ns++;
      L("%d tracks (%d local, %d stations), shuffle %d, volume %d",
        g_nt, g_nt - ns, ns, g_shuffle, g_volume);
      for (int j = 0; j < g_nt; j++) {
          char tb[128];
          title_of(g_tracks[j], tb, sizeof tb);
          L("  [%d] %s %s", j, vr_is_stream(url_of(g_tracks[j])) ? "STREAM" : "LOCAL ", tb);
      }
    }

    if (vr_inject_service(Ls) < 0) { notify("speaker service could not start (carpeta /data/mod menu)"); return 1; }
    /* Spotless runs as its own process and exits by itself when done. */
    (void)vr_spotless_launch(g_spotless, Ls);

    // game integration: wait for GTA VI, inject Custom station, install caves
    L("waiting for GTA VI...");
    for (;;) {
        if (game_init(L) == 0) break;
        L("game: GTA VI not running, retrying in 5s...");
        sleep(5);
    }
    L("game: waiting for radio wheel to be ready...");
    for (int retry = 0; retry < 300; retry++) {   /* the game may have just been opened */
        if (game_add_custom() == 0) break;
        if (retry == 299) L("game: could not inject Custom station after 10 min");
        usleep(2000000);
    }
    if (game_install_caves() == 0) {
        g_game_ok = 1;
        int co = game_coexist_info();
        if (co & 1) L("game: coexistence — VI-Patch detected, reusing caves");
        if (co & 2) L("game: coexistence — MVFG detected, clone relocated, caves skipped");
        if (co & 4) L("game: coexistence — ps5-fg frame generator already resident");
        L("game: radio wheel + caves installed");
        notify(co ? "FM injected (coexist)" : "FM injected");
    } else {
        L("game: caves failed, playing without auto-switch");
        notify("FM injected");
    }

    g_sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct timeval tv = {.tv_sec = 0, .tv_usec = 200 * 1000};
    setsockopt(g_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    memset(&g_to, 0, sizeof g_to);
    g_to.sin_family = AF_INET;
    g_to.sin_port = htons(SVC_PORT);
    g_to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    set_volume(g_volume);
    pkt_begin(game_get_pid() > 0 ? game_get_pid() : 0);
    L("BEGIN sent with game pid %d", (int)game_get_pid());
    apply_mode();

    int i = 0;
    for (;;) {
        g_cur = i;
        const char *turl = url_of(g_tracks[i]);
        title_of(g_tracks[i], g_title, sizeof g_title);
        int c = is_spotify_track(g_tracks[i]) ? play_spotify()
              : vr_is_stream(turl) ? play_stream(turl) : play(turl);
        if (c == C_STOP) break;
        if (c == C_SPOTIFY) {
            pkt(8, NULL, 0);
            if (no_sp) continue;
            if (g_sp_idx < 0 && vr_spotify_init(Ls) == 0) {   /* spotify.txt edited after start */
                place_spotify_station();
                L("Spotify: spotify.txt reloaded, station added at index %d", g_sp_idx);
            }
            if (g_sp_idx >= 0) i = g_sp_idx;
            else notify("Spotify: no se pudo anadir la emisora");
            continue;
        }
        if (c == C_NEXT || c == C_PREV) pkt(8, NULL, 0);
        i = c == C_PREV ? (i + g_nt - 1) % g_nt : (i + 1) % g_nt;
    }
    pkt(8, NULL, 0);
    pkt(3, NULL, 0);
    if (g_game_ok) game_cleanup_caves();
    notify("radio stopped");
    drain_service_log();
    return 0;
}
