#pragma once
/* Bundled Spotless (GPL-3.0, src/third_party/spotless): patches the PS5 Spotify
 * app so it signs in without PSN. Runs as its own process via the ELF loader. */
enum { VR_SPOTLESS_OFF = 0, VR_SPOTLESS_ALWAYS = 1, VR_SPOTLESS_AUTO = 2 };
/* Returns 1 if launched, 0 if skipped, -1 on error. */
int vr_spotless_launch(int mode, void (*log)(const char *));
