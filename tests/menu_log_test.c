/* cc -Isrc/player tests/menu_log_test.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include "menu_log.h"
int main(void) {
    char l[80];
    assert(menu_log_read("", 5, l, sizeof l) == MENU_LOG_BUSY && !l[0]);
    assert(menu_log_read("", 45, l, sizeof l) == MENU_LOG_FAILED);
    assert(menu_log_read("probe: ok\nwait: not in story mode yet, waiting for the HUD\n", 600, l, sizeof l) == MENU_LOG_BUSY);
    /* a note on the sound slot (YTRadio is there) is not a failure */
    const char *in = "wait: in story mode after 2 s\nhooks: the sound slot at 0xa795598 holds 0xec02800\n"
                     "hooks: frame, controller, render, image and sound in place\nmusic: 3 songs\n";
    assert(menu_log_read(in, 0, l, sizeof l) == MENU_LOG_IN && !strcmp(l, "music: 3 songs"));
    assert(menu_log_read("alloc: could not patch the frame hook site\n", 3, l, sizeof l) == MENU_LOG_BUSY);
    assert(menu_log_read("alloc: could not patch the frame hook site\n", 45, l, sizeof l) == MENU_LOG_FAILED);
    assert(!strcmp(l, "alloc: could not patch the frame hook site"));
    assert(menu_log_read("another loader is already running; exiting\n", 0, l, sizeof l) == MENU_LOG_FAILED);
    assert(menu_log_read("wait: the game closed; nothing was written", 0, l, sizeof l) == MENU_LOG_FAILED);
    puts("menu_log: ok");
}
