#pragma once
#include <stdint.h>
#include <sys/types.h>
#define MENU_ROOM_SIZE 0x400000u   /* Open Leonida asks for 0x33e000, a little more with a long settings file */
/* Memory for Open Leonida inside the game, below 2 GB, zeroed. Its address, or 0 (the reason is logged). v3: 01.003.001. */
uint64_t vr_menu_room(pid_t pid, int v3, void (*log)(const char *));
