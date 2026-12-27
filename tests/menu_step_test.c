/* cc -Isrc/player tests/menu_step_test.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include "menu_step.h"
/* runs from t=0 every 2 s; returns the time of the first act that is not WAIT (-1 none) */
static double run(struct menu_state *s, int pid, int ver_at, int ses_at, int fg, int fg_at, int load_at, double from, double to, enum menu_act *a) {
    for (double t = from; t <= to; t += 2) {
        struct menu_seen g = { pid, ver_at >= 0 && t - from >= ver_at, 0, load_at >= 0 && t - from >= load_at,
                               ses_at >= 0 && t - from >= ses_at, fg, fg_at >= 0 && t - from >= fg_at ? 0x900000000 : 0x800000000, 0, fg_at >= 0 && t - from >= fg_at };
        if ((*a = menu_step(s, &g, t)) != MENU_WAIT) return t - from;
    }
    return -1;
}
int main(void) {
    enum menu_act a;
    struct menu_state s = {0};
    assert(run(&s, 5, 0, 40, 0, -1, -1, 0, 400, &a) == 50 && a == MENU_SEND);            /* no generator */
    assert(run(&s, 5, 0, 0, 0, -1, 4, 52, 400, &a) == 4 && a == MENU_LOADED);            /* and it went in */
    assert(run(&s, 5, 0, 0, 0, -1, -1, 60, 900, &a) == -1);                              /* never again in this game */
    assert(run(&s, 6, 0, 40, 1, 90, -1, 1000, 1400, &a) == 100 && a == MENU_SEND);       /* 10 s after the generator */
    assert(run(&s, 6, 0, 0, 1, -1, -1, 1102, 1400, &a) == 18 && a == MENU_FAILED);
    assert(run(&s, 7, 0, 40, 1, -1, -1, 2000, 2400, &a) == 340 && a == MENU_SEND);       /* the generator never came up */
    assert(run(&s, 8, -1, 40, 1, 90, -1, 3000, 3900, &a) == 60 && a == MENU_OTHER_VERSION);
    assert(run(&s, 8, -1, 40, 1, 90, -1, 3062, 3900, &a) == -1);
    assert(run(&s, 9, 0, -1, 0, -1, -1, 5000, 9000, &a) == -1);                          /* start screen: no session */
    assert(run(&s, 0, 0, 0, 0, -1, -1, 9100, 9200, &a) == -1);                           /* closed */
    {   /* 01.003.001, no generator */
        struct menu_state z = {0};
        struct menu_seen g = { .pid = 3, .build_0103 = 1 };
        assert(menu_step(&z, &g, 0) == MENU_WAIT);
        assert(menu_step(&z, &g, 61) == MENU_OPEN_LEONIDA);
        assert(menu_step(&z, &g, 63) == MENU_WAIT);
    }
    {   /* with it: 10 s after its report says done, or after the long wait */
        struct menu_state z = {0};
        struct menu_seen g = { .pid = 3, .build_0103 = 1, .wait_framegen = 1 };
        assert(menu_step(&z, &g, 0) == MENU_WAIT && menu_step(&z, &g, 200) == MENU_WAIT);
        g.fg_done = 1;
        assert(menu_step(&z, &g, 202) == MENU_WAIT && menu_step(&z, &g, 211) == MENU_WAIT);
        assert(menu_step(&z, &g, 212) == MENU_OPEN_LEONIDA);
        struct menu_state y = {0};
        g.fg_done = 0;
        assert(menu_step(&y, &g, 0) == MENU_WAIT && menu_step(&y, &g, 419) == MENU_WAIT);
        assert(menu_step(&y, &g, 420) == MENU_OPEN_LEONIDA);
    }
    {   /* no memory: asked again, three times in all */
        struct menu_state z = {0};
        struct menu_seen g = { .pid = 4, .version_ok = 1, .session = 1 };
        double t = 0;
        int sent = 0, failed = 0;
        for (; t < 600; t += 2) {
            enum menu_act m = menu_step(&z, &g, t);
            if (m == MENU_SEND) sent++, g.no_memory = 0;
            else if (sent) g.no_memory = 1;
            failed += m == MENU_FAILED;
        }
        assert(sent == 3 && failed == 1);
    }
    puts("menu_step: ok");
    return 0;
}
