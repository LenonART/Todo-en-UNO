#pragma once
#include <stdint.h>
#include <string.h>
/* The place in the Mod Menu's loader for memory we already got from the game (GivenMemory in its given_memory.hpp): 16 bytes to
 * find it by, then the address and the size, zero in the file. With zeros the loader brings memory of its own. */
#define MENU_GIVEN_MARK "TODO-UNO-MEMORIA"
struct menu_given { uint64_t address, size; };

/* The file offset of the two numbers, or 0: not there, there twice, or not zero. */
static inline size_t menu_given_at(const uint8_t *elf, size_t n) {
    const size_t mark = sizeof MENU_GIVEN_MARK - 1, whole = mark + sizeof(struct menu_given);
    static const struct menu_given none;
    size_t found = 0;
    for (size_t i = 0; i + whole <= n; i++) {
        const uint8_t *p = memchr(elf + i, MENU_GIVEN_MARK[0], n - whole - i + 1);
        if (!p) break;
        i = (size_t)(p - elf);
        if (memcmp(p, MENU_GIVEN_MARK, mark)) continue;
        if (found || memcmp(p + mark, &none, sizeof none)) return 0;
        found = i + mark;
    }
    return found;
}
