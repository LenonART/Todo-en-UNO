// GTA6-FM Spotify client that runs entirely on the PS5 (no PC needed).
//
// - HTTPS to the Spotify Web API through BearSSL (https.c, verified certificates).
// - OAuth "Authorization Code + PKCE": no client secret is stored anywhere.
// - A tiny HTTP server on port 1853 handles the one-time login, either from the
//   PS5 web browser (opened by the payload) or from a phone on the same Wi-Fi.
// - Audio is played by the official Spotify app on the PS5 (Spotify Connect);
//   GTA6-FM only sends play/pause/next/prev/volume and reads the current track.
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "https.h"
#include "spotify.h"

#define CFG_PATH    "/data/gta6-fm/spotify.txt"
#define TOKEN_PATH  "/data/gta6-fm/spotify_token.txt"
#define HTTP_PORT   1853
#define REDIRECT    "http://127.0.0.1:1853/callback"
#define API_ROOT    "https://api.spotify.com/v1"
#define AUTH_URL    "https://accounts.spotify.com/authorize"
#define TOKEN_URL   "https://accounts.spotify.com/api/token"
#define SCOPES      "user-read-playback-state user-read-currently-playing user-modify-playback-state"
#define RESP_MAX    (64 * 1024)

// ---- console system service (PS5 web browser for the one-time login) ----
int sceUserServiceInitialize(void *);
int sceSystemServiceLaunchWebBrowser(const char *, void *);

static void (*g_log)(const char *);
static int g_configured;
static char g_client_id[96];
static char g_device_match[64];

static pthread_mutex_t g_api_lock = PTHREAD_MUTEX_INITIALIZER;   // tokens + HTTPS
static pthread_mutex_t g_state_lock = PTHREAD_MUTEX_INITIALIZER; // cached state
static char g_refresh[512];
static char g_access[1024];
static time_t g_access_exp;
static char g_dev_id[96], g_dev_name[96];
static time_t g_dev_t;
static volatile int g_kick;
static volatile int g_premium_block;   // Spotify answered 403 "premium required"
static char g_last_err[160];   // last HTTPS failure, shown on the login page

static char g_state[1300] = "STATE|0|0|0|-1||||";
static char g_nowplaying[128] = "SPOTIFY";

// ---- Level 2 bridge: talks to JS injected into the PS5 Spotify app ----
// The injected script (src/third_party/spotless/gta_bridge.js) polls the local
// HTTP server; GTA6-FM answers with a one-shot command and records now-playing.
static pthread_mutex_t g_bridge_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_bridge_cmd[32];        // queued command for the webview, or ""
static char g_bridge_title[160];     // last reported track title
static char g_bridge_artist[160];    // last reported artist
static int  g_bridge_paused;         // last reported paused flag
static volatile time_t g_bridge_seen;// wall-clock of last webview contact
static volatile int g_server_started;
static int  g_bridge_logged;         // first-contact log, once

// PKCE login in progress
static char g_verifier[64], g_oauth_state[24];

static void slog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void slog(const char *fmt, ...) {
    if (!g_log) return;
    char b[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    g_log(b);
}

// ---------------- small utilities ----------------

static int ci_contains(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return 0;
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i]) {
            char a = hay[i], b = needle[i];
            if (a >= 'A' && a <= 'Z') a |= 0x20;
            if (b >= 'A' && b <= 'Z') b |= 0x20;
            if (a != b) break;
            i++;
        }
        if (i == n) return 1;
    }
    return 0;
}

static void url_enc(const char *s, char *out, size_t n) {
    static const char hx[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; *s && o + 4 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '.' || c == '_' || c == '~') out[o++] = (char)c;
        else { out[o++] = '%'; out[o++] = hx[c >> 4]; out[o++] = hx[c & 15]; }
    }
    out[o] = 0;
}

static int hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_dec(const char *s, size_t len, char *out, size_t n) {
    size_t o = 0;
    for (size_t i = 0; i < len && s[i] && o + 1 < n; i++) {
        if (s[i] == '%' && i + 2 < len && hexv(s[i + 1]) >= 0 && hexv(s[i + 2]) >= 0) {
            out[o++] = (char)(hexv(s[i + 1]) * 16 + hexv(s[i + 2]));
            i += 2;
        } else out[o++] = s[i] == '+' ? ' ' : s[i];
    }
    out[o] = 0;
}

// Value of query parameter `key` inside `q` (anything after '?' or '&'), decoded.
static int query_get(const char *q, const char *key, char *out, size_t n) {
    size_t kl = strlen(key);
    for (const char *p = q; p && *p; ) {
        if ((p == q || p[-1] == '?' || p[-1] == '&') && !strncmp(p, key, kl) && p[kl] == '=') {
            const char *v = p + kl + 1, *e = v;
            while (*e && *e != '&' && *e != ' ' && *e != '#') e++;
            url_dec(v, (size_t)(e - v), out, n);
            return 1;
        }
        p++;
    }
    out[0] = 0;
    return 0;
}

static void sanitize_field(char *s) { for (; *s; s++) if (*s == '|' || *s == '\n' || *s == '\r') *s = '/'; }

