#pragma once
#include <stddef.h>
#include <stdint.h>
/* All-in-one build only: other payloads carried inside TODO-EN-UNO-V32-PRIVADO.elf, byte for
 * byte (extra/ *.elf). Each one runs as its own process via the ELF loader. */
enum { VR_X_PS5DEBUG, VR_X_FRAMEGEN, VR_X_MENU, VR_X_YTRADIO, VR_X_PS5DEBUG14 };
int vr_extra_bundled(int id);
/* Returns 0 if sent, -1 on error or if this build does not carry it. */
int vr_extra_launch(int id, void (*log)(const char *));
/* Sends it again (after the game closed), from the copy kept in /data/todo-en-uno. */
int vr_extra_relaunch(int id, void (*log)(const char *));
/* The bundled ELF itself, for a look into it; NULL when this build has none or gave it back. */
const uint8_t *vr_extra_bytes(int id, size_t *n);
int vr_extra_send_with(int id, size_t at, const void *with, size_t n, void (*log)(const char *));
/* 1 if a copy of it is running now (its port or lock is held). */
int vr_extra_running(int id);
/* 1 while the generator's resident launcher runs. */
int vr_framegen_resident(void);
/* 1 if something already listens on ps5debug's port (744). */
int vr_ps5debug_running(void);
