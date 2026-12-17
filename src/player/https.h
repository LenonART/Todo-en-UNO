#pragma once
#include <stddef.h>

/* Minimal HTTPS/1.1 client on top of BearSSL (certificate-verified, embedded
 * root CAs). Independent of the console's libSceHttp2/libSceSsl.
 *   url:     https://host[:port]/path
 *   headers: extra header lines, each ending in "\r\n" (may be NULL)
 *   body:    request body or NULL
 * Returns the HTTP status code, or -1 on error (reason in err). The response
 * body is NUL-terminated in out (truncated to outsz - 1). */
int vr_https(const char *method, const char *url, const char *headers,
             const char *body, char *out, size_t outsz, char *err, size_t errsz);
