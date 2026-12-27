#pragma once
#include <stdlib.h>
#include <string.h>
/* Open Leonida's settings file: one "name=number" a line. No console calls (tests/menu_side_test.c). */
static inline char *side_line(char *b, const char *name) {
    const size_t n = strlen(name);
    for (char *p = b; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : p)
        if (!strncmp(p, name, n) && p[n] == '=') return p + n + 1;
    return NULL;
}
/* The value of a setting, or what the menu uses when the file does not have it. */
static inline int side_get(char *b, const char *name, int none) {
    const char *v = side_line(b, name);
    return v && *v >= '0' && *v <= '9' ? atoi(v) : none;
}
/* "anchor": 0 right, 1 centre, 2 left. On the right it is under the generator's menu: moved to the left. 1 when changed. */
static inline int side_to_left(char *b) {
    char *v = side_line(b, "anchor");
    if (!v || v[0] != '0' || (v[1] && v[1] != '\n' && v[1] != '\r')) return 0;
    *v = '2';
    return 1;
}