static void html_esc(const char *s, char *out, size_t n) {
    size_t o = 0;
    for (; *s && o + 7 < n; s++) {
        const char *r = NULL;
        switch (*s) { case '<': r = "&lt;"; break; case '>': r = "&gt;"; break;
                      case '&': r = "&amp;"; break; case '"': r = "&quot;"; break; }
        if (r) { size_t l = strlen(r); memcpy(out + o, r, l); o += l; }
        else out[o++] = *s;
    }
    out[o] = 0;
}

// ---------------- SHA-256 + base64url (PKCE) ----------------

static const uint32_t K256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha256_block(uint32_t h[8], const uint8_t *p) {
    uint32_t w[64], a, b, c, d, e, f, g, hh;
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4*i] << 24 | (uint32_t)p[4*i+1] << 16 | (uint32_t)p[4*i+2] << 8 | p[4*i+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i-15], 7) ^ ROR(w[i-15], 18) ^ (w[i-15] >> 3);
        uint32_t s1 = ROR(w[i-2], 17) ^ ROR(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = hh + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

static void sha256(const void *data, size_t len, uint8_t out[32]) {
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    const uint8_t *p = data;
    size_t i = 0;
    for (; i + 64 <= len; i += 64) sha256_block(h, p + i);
    uint8_t blk[128] = {0};
    size_t rem = len - i;
    memcpy(blk, p + i, rem);
    blk[rem] = 0x80;
    size_t tot = rem + 1 + 8 <= 64 ? 64 : 128;
    uint64_t bits = (uint64_t)len * 8;
    for (int k = 0; k < 8; k++) blk[tot - 1 - k] = (uint8_t)(bits >> (8 * k));
    sha256_block(h, blk);
    if (tot == 128) sha256_block(h, blk + 64);
    for (int k = 0; k < 8; k++) { out[4*k] = h[k] >> 24; out[4*k+1] = h[k] >> 16; out[4*k+2] = h[k] >> 8; out[4*k+3] = (uint8_t)h[k]; }
}

static void b64url(const uint8_t *in, size_t n, char *out) {
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i+1] << 8 : 0) | (i + 2 < n ? in[i+2] : 0);
        out[o++] = t[(v >> 18) & 63];
        out[o++] = t[(v >> 12) & 63];
        if (i + 1 < n) out[o++] = t[(v >> 6) & 63];
        if (i + 2 < n) out[o++] = t[v & 63];
    }
    out[o] = 0;
}

static void rand_bytes(uint8_t *b, size_t n) {
    FILE *f = fopen("/dev/urandom", "rb");
    size_t got = f ? fread(b, 1, n, f) : 0;
    if (f) fclose(f);
    if (got == n) return;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    srand((unsigned)(ts.tv_nsec ^ ts.tv_sec ^ (long)getpid()));
    for (size_t i = got; i < n; i++) b[i] ^= (uint8_t)(rand() >> 7);
}

// ---------------- minimal JSON reader ----------------

