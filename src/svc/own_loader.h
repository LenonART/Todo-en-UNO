#pragma once
#include <stddef.h>
#include <stdint.h>
/* The console's ELF loader (port 9021) can be gone by the time the game closes: seen on 14.42, together with ps5debug.
 * Then this one starts another copy of it, which is carried inside, and nothing else has to change: the generator's
 * resident part sends its payloads through that port too. */
#ifdef VR_EXTRAS
void vr_loader_log(void (*log)(const char *));
/* 0: sent. 9021 first; if it does not answer, our own copy of the loader; if that does not either, straight into a new
 * process. */
int vr_loader_send(const uint8_t *b, size_t n);
/* Who holds port 9021 and 744, or why that cannot be told. Logs only when it changes. */
void vr_loader_watch(void);
#else
static inline void vr_loader_log(void (*log)(const char *)) { (void)log; }
static inline void vr_loader_watch(void) {}
#endif
