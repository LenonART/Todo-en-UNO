#pragma once
#include <stddef.h>

/* Spotify Web API client that runs entirely on the PS5 (HTTPS via BearSSL, https.c).
 * Controls the official Spotify app on the console through Spotify Connect.
 * Config: /data/gta6-fm/spotify.txt (client_id=..., optional device_name=...). */
int vr_spotify_init(void (*log)(const char *));
int vr_spotify_command(const char *command, char *reply, size_t reply_size);
int vr_spotify_nowplaying(char *out, size_t out_size);
int vr_spotify_is_configured(void);   /* client_id present (API control possible) */
int vr_spotify_is_authorized(void);   /* account linked (refresh token saved) */
int vr_spotify_api_ready(void);       /* authorized and not blocked (Premium); else manual mode */
int vr_spotify_setup_url(char *out, size_t out_size); /* http://<ps5-ip>:1853 */

/* Level 2 bridge: control the PS5 Spotify app with no Premium, via a script
 * injected into its frontend by the bundled Spotless. The local HTTP server
 * (always on) relays commands and now-playing. */
int  vr_spotify_bridge_alive(void);                    /* webview seen in last ~6s */
void vr_spotify_bridge_send(const char *cmd);          /* queue pause/resume/toggle/next/prev */
int  vr_spotify_bridge_nowplaying(char *out, size_t n);/* "Title - Artist"; ret paused:1/0/-1 */
