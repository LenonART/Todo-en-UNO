// Minimal HTTPS client for GTA6-FM (Spotify Web API) using BearSSL.
// TCP + DNS come from stream.c (raw sockets, already proven on the PS5).
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "bearssl.h"
#include "https.h"
#include "trust_anchors.h"

int vr_tcp_connect(const char *host, int port);   // stream.c

#define HDR_SLACK (16 * 1024)

static int sock_read(void *ctx, unsigned char *buf, size_t len) {
    int fd = *(int *)ctx;
    for (;;) {
        ssize_t r = recv(fd, buf, len, 0);
        if (r > 0) return (int)r;
        if (r < 0 && errno == EINTR) continue;
        return -1;
    }
}

static int sock_write(void *ctx, const unsigned char *buf, size_t len) {
    int fd = *(int *)ctx;
    for (;;) {
        ssize_t w = send(fd, buf, len, 0);
        if (w > 0) return (int)w;
        if (w < 0 && errno == EINTR) continue;
        return -1;
    }
}

static void seed_entropy(br_ssl_engine_context *eng) {
    unsigned char seed[32];
    size_t got = 0;
    FILE *f = fopen("/dev/urandom", "rb");
    if (f) { got = fread(seed, 1, sizeof seed, f); fclose(f); }
    if (got < sizeof seed) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        for (size_t i = got; i < sizeof seed; i++)
            seed[i] = (unsigned char)((ts.tv_nsec >> (i % 24)) ^ (i * 131) ^ (unsigned)getpid() ^ rand());
    }
    br_ssl_engine_inject_entropy(eng, seed, sizeof seed);
}

static int parse_url(const char *url, char *host, size_t hn, int *port, const char **path) {
    if (strncmp(url, "https://", 8)) return -1;
    const char *h = url + 8, *slash = strchr(h, '/'), *end = slash ? slash : h + strlen(h);
    const char *colon = memchr(h, ':', (size_t)(end - h));
    size_t hl = (size_t)((colon ? colon : end) - h);
    if (!hl || hl >= hn) return -1;
    memcpy(host, h, hl);
    host[hl] = 0;
    *port = colon ? atoi(colon + 1) : 443;
    *path = slash ? slash : "/";
    return 0;
}

// Response parsing helpers ------------------------------------------------

static const char *find_hdr_end(const char *b, size_t n) {
    for (size_t i = 0; i + 3 < n; i++)
        if (b[i] == '\r' && b[i + 1] == '\n' && b[i + 2] == '\r' && b[i + 3] == '\n') return b + i + 4;
    return NULL;
}

static const char *hdr_value(const char *hdrs, const char *hend, const char *name) {
    size_t nl = strlen(name);
    for (const char *p = hdrs; p && p < hend; ) {
        const char *eol = strstr(p, "\r\n");
        if (!eol || eol >= hend) break;
        if ((size_t)(eol - p) > nl && !strncasecmp(p, name, nl) && p[nl] == ':') {
            const char *v = p + nl + 1;
            while (*v == ' ') v++;
            return v;
        }
        p = eol + 2;
    }
    return NULL;
}

// Decodes chunked data in place. Returns decoded length, or -1 if incomplete.
static long dechunk(char *b, size_t n) {
    size_t r = 0, w = 0;
    for (;;) {
        char *eol = NULL;
        for (size_t i = r; i + 1 < n; i++) if (b[i] == '\r' && b[i + 1] == '\n') { eol = b + i; break; }
        if (!eol) return -1;
        unsigned long sz = strtoul(b + r, NULL, 16);
        r = (size_t)(eol - b) + 2;
        if (sz == 0) return (long)w;
        if (r + sz + 2 > n) return -1;
        memmove(b + w, b + r, sz);
        w += sz;
        r += sz + 2;
    }
}

// Is the response in raw[0..n) complete? (used to stop reading early)
static int response_complete(const char *raw, size_t n) {
    const char *hend = find_hdr_end(raw, n);
    if (!hend) return 0;
    const char *cl = hdr_value(raw, hend, "Content-Length");
    if (cl) return n - (size_t)(hend - raw) >= (size_t)strtoul(cl, NULL, 10);
    const char *te = hdr_value(raw, hend, "Transfer-Encoding");
    if (te && !strncasecmp(te, "chunked", 7)) {
        size_t bl = n - (size_t)(hend - raw);
        return bl >= 5 && !memcmp(raw + n - 5, "0\r\n\r\n", 5);
    }
    int status = atoi(raw + 9);
    return status == 204 || status == 304 || (status >= 100 && status < 200);
}