static const char *js_ws(const char *p) { while (p && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; return p; }
static const char *js_skip_str(const char *p) {
    p++;
    while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
    return *p ? p + 1 : p;
}
static const char *js_skip(const char *p) {
    p = js_ws(p);
    if (*p == '"') return js_skip_str(p);
    if (*p == '{' || *p == '[') {
        int d = 0;
        while (*p) {
            if (*p == '"') { p = js_skip_str(p); continue; }
            if (*p == '{' || *p == '[') d++;
            else if ((*p == '}' || *p == ']') && --d == 0) return p + 1;
            p++;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}
// Value of member `key` of the object at p (depth 1 only), or NULL.
static const char *js_get(const char *p, const char *key) {
    if (!p) return NULL;
    p = js_ws(p);
    if (*p != '{') return NULL;
    p++;
    size_t kl = strlen(key);
    for (;;) {
        p = js_ws(p);
        if (*p != '"') return NULL;
        const char *k = p + 1, *ke = js_skip_str(p);
        int match = (size_t)(ke - 1 - k) == kl && !memcmp(k, key, kl);
        p = js_ws(ke);
        if (*p != ':') return NULL;
        p = js_ws(p + 1);
        if (match) return p;
        p = js_ws(js_skip(p));
        if (*p != ',') return NULL;
        p++;
    }
}
static const char *js_idx(const char *p, int idx) {
    if (!p) return NULL;
    p = js_ws(p);
    if (*p != '[') return NULL;
    p = js_ws(p + 1);
    if (*p == ']') return NULL;
    for (int i = 0; ; i++) {
        if (i == idx) return p;
        p = js_ws(js_skip(p));
        if (*p != ',') return NULL;
        p = js_ws(p + 1);
    }
}
static int js_str(const char *v, char *out, size_t n) {
    out[0] = 0;
    if (!v || *v != '"') return 0;
    size_t o = 0;
    for (v++; *v && *v != '"' && o + 4 < n; v++) {
        if (*v != '\\') { out[o++] = *v; continue; }
        v++;
        switch (*v) {
        case 'n': out[o++] = '\n'; break; case 't': out[o++] = '\t'; break;
        case 'r': case 'b': case 'f': break;
        case 'u': {
            unsigned c = 0;
            for (int i = 1; i <= 4; i++) { int h = hexv(v[i]); if (h < 0) { c = '?'; break; } c = c * 16 + (unsigned)h; }
            v += 4;
            if (c >= 0xD800 && c <= 0xDFFF) c = '?';
            if (c < 0x80) out[o++] = (char)c;
            else if (c < 0x800) { out[o++] = (char)(0xC0 | c >> 6); out[o++] = (char)(0x80 | (c & 63)); }
            else { out[o++] = (char)(0xE0 | c >> 12); out[o++] = (char)(0x80 | ((c >> 6) & 63)); out[o++] = (char)(0x80 | (c & 63)); }
            break;
        }
        default: if (*v) out[o++] = *v; else v--; break;
        }
    }
    out[o] = 0;
    return 1;
}
static long js_num(const char *v, long def) { return v && ((*v >= '0' && *v <= '9') || *v == '-') ? strtol(v, NULL, 10) : def; }
static int js_true(const char *v) { return v && !strncmp(v, "true", 4); }

// ---------------- HTTPS ----------------

// Returns the HTTP status (or -1). Body is NUL-terminated in out.
static int https(const char *method, const char *url, const char *bearer,
                 const char *ctype, const char *body, char *out, size_t outsz) {
    char hdrs[1300] = "", err[160];
    size_t l = 0;
    if (bearer) l += (size_t)snprintf(hdrs + l, sizeof hdrs - l, "Authorization: Bearer %s\r\n", bearer);
    if (ctype && l < sizeof hdrs) snprintf(hdrs + l, sizeof hdrs - l, "Content-Type: %s\r\n", ctype);
    int st = vr_https(method, url, hdrs, body, out, outsz, err, sizeof err);
    if (st < 0) {
        snprintf(g_last_err, sizeof g_last_err, "%s (%s)", err, method);
        slog("Spotify: HTTPS %s %.70s failed: %s", method, url, err);
    }
    return st;
}

// ---------------- tokens ----------------

static void save_refresh(void) {
    FILE *f = fopen(TOKEN_PATH, "w");
    if (!f) { slog("Spotify: cannot write " TOKEN_PATH); return; }
    fprintf(f, "refresh_token=%s\n", g_refresh);
    fclose(f);
}

static void load_refresh(void) {
    FILE *f = fopen(TOKEN_PATH, "r");
    if (!f) return;
    char l[600];
    while (fgets(l, sizeof l, f)) {
        char *e = strpbrk(l, "\r\n");
        if (e) *e = 0;
        if (!strncmp(l, "refresh_token=", 14)) snprintf(g_refresh, sizeof g_refresh, "%s", l + 14);
    }
    fclose(f);
}

// Parses a token response. Caller holds g_api_lock.
static int take_tokens(const char *json) {
    char at[1024], rt[512];
    if (!js_str(js_get(json, "access_token"), at, sizeof at) || !at[0]) return -1;
    snprintf(g_access, sizeof g_access, "%s", at);
    g_access_exp = time(NULL) + js_num(js_get(json, "expires_in"), 3600) - 60;
    if (js_str(js_get(json, "refresh_token"), rt, sizeof rt) && rt[0] && strcmp(rt, g_refresh)) {
        snprintf(g_refresh, sizeof g_refresh, "%s", rt);   // PKCE refresh tokens rotate
        save_refresh();
    }
    return 0;
}

// Caller holds g_api_lock.
static int ensure_token(void) {
    if (!g_refresh[0]) return -1;
    if (g_access[0] && time(NULL) < g_access_exp) return 0;
    char enc[600], body[900];
    url_enc(g_refresh, enc, sizeof enc);
    snprintf(body, sizeof body, "grant_type=refresh_token&refresh_token=%s&client_id=%s", enc, g_client_id);
    char *out = malloc(8192);
    if (!out) return -1;
    int st = https("POST", TOKEN_URL, NULL, "application/x-www-form-urlencoded", body, out, 8192);
    int rc = st == 200 ? take_tokens(out) : -1;
    if (rc) {
        slog("Spotify: token refresh failed (HTTP %d) %.200s", st, out);
        if (st == 400 && strstr(out, "invalid_grant")) {   // revoked: ask for a new login
            g_refresh[0] = 0;
            unlink(TOKEN_PATH);
        }
    }
    free(out);
    return rc;
}

static int exchange_code(const char *code, const char *state, char *msg, size_t msgsz) {
    pthread_mutex_lock(&g_api_lock);
    int rc = -1;
    if (!g_verifier[0] || strcmp(state, g_oauth_state)) {
        snprintf(msg, msgsz, "La sesión de login caducó. Vuelve a pulsar Conectar Spotify.");
        goto out;
    }
    char ecode[600], eredir[128], body[1200];
    url_enc(code, ecode, sizeof ecode);
    url_enc(REDIRECT, eredir, sizeof eredir);
    snprintf(body, sizeof body,
             "grant_type=authorization_code&code=%s&redirect_uri=%s&client_id=%s&code_verifier=%s",
             ecode, eredir, g_client_id, g_verifier);
    char *out = malloc(8192);
    if (!out) goto out;
    int st = https("POST", TOKEN_URL, NULL, "application/x-www-form-urlencoded", body, out, 8192);
    if (st == 200 && !take_tokens(out) && g_refresh[0]) {
        save_refresh();
        g_verifier[0] = 0;
        g_dev_t = 0;
        g_kick = 1;
        snprintf(msg, msgsz, "Cuenta de Spotify conectada. Ya puedes volver a GTA VI.");
        slog("Spotify: account linked");
        rc = 0;
    } else {
        if (st < 0)
            snprintf(msg, msgsz, "La PS5 no pudo conectar por HTTPS con Spotify. Error: %s", g_last_err[0] ? g_last_err : "desconocido");
        else
            snprintf(msg, msgsz, "Spotify rechazó el login (HTTP %d): %.120s", st, out);
        slog("Spotify: code exchange failed (HTTP %d) %.200s", st, out);
    }
    free(out);
out:
    pthread_mutex_unlock(&g_api_lock);
    return rc;
}

// Builds a fresh PKCE login URL.
static void make_login_url(char *out, size_t n) {
    uint8_t rnd[48], dig[32];
    char challenge[64], eredir[128], escope[200];
    rand_bytes(rnd, sizeof rnd);
    pthread_mutex_lock(&g_api_lock);
    b64url(rnd, 32, g_verifier);          // 43 chars
    b64url(rnd + 32, 16, g_oauth_state);  // 22 chars
    sha256(g_verifier, strlen(g_verifier), dig);
    b64url(dig, 32, challenge);
    char st[24];
    snprintf(st, sizeof st, "%s", g_oauth_state);
    pthread_mutex_unlock(&g_api_lock);
    url_enc(REDIRECT, eredir, sizeof eredir);
    url_enc(SCOPES, escope, sizeof escope);
    snprintf(out, n, AUTH_URL "?client_id=%s&response_type=code&redirect_uri=%s"
             "&code_challenge_method=S256&code_challenge=%s&scope=%s&state=%s",
             g_client_id, eredir, challenge, escope, st);
}

// ---------------- Web API ----------------

// Returns HTTP status, -2 when not logged in. Retries once on 401.
static int api(const char *method, const char *path, const char *json, char *out, size_t outsz) {
    char url[512];
    snprintf(url, sizeof url, API_ROOT "%s", path);
    pthread_mutex_lock(&g_api_lock);
    int st = -2;
    if (!ensure_token()) {
        st = https(method, url, g_access, json ? "application/json" : NULL, json, out, outsz);
        if (st == 401) {
            g_access_exp = 0;
            if (!ensure_token())
                st = https(method, url, g_access, json ? "application/json" : NULL, json, out, outsz);
        }
    }
    pthread_mutex_unlock(&g_api_lock);
    return st;
}

static int device_is_ps5(const char *name, const char *type) {
    if (g_device_match[0]) return ci_contains(name, g_device_match);
    return ci_contains(type, "GameConsole") || ci_contains(name, "PS5") || ci_contains(name, "PlayStation");
}

// Looks up the PS5 in Spotify Connect. Fills g_dev_id / g_dev_name.
static int find_ps5(char *list, size_t listsz) {
    char *buf = malloc(RESP_MAX);
    if (!buf) return -1;
    int st = api("GET", "/me/player/devices", NULL, buf, RESP_MAX);
    int found = -1;
    if (list && listsz) list[0] = 0;
    if (st == 200) {
        const char *arr = js_get(buf, "devices");
        for (int i = 0; ; i++) {
            const char *d = js_idx(arr, i);
            if (!d) break;
            char id[96], name[96], type[48];
            js_str(js_get(d, "id"), id, sizeof id);
            js_str(js_get(d, "name"), name, sizeof name);
            js_str(js_get(d, "type"), type, sizeof type);
            sanitize_field(name);
            if (list && listsz) {
                size_t l = strlen(list);
                snprintf(list + l, listsz - l, "%s%s:%s:%d", l ? ";" : "", name, type, js_true(js_get(d, "is_active")));
            }
            if (found < 0 && id[0] && device_is_ps5(name, type)) {
                pthread_mutex_lock(&g_state_lock);
                snprintf(g_dev_id, sizeof g_dev_id, "%s", id);
                snprintf(g_dev_name, sizeof g_dev_name, "%s", name);
                pthread_mutex_unlock(&g_state_lock);
                found = 0;
            }
        }
    } else {
        if (st == 403 && ci_contains(buf, "premium")) g_premium_block = 1;
        slog("Spotify: devices HTTP %d %.120s", st, buf);
    }
    free(buf);
    return found;
}

static void set_state(const char *state, const char *np) {
    pthread_mutex_lock(&g_state_lock);
    snprintf(g_state, sizeof g_state, "%s", state);
    snprintf(g_nowplaying, sizeof g_nowplaying, "%s", np);
    pthread_mutex_unlock(&g_state_lock);
}

static void refresh_state(void) {
    if (!g_refresh[0]) {
        set_state("STATE|0|0|0|-1||||", "SPOTIFY");
        return;
    }
    if (!g_dev_id[0] || time(NULL) - g_dev_t > 30) {
        g_dev_t = time(NULL);
        find_ps5(NULL, 0);
    }
    char *buf = malloc(RESP_MAX);
    if (!buf) return;
    int st = api("GET", "/me/player?market=from_token", NULL, buf, RESP_MAX);
    int playing = 0, volume = -1;
    char dname[96] = "", track[128] = "", artist[128] = "", album[128] = "";
    if (st == 200) {
        const char *dev = js_get(buf, "device");
        char did[96] = "", dtype[48] = "";
        js_str(js_get(dev, "id"), did, sizeof did);
        js_str(js_get(dev, "name"), dname, sizeof dname);
        js_str(js_get(dev, "type"), dtype, sizeof dtype);
        volume = (int)js_num(js_get(dev, "volume_percent"), -1);
        playing = js_true(js_get(buf, "is_playing"));
        if (did[0] && device_is_ps5(dname, dtype)) {
            pthread_mutex_lock(&g_state_lock);
            snprintf(g_dev_id, sizeof g_dev_id, "%s", did);
            snprintf(g_dev_name, sizeof g_dev_name, "%s", dname);
            pthread_mutex_unlock(&g_state_lock);
        }
        const char *item = js_get(buf, "item");
        js_str(js_get(item, "name"), track, sizeof track);
        js_str(js_get(js_idx(js_get(item, "artists"), 0), "name"), artist, sizeof artist);
        js_str(js_get(js_get(item, "album"), "name"), album, sizeof album);
        if (!artist[0]) js_str(js_get(js_get(item, "show"), "name"), artist, sizeof artist); // podcasts
    } else if (st != 204) {
        slog("Spotify: player HTTP %d %.160s", st, buf);
    }
    if (st == 200 || st == 204) g_premium_block = 0;
    else if (st == 403 && ci_contains(buf, "premium")) g_premium_block = 1;
    free(buf);

    int found = g_dev_id[0] != 0;
    if (!dname[0]) snprintf(dname, sizeof dname, "%s", g_dev_name);
    sanitize_field(dname); sanitize_field(track); sanitize_field(artist); sanitize_field(album);
    char state[1300], np[128];
    snprintf(state, sizeof state, "STATE|1|%d|%d|%d|%s|%s|%s|%s", found, playing, volume, dname, track, artist, album);
    /* Wheel label (max 30 chars shown): always starts with SPOTIFY. */
    if (g_premium_block) snprintf(np, sizeof np, "SPOTIFY");
    else if (st == -2 || !found || !track[0]) snprintf(np, sizeof np, "SPOTIFY");
    else if (artist[0]) snprintf(np, sizeof np, "SPOTIFY: %.40s - %.30s", track, artist);
    else snprintf(np, sizeof np, "SPOTIFY: %.60s", track);
    set_state(state, np);
}

static void *poll_worker(void *unused) {
    (void)unused;
    for (;;) {
        refresh_state();
        int ticks = g_premium_block ? 240 : 20;   // 60 s while Spotify blocks the app, else 5 s
        for (int i = 0; i < ticks && !g_kick; i++) usleep(250000);
        if (g_kick) { g_kick = 0; usleep(400000); }
    }
    return NULL;
}

// ---------------- local login page (port 1853) ----------------

static void send_all(int c, const char *d, size_t n) {
    while (n) { ssize_t w = send(c, d, n, 0); if (w <= 0) return; d += w; n -= (size_t)w; }
}

static void send_page(int c, const char *title, const char *inner) {
    char *page = malloc(8192);
    if (!page) return;
    int n = snprintf(page, 8192,
        "<!DOCTYPE html><html lang=es><head><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width,initial-scale=1'><title>GTA6-FM Spotify</title>"
        "<style>body{font-family:sans-serif;background:#121212;color:#eee;max-width:640px;margin:auto;padding:24px}"
        "a.b,button{display:inline-block;background:#1db954;color:#000;font-weight:bold;padding:14px 22px;"
        "border-radius:28px;text-decoration:none;border:0;font-size:17px}input{width:100%%;padding:10px;"
        "margin:8px 0;font-size:15px}code{color:#1db954}p{line-height:1.5}</style></head><body>"
        "<h1>%s</h1>%s</body></html>", title, inner);
    char hdr[160];
    int hn = snprintf(hdr, sizeof hdr, "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
                      "Content-Length: %d\r\nConnection: close\r\n\r\n", n);
    send_all(c, hdr, (size_t)hn);
    send_all(c, page, (size_t)n);
    free(page);
}

static void send_redirect(int c, const char *loc) {
    char *h = malloc(2048);
    if (!h) return;
    int n = snprintf(h, 2048, "HTTP/1.1 302 Found\r\nLocation: %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", loc);
    send_all(c, h, (size_t)n);
    free(h);
}

static void page_home(int c) {
    char st[1300], np[128], esc[300], inner[4500];
    pthread_mutex_lock(&g_state_lock);
    snprintf(st, sizeof st, "%s", g_state);
    snprintf(np, sizeof np, "%s", g_nowplaying);
    pthread_mutex_unlock(&g_state_lock);
    html_esc(np, esc, sizeof esc);
    (void)st;
    char errh[400] = "";
    if (g_last_err[0]) { char e[300]; html_esc(g_last_err, e, sizeof e); snprintf(errh, sizeof errh, "Último error: %s", e); }
    snprintf(inner, sizeof inner,
        "<p>Estado: <b>%s</b></p><p>Ahora: %s</p><p style='color:#f77'>%s</p>"
        "<p><a class=b href='/login'>Conectar Spotify</a></p>"
        "<h3>Si lo haces desde el móvil</h3>"
        "<p>Al terminar, Spotify te manda a una página <code>127.0.0.1</code> que no carga. Es normal: "
        "copia la dirección completa de esa página y pégala aquí.</p>"
        "<form action='/paste'><input name=u placeholder='http://127.0.0.1:1853/callback?code=...'>"
        "<button>Enviar</button></form>",
        g_refresh[0] ? "cuenta conectada" : "sin conectar", esc, errh);
    send_page(c, "Spotify para GTA6-FM", inner);
}

static void handle_callback_query(int c, const char *q) {
    char code[600], state[64], err[64], msg[200];
    query_get(q, "error", err, sizeof err);
    if (err[0]) {
        snprintf(msg, sizeof msg, "<p>Spotify canceló el login: %s</p><p><a class=b href='/'>Volver</a></p>", err);
        send_page(c, "Login cancelado", msg);
        return;
    }
    if (!query_get(q, "code", code, sizeof code) || !query_get(q, "state", state, sizeof state)) {
        send_page(c, "Falta el código", "<p>La dirección no contiene <code>code=</code> y <code>state=</code>.</p>"
                                        "<p><a class=b href='/'>Volver</a></p>");
        return;
    }
    char text[400], esc[1000], inner[1200];
    int ok = exchange_code(code, state, text, sizeof text) == 0;
    html_esc(text, esc, sizeof esc);
    snprintf(inner, sizeof inner, "<p>%s</p>%s", esc, ok ? "" : "<p><a class=b href='/'>Volver</a></p>");
    send_page(c, ok ? "Listo" : "Error", inner);
}

// Minimal text/plain reply with permissive CORS so the Spotify webview's
// fetch() can read it cross-origin.
static void send_bridge(int c, const char *body) {
    char hdr[256];
    size_t bl = body ? strlen(body) : 0;
    int n = snprintf(hdr, sizeof hdr,
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/plain\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Cache-Control: no-store\r\n"
        "Connection: close\r\n"
        "Content-Length: %zu\r\n\r\n", bl);
    if (n > 0) send_all(c, hdr, (size_t)n);
    if (bl) send_all(c, body, bl);
}

// Endpoints under /gta/: hello (connectivity probe) and poll (command + now-playing).
static void handle_bridge(int c, const char *path) {
    const char *sub = path + 5;  // past "/gta/"
    char title[160] = "", artist[160] = "", paused[8] = "", cmd[32] = "";
    int is_poll = !strncmp(sub, "poll", 4);
    if (is_poll) {
        query_get(path, "title", title, sizeof title);
        query_get(path, "artist", artist, sizeof artist);
        query_get(path, "paused", paused, sizeof paused);
        sanitize_field(title); sanitize_field(artist);
    }
    pthread_mutex_lock(&g_bridge_lock);
    g_bridge_seen = time(NULL);
    if (is_poll) {
        snprintf(g_bridge_title, sizeof g_bridge_title, "%s", title);
        snprintf(g_bridge_artist, sizeof g_bridge_artist, "%s", artist);
        g_bridge_paused = paused[0] == '1';
        snprintf(cmd, sizeof cmd, "%s", g_bridge_cmd);
        g_bridge_cmd[0] = 0;  // one-shot
    }
    int first = !g_bridge_logged;
    if (first) g_bridge_logged = 1;
    static char last_title[160];
    int changed = is_poll && strcmp(last_title, title);
    if (changed) snprintf(last_title, sizeof last_title, "%s", title);
    pthread_mutex_unlock(&g_bridge_lock);
    if (first)
        slog("bridge: webview reached 1853 via %s (title='%s' artist='%s')", sub, title, artist);
    else if (changed)
        slog("bridge: track title='%s' artist='%s' paused=%s", title, artist, paused);
    send_bridge(c, cmd);
}

static void handle_client(int c) {
    char req[4096];
    size_t got = 0;
    while (got + 1 < sizeof req) {
        ssize_t n = recv(c, req + got, sizeof req - 1 - got, 0);
        if (n <= 0) break;
        got += (size_t)n;
        req[got] = 0;
        if (strstr(req, "\r\n\r\n")) break;
    }
    req[got] = 0;
    if (strncmp(req, "GET ", 4)) return;
    char *path = req + 4, *sp = strchr(path, ' ');
    if (sp) *sp = 0;
    if (!strncmp(path, "/gta/", 5)) { handle_bridge(c, path); return; }
    if (!strcmp(path, "/") || !strncmp(path, "/?", 2)) { page_home(c); return; }
    if (!strcmp(path, "/login")) {
        char url[1200];
        make_login_url(url, sizeof url);
        send_redirect(c, url);
        return;
    }
    if (!strncmp(path, "/callback", 9)) { handle_callback_query(c, path); return; }
    if (!strncmp(path, "/paste", 6)) {
        char u[1500];
        query_get(path, "u", u, sizeof u);
        const char *q = strchr(u, '?');
        handle_callback_query(c, q ? q : u);
        return;
    }
    send_page(c, "No encontrado", "<p><a class=b href='/'>Inicio</a></p>");
}

static void *server_worker(void *unused) {
    (void)unused;
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { slog("Spotify: login server socket failed"); return NULL; }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(HTTP_PORT);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 4)) {
        slog("Spotify: port 1853 busy, login page unavailable");
        close(s);
        return NULL;
    }
    slog("Spotify: login page on port 1853");
    for (;;) {
        int c = accept(s, NULL, NULL);
        if (c < 0) { usleep(200000); continue; }
        struct timeval tv = {3, 0};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        handle_client(c);
        close(c);
    }
    return NULL;
}

// ---------------- public API ----------------

int vr_spotify_setup_url(char *out, size_t n) {
    if (!out || n < 8) return -1;
    snprintf(out, n, "http://<IP-PS5>:%d", HTTP_PORT);
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in a, me;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(53);
    a.sin_addr.s_addr = inet_addr("8.8.8.8");
    socklen_t ml = sizeof me;
    int rc = -1;
    if (!connect(s, (struct sockaddr *)&a, sizeof a) && !getsockname(s, (struct sockaddr *)&me, &ml)) {
        snprintf(out, n, "http://%s:%d", inet_ntoa(me.sin_addr), HTTP_PORT);
        rc = 0;
    }
    close(s);
    return rc;
}

static void launch_login_browser(void) {
    sceUserServiceInitialize(NULL);   // harmless if already initialised
    int rc = sceSystemServiceLaunchWebBrowser("http://127.0.0.1:1853/login", NULL);
    slog("Spotify: PS5 browser launch rc %d", rc);
}

// Safe to call again (e.g. after editing spotify.txt while the payload runs):
// it does nothing once configured.
int vr_spotify_init(void (*log)(const char *)) {
    static int template_written;
    g_log = log;
    // The bridge HTTP server runs even without a Web API client_id: the Level 2
    // manual mode needs it to talk to the injected Spotify script.
    if (!g_server_started) {
        g_server_started = 1;
        pthread_t st;
        if (pthread_create(&st, NULL, server_worker, NULL) == 0) pthread_detach(st);
    }
    if (g_configured) return 0;
    g_client_id[0] = 0;
    g_device_match[0] = 0;
    FILE *f = fopen(CFG_PATH, "r");
    int has_client_line = 0;
    if (f) {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            char *end = strpbrk(line, "\r\n");
            if (end) *end = 0;
            char *eq = strchr(line, '=');
            if (line[0] == '#' || !eq) continue;
            *eq++ = 0;
            while (*eq == ' ') eq++;
            if (!strcmp(line, "client_id")) { has_client_line = 1; snprintf(g_client_id, sizeof g_client_id, "%s", eq); }
            else if (!strcmp(line, "device_name")) snprintf(g_device_match, sizeof g_device_match, "%s", eq);
        }
        fclose(f);
    }
    if (!has_client_line && !template_written) {
        template_written = 1;
        // New file, or an old PC-bridge file: append the on-console settings.
        f = fopen(CFG_PATH, "a");
        if (f) {
            fprintf(f, "# GTA6-FM Spotify (sin PC)\n"
                       "# 1. Crea una app en https://developer.spotify.com/dashboard (Web API)\n"
                       "# 2. Redirect URI exacta: " REDIRECT "\n"
                       "# 3. Pega aqui el Client ID (no hace falta Client Secret)\n"
                       "client_id=\n"
                       "# Opcional: parte del nombre del dispositivo en Spotify Connect.\n"
                       "# Vacio = busca PS5 / PlayStation automaticamente.\n"
                       "device_name=\n");
            fclose(f);
        }
        slog("Spotify: added client_id template to " CFG_PATH);
    }
    for (char *p = g_client_id; *p; p++) if (*p == ' ' || *p == '\t') { *p = 0; break; }
    if (!g_client_id[0]) {
        slog("Spotify: no client_id in spotify.txt; Spotify station hidden");
        return -1;
    }
    load_refresh();
    g_configured = 1;
    pthread_t t;
    if (pthread_create(&t, NULL, poll_worker, NULL) == 0) pthread_detach(t);
    slog("%s", g_refresh[0] ? "Spotify: account linked, on-console mode" : "Spotify: not logged in yet (Square on the radio wheel or port 1853)");
    return 0;
}

