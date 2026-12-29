#pragma once
#include <stdint.h>
#include <sys/types.h>
#include "menu_step.h"

typedef void (*game_log_fn)(const char *fmt, ...);

pid_t game_find_gta(void);
pid_t game_find_any_gta(void);
void game_list_apps(char *o, size_t n);
void game_menu_look(struct menu_seen *out);   /* for the Mod Menu: which game, its version, is a session open */
int game_is_0103(pid_t pid);
enum sound_slot { SOUND_GAME, SOUND_YTRADIO, SOUND_OTHER };
enum sound_slot game_sound_slot(pid_t pid);
int game_init(game_log_fn log);
int game_add_custom(void);
int game_install_caves(void);
void game_cleanup_caves(void);
int game_poll_custom(void);
int game_in_vehicle(void);
pid_t game_get_pid(void);
void game_update_name(const char *title);
int game_poll_pad(void);   /* radio wheel open on Custom: 1 R2 next, -1 L2 prev, 2 Square Spotify */
void game_tune_custom(void);
int game_check_readd(void);
void game_use_0103(pid_t pid);
int game_pad_skip(void);
int game_coexist_info(void);