int vr_https(const char *method, const char *url, const char *headers,
             const char *body, char *out, size_t outsz, char *err, size_t errsz) {
    char host[128];
    const char *path;
    int port;
    if (out && outsz) out[0] = 0;
    if (err && errsz) err[0] = 0;
    if (parse_url(url, host, sizeof host, &port, &path)) {
        snprintf(err, errsz, "URL no valida");
        return -1;
    }

    int fd = vr_tcp_connect(host, port);
    if (fd < 0) {
        snprintf(err, errsz, "no conecta con %s (DNS o red)", host);
        return -1;
    }
    struct timeval tv = {12, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

    br_ssl_client_context *sc = malloc(sizeof *sc);
    br_x509_minimal_context *xc = malloc(sizeof *xc);
    unsigned char *iobuf = malloc(BR_SSL_BUFSIZE_BIDI);
    size_t rawsz = (outsz ? outsz : 1024) + HDR_SLACK;
    char *raw = malloc(rawsz + 1);
    int status = -1;
    if (!sc || !xc || !iobuf || !raw) { snprintf(err, errsz, "sin memoria"); goto done; }

    br_ssl_client_init_full(sc, xc, TAs, TAs_NUM);
    br_ssl_engine_set_buffer(&sc->eng, iobuf, BR_SSL_BUFSIZE_BIDI, 1);
    seed_entropy(&sc->eng);
    if (!br_ssl_client_reset(sc, host, 0)) {
        snprintf(err, errsz, "TLS reset error %d", br_ssl_engine_last_error(&sc->eng));
        goto done;
    }
    br_sslio_context ioc;
    br_sslio_init(&ioc, &sc->eng, sock_read, &fd, sock_write, &fd);

    size_t blen = body ? strlen(body) : 0;
    char req[2048];
    int rn = snprintf(req, sizeof req,
        "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: GTA6-FM/2.1\r\nAccept: */*\r\n"
        "Connection: close\r\nContent-Length: %zu\r\n%s\r\n",
        method, path, host, blen, headers ? headers : "");
    if (rn <= 0 || rn >= (int)sizeof req) { snprintf(err, errsz, "cabeceras demasiado largas"); goto done; }
    if (br_sslio_write_all(&ioc, req, (size_t)rn) ||
        (blen && br_sslio_write_all(&ioc, body, blen)) ||
        br_sslio_flush(&ioc)) {
        int e = br_ssl_engine_last_error(&sc->eng);
        if (e) snprintf(err, errsz, "TLS error %d al enviar%s", e,
                        e == BR_ERR_X509_NOT_TRUSTED ? " (certificado no confiable)" :
                        e == BR_ERR_X509_EXPIRED ? " (fecha de la consola o certificado caducado)" : "");
        else snprintf(err, errsz, "conexion cerrada al enviar");
        goto done;
    }

    size_t n = 0;
    while (n < rawsz) {
        int r = br_sslio_read(&ioc, raw + n, rawsz - n);
        if (r <= 0) break;
        n += (size_t)r;
        raw[n] = 0;
        if (response_complete(raw, n)) break;
    }
    raw[n] = 0;
    if (n < 12 || strncmp(raw, "HTTP/1.", 7)) {
        int e = br_ssl_engine_last_error(&sc->eng);
        if (e) snprintf(err, errsz, "TLS error %d al recibir", e);
        else snprintf(err, errsz, "respuesta vacia");
        goto done;
    }
    status = atoi(raw + 9);

    const char *hend = find_hdr_end(raw, n);
    if (hend && out && outsz) {
        char *b = (char *)hend;
        size_t bl = n - (size_t)(hend - raw);
        const char *te = hdr_value(raw, hend, "Transfer-Encoding");
        if (te && !strncasecmp(te, "chunked", 7)) {
            long d = dechunk(b, bl);
            bl = d >= 0 ? (size_t)d : 0;
        }
        if (bl > outsz - 1) bl = outsz - 1;
        memcpy(out, b, bl);
        out[bl] = 0;
    }
    /* No br_sslio_close(): it waits for the peer's close_notify, and we already
       have the full response (Connection: close). */

done:
    close(fd);
    free(raw);
    free(iobuf);
    free(xc);
    free(sc);
    return status;
}