// ---- Level 2 bridge public API (used by radio.c in manual mode) ----

// True if the injected Spotify script contacted us recently (webview is up).
int vr_spotify_bridge_alive(void) {
    time_t seen = g_bridge_seen;
    return seen && (time(NULL) - seen) <= 6;
}

// Queue a one-shot command ("pause","resume","toggle","next","prev") for the
// webview to pick up on its next poll.
void vr_spotify_bridge_send(const char *cmd) {
    if (!cmd) return;
    pthread_mutex_lock(&g_bridge_lock);
    snprintf(g_bridge_cmd, sizeof g_bridge_cmd, "%s", cmd);
    pthread_mutex_unlock(&g_bridge_lock);
}

// Writes "Title - Artist" (or just the title) into out; returns the paused flag
// (1 paused, 0 playing, -1 nothing reported yet).
int vr_spotify_bridge_nowplaying(char *out, size_t n) {
    int paused = -1;
    pthread_mutex_lock(&g_bridge_lock);
    if (g_bridge_title[0] || g_bridge_artist[0]) {
        if (g_bridge_artist[0])
            snprintf(out, n, "%s - %s", g_bridge_title, g_bridge_artist);
        else
            snprintf(out, n, "%s", g_bridge_title);
        paused = g_bridge_paused;
    } else if (n) {
        out[0] = 0;
    }
    pthread_mutex_unlock(&g_bridge_lock);
    return paused;
}

