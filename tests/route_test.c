/* cc -Wall -Isrc/player -Isrc/svc tests/route_test.c -o /tmp/route_test && /tmp/route_test extra/menu.elf */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "route.h"
#include "menu_given.h"
int main(int argc, char **argv) {
    static const unsigned classic[] = { 0x01000000, 0x04030000, 0x09600000, 0x12700000, 0x13600000, 0x13ff0000 }, late[] = { 0x14000000, 0x14230000, 0x14420000 };
    for (int i = 0; i < 6; i++) assert(route_for(classic[i]) == ROUTE_CLASSIC);
    for (int i = 0; i < 3; i++) assert(route_for(late[i]) == ROUTE_14);
    struct report r = { .head = "v32" };
    char b[1024], small[40];
    strcpy(r.part[PART_MENU], "dentro del juego");
    assert(report_text(&r, b, sizeof b) == (int)strlen(b) && strstr(b, "radio     : aun nada\n") && strstr(b, "mod menu  : dentro del juego\n"));
    memset(small, 'x', sizeof small);
    report_text(&r, small, sizeof small);
    assert(memchr(small, 0, sizeof small));

    uint8_t e[96] = "TODO-UNO";
    assert(!menu_given_at(e, sizeof e) && !menu_given_at(e, 8));
    memcpy(e + 30, MENU_GIVEN_MARK, 16);
    assert(menu_given_at(e, sizeof e) == 46 && menu_given_at(e, 62) == 46 && !menu_given_at(e, 61));
    e[50] = 1;
    assert(!menu_given_at(e, sizeof e));   /* not empty */
    e[50] = 0;
    memcpy(e + 62, MENU_GIVEN_MARK, 16);
    assert(!menu_given_at(e, sizeof e));   /* twice */
    if (argc > 1) {   /* the menu that goes into the ELF has the place */
        FILE *f = fopen(argv[1], "rb");
        uint8_t *d = malloc(16 << 20);
        const size_t n = fread(d, 1, 16 << 20, f), at = menu_given_at(d, n);
        printf("%s: %#zx\n", argv[1], at);
        assert(at);
    }
    puts("route: ok");
    return 0;
}
