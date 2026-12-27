/* cc -Isrc/player tests/menu_side_test.c -o /tmp/t && /tmp/t */
#include <assert.h>
#include <stdio.h>
#include "menu_side.h"
int main(void) {
    char a[] = "open_left=0\nmy_anchor=0\nanchor=0\noffset_x=40\n", b[] = "anchor=1\n", c[] = "", d[] = "anchor=0", e[] = "anchor=07\n";
    assert(side_get(a, "anchor", 9) == 0 && side_to_left(a) && !strcmp(a, "open_left=0\nmy_anchor=0\nanchor=2\noffset_x=40\n"));
    assert(!side_to_left(a) && side_get(a, "offset_x", 0) == 40 && side_get(a, "open_right", 7) == 7);
    assert(!side_to_left(b) && !side_to_left(c) && side_to_left(d) && !strcmp(d, "anchor=2") && !side_to_left(e));
    puts("menu_side: ok");
    return 0;
}
