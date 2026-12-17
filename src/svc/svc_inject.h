#pragma once
#include <stddef.h>
#include <stdint.h>
int vr_service_alive(int wait_ms);
int vr_inject_service(void (*log)(const char *));
/* Sends an ELF to the HEN loader (127.0.0.1:9021); it runs as its own process. */
int vr_send_to_loader(const uint8_t *b, size_t n);
