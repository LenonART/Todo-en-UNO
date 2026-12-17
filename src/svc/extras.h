#pragma once
/* All-in-one build only: other payloads carried inside gta6fm-todo-en-uno.elf, byte for
 * byte (extra/ *.elf). Each one runs as its own process via the ELF loader. */
enum { VR_X_PS5DEBUG, VR_X_FRAMEGEN, VR_X_LEONIDA, VR_X_YTRADIO };
int vr_extra_bundled(int id);
/* Returns 0 if sent, -1 on error or if this build does not carry it. */
int vr_extra_launch(int id, void (*log)(const char *));
/* 1 if something already listens on ps5debug's port (744). */
int vr_ps5debug_running(void);