static int ok_status(int st) { return st == 200 || st == 202 || st == 204; }

static int api_error(int st, const char *body, char *reply, size_t n) {
    if (st == -2) snprintf(reply, n, "ERR|NOT_AUTHORIZED|Inicia sesion: Cuadrado con la rueda abierta en SPOTIFY");
    else if (st == -1) snprintf(reply, n, "ERR|NETWORK|Sin conexion HTTPS con Spotify");
    else if (st == 403 && ci_contains(body, "premium"))
        snprintf(reply, n, "ERR|PREMIUM|Spotify exige Premium activo en la cuenta duena de la app (puede tardar horas tras activarlo)");
    else if (st == 404) snprintf(reply, n, "ERR|NO_DEVICE|Abre la app Spotify en la PS5 y reproduce algo una vez");
    else snprintf(reply, n, "ERR|HTTP_%d|Spotify respondio %d", st, st);
    return -1;
}

int vr_spotify_command(const char *command, char *reply, size_t reply_size) {
    char dummy[8];
    if (!reply || !reply_size) { reply = dummy; reply_size = sizeof dummy; }
    if (!g_configured) {
        snprintf(reply, reply_size, "ERR|NOT_CONFIGURED|Pon client_id en /data/gta6-fm/spotify.txt");
        return -1;
    }
    while (*command == ' ') command++;
    if (!strcmp(command, "status")) {
        pthread_mutex_lock(&g_state_lock);
        snprintf(reply, reply_size, "%s", g_state);
        pthread_mutex_unlock(&g_state_lock);
        return 0;
    }
    if (!strcmp(command, "login")) {
        launch_login_browser();
        char url[64];
        vr_spotify_setup_url(url, sizeof url);
        snprintf(reply, reply_size, "OK|Login abierto en el navegador de la PS5 (o abre %s en el movil)", url);
        return 0;
    }
    if (!g_refresh[0]) return api_error(-2, "", reply, reply_size);
    if (!strcmp(command, "devices")) {
        char list[1100];
        if (find_ps5(list, sizeof list) && !list[0]) return api_error(404, "", reply, reply_size);
        snprintf(reply, reply_size, "DEVICES|%s", list);
        return 0;
    }

    char dev[96];
    pthread_mutex_lock(&g_state_lock);
    snprintf(dev, sizeof dev, "%s", g_dev_id);
    pthread_mutex_unlock(&g_state_lock);
    if (!dev[0]) {
        if (find_ps5(NULL, 0)) return api_error(g_premium_block ? 403 : 404, g_premium_block ? "premium" : "", reply, reply_size);
        pthread_mutex_lock(&g_state_lock);
        snprintf(dev, sizeof dev, "%s", g_dev_id);
        pthread_mutex_unlock(&g_state_lock);
    }

    char path[256], body[256], *out = malloc(4096);
    if (!out) return -1;
    int st;
    if (!strcmp(command, "play")) {
        snprintf(path, sizeof path, "/me/player/play?device_id=%s", dev);
        st = api("PUT", path, NULL, out, 4096);
        if (st == 404 || st == 403) {   // PS5 not the active device yet: transfer playback to it
            snprintf(body, sizeof body, "{\"device_ids\":[\"%s\"],\"play\":true}", dev);
            int st2 = api("PUT", "/me/player", body, out, 4096);
            if (ok_status(st2) || st == 404) st = st2;
            else if (!ci_contains(out, "premium")) st = 204;   // 403 "already playing" is fine
        }
    } else if (!strcmp(command, "pause")) {
        snprintf(path, sizeof path, "/me/player/pause?device_id=%s", dev);
        st = api("PUT", path, NULL, out, 4096);
        if (st == 403 && !ci_contains(out, "premium")) st = 204;     // already paused
    } else if (!strcmp(command, "next")) {
        snprintf(path, sizeof path, "/me/player/next?device_id=%s", dev);
        st = api("POST", path, NULL, out, 4096);
    } else if (!strcmp(command, "prev") || !strcmp(command, "previous")) {
        snprintf(path, sizeof path, "/me/player/previous?device_id=%s", dev);
        st = api("POST", path, NULL, out, 4096);
    } else if (!strncmp(command, "volume", 6)) {
        int v = atoi(command + 6);
        if (v < 0 || v > 100 || !command[6]) { free(out); snprintf(reply, reply_size, "ERR|BAD_VOLUME|Usa spotify volume 0-100"); return -1; }
        snprintf(path, sizeof path, "/me/player/volume?volume_percent=%d&device_id=%s", v, dev);
        st = api("PUT", path, NULL, out, 4096);
    } else {
        free(out);
        snprintf(reply, reply_size, "ERR|UNKNOWN|Comandos: status play pause next prev volume N devices login");
        return -1;
    }
    int rc = 0;
    if (ok_status(st)) { snprintf(reply, reply_size, "OK|%s", command); g_kick = 1; }
    else {
        if (st == 403 && ci_contains(out, "premium")) g_premium_block = 1;
        slog("Spotify: %s HTTP %d %.160s", command, st, out);
        rc = api_error(st, out, reply, reply_size);
    }
    if (st == 404) { pthread_mutex_lock(&g_state_lock); g_dev_id[0] = 0; pthread_mutex_unlock(&g_state_lock); }
    free(out);
    return rc;
}

int vr_spotify_nowplaying(char *out, size_t out_size) {
    if (!out || out_size < 2) return 0;
    pthread_mutex_lock(&g_state_lock);
    snprintf(out, out_size, "%s", g_nowplaying);
    pthread_mutex_unlock(&g_state_lock);
    return g_configured;
}

int vr_spotify_is_configured(void) { return g_configured; }
int vr_spotify_is_authorized(void) { return g_refresh[0] != 0; }
/* API control usable: configured, logged in and not blocked by Spotify (Premium). */
int vr_spotify_api_ready(void) { return g_configured && g_refresh[0] && !g_premium_block; }
