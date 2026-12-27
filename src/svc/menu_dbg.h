#pragma once
#include <sys/types.h>
#define MENU_DBG_PORT 745
/* Serves the Mod Menu's loader on 127.0.0.1:MENU_DBG_PORT, for the game pid only. 0 when it is listening. */
int vr_menu_dbg_failed(void);   /* requests for memory that got none, so far */
int vr_menu_dbg_start(pid_t pid, void (*log)(const char *));
