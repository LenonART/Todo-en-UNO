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
#include <fcntl.h>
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
#include "decoders.h"
#include "stream.h"
#include "game.h"
#include "spotify.h"
#include "../svc/svc_inject.h"
#include "../svc/spotless_launch.h"
#include "../svc/extras.h"

#define DIR_      "/data/gta6-fm"
/* Own UDP block 1853-1857 (9110/9112/9118/9119 are shared with VI-Patch radio and
   Miami YTRadio, whose single-instance lock on 9118 would clash with ours). */
#define HTTP_PORT_  1853   /* TCP: Spotify page + Spotless bridge (spotify.c) */
#define SVC_PORT    1854   /* UDP: audio service (radio_svc.c, svc_inject.c) */
#define CTL_PORT    1855   /* UDP: commands */
#define LOCK_PORT   1856   /* UDP: single-instance lock */
#define LOG_PORT    1857   /* UDP: service log */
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
}
static void Ls(const char *s) { L("%s", s); }

static void notify(const char *fmt, ...) {
    char msg[256];
    va_list a;
    va_start(a, fmt);
    vsnprintf(msg, sizeof msg, fmt, a);
    va_end(a);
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
    L("NOTE %s", msg);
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
static int g_framegen = 1, g_ps5debug = 1, g_leonida = 1, g_ytradio = 1;   /* all-in-one build: which bundled payloads to launch */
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
                       "ps5debug=1\n"
                       "framegen=1\n"
                       "leonida=1\n"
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
        else if (!strncmp(l, "ps5debug=", 9)) g_ps5debug = atoi(l + 9) != 0;
        else if (!strncmp(l, "leonida=", 8)) g_leonida = atoi(l + 8) != 0;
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
        return;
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
// All-in-one build. Order matters: ps5debug first (Leonida works through it, and the frame
// generator loads later into the game when it sees it, after Leonida), then the generator,
// which has to be waiting before the game opens, then Leonida, which waits by itself.
static void launch_extras(void) {
    if (!vr_extra_bundled(VR_X_PS5DEBUG)) return;
    int open = game_find_gta() > 0;
    /* Only the mod menu patches the game: with this file there, the generator (extra/framegen.elf)
       leaves out every patch of its own that frame generation does not need to run. */
    if (g_leonida) {
        FILE *f = fopen(MENU_PATCHES, "w");
        if (f) fclose(f);
        L("patches: %s", f ? "only Leonida's; the generator keeps just what it needs" : "could not write " MENU_PATCHES);
    } else remove(MENU_PATCHES);
    if (vr_ps5debug_running()) L("ps5debug: already running, not launched again");
    else if (!g_ps5debug) L("ps5debug: off in radio.txt");
    else if (vr_extra_launch(VR_X_PS5DEBUG, Ls)) notify("ps5debug: no se pudo lanzar (radio.log)");
    else {
        int up = 0;
        for (int i = 0; i < 40 && !up; i++) { usleep(500000); up = vr_ps5debug_running(); }
        L("ps5debug: %s", up ? "listening on port 744" : "no answer on port 744 after 20 s");
        if (!up) notify("ps5debug no arranco: Leonida no funcionara");
    }
    if (g_framegen) {
        if (open) {
            L("framegen: GTA VI is already open, not launched");
            notify("Generador: cierra GTA VI, envia el ELF otra vez y luego abre el juego");
        } else if (vr_extra_launch(VR_X_FRAMEGEN, Ls)) notify("Generador: no se pudo lanzar (radio.log)");
        else sleep(3);
    }
    if (g_leonida) {
        if (vr_extra_launch(VR_X_LEONIDA, Ls)) notify("Leonida: no se pudo lanzar (radio.log)");
        else sleep(3);
    }
    /* The radio is Miami YTRadio: it hooks the same wheel sites and hidden station as our own
       game hooks, so with it on GTA6-FM installs nothing in the game (see main). */
    if (g_ytradio && vr_extra_launch(VR_X_YTRADIO, Ls)) notify("Miami YTRadio: no se pudo lanzar (radio.log)");
}

int main(void) {
    mkdir(DIR_, 0777);
    g_log = fopen(DIR_ "/radio.log", "w");
    g_start_time = now_s();
    L("GTA6-FM v2.0");
    load_settings();

    /* First of all, also when GTA6-FM is already running: the generator has to be
       waiting before the game opens, and it arms for one launch only. */
    launch_extras();
    if (vr_extra_bundled(VR_X_YTRADIO) && g_ytradio) {
        /* All-in-one: the radio is Miami YTRadio. GTA6-FM only launches: Spotless (sign-in of
           the PS5 Spotify app) and nothing in the game, no Spotify station. */
        (void)vr_spotless_launch(g_spotless, Ls);
        L("ytradio on: GTA6-FM radio off, launcher done");
        notify("Todo en UNO: listo (radio: Miami YTRadio)");
        if (g_log) fclose(g_log);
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

    if (vr_inject_service(Ls) < 0) { notify("speaker service could not start (radio.log)"); return 1; }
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
