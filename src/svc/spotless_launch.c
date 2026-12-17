// Launches the bundled, unmodified Spotless payload as a separate process.
// Spotless keeps its own safety net (a watchdog that kills *its* process on a
// stuck cache write), so it must never run inside GTA6-FM's process.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "spotless_launch.h"
#include "svc_inject.h"

extern uint8_t vr_spotless_elf_start[];
extern uint8_t vr_spotless_elf_end[];
__asm__(".section .rodata\n"
        ".global vr_spotless_elf_start\n"
        ".global vr_spotless_elf_end\n"
        ".type   vr_spotless_elf_start, @object\n"
        ".type   vr_spotless_elf_end, @object\n"
        ".align  16\n"
        "vr_spotless_elf_start:\n"
        ".incbin \"" VR_SPOTLESS_ELF "\"\n"
        "vr_spotless_elf_end:\n"
        ".previous\n");

/* True if the 64-hex patch hash Spotless recorded after its last successful run
 * appears inside the embedded Spotless ELF, i.e. that exact patch is already live. */
static int current_patch_installed(void) {
    char sha[72] = {0};
    FILE *f = fopen("/data/spotless/installed.sha", "r");
    if (!f) return 0;
    size_t n = fread(sha, 1, 64, f);
    fclose(f);
    if (n != 64) return 0;
    const uint8_t *p = vr_spotless_elf_start, *end = vr_spotless_elf_end;
    for (; p + 64 <= end; p++)
        if (*p == (uint8_t)sha[0] && !memcmp(p, sha, 64)) return 1;
    return 0;
}

int vr_spotless_launch(int mode, void (*log)(const char *)) {
    if (mode == VR_SPOTLESS_OFF) return 0;
    if (mode == VR_SPOTLESS_AUTO && current_patch_installed()) {
        if (log) log("spotless: current patch already installed (auto), not launched");
        return 0;
    }
    size_t sz = (size_t)(vr_spotless_elf_end - vr_spotless_elf_start);
    char m[96];
    snprintf(m, sizeof m, "spotless: launching via loader (%zu bytes)", sz);
    if (log) log(m);
    if (vr_send_to_loader(vr_spotless_elf_start, sz)) {
        if (log) log("spotless: loader not reachable");
        return -1;
    }
    return 1;
}
