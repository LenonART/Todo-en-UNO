import sys
R = sys.argv[1] + '/native/one/'
def sub(f, prs):
    s = open(R + f, encoding='utf-8', newline='').read()
    for a, b in prs:
        assert s.count(a) == 1, (f, s.count(a), a[:70])
        s = s.replace(a, b)
    open(R + f, 'w', encoding='utf-8', newline='').write(s)

sub('patches.inc', [
('''#include "user_patches.inc" /* the players' own XML patches */
''', '''#include "user_patches.inc" /* the players' own XML patches */

/* LenonART 2026-12-15: next to the Leonida menu only the menu patches the game. GTA6-FM's all-in-one payload makes this
 * file before it starts this payload and removes it when it does not bring Leonida. What stays ours is what frame
 * generation itself needs and the menu does not have: "gpumem" (a base PS5 cannot start the game without it),
 * "fx-lifetime", and the PSSR set of a Pro. Nothing of the player's switches is changed on disk. */
#define GP_MENU_OWNS "/data/gta6-fm/leonida-patches"
static int gp_menu_owns(void) {
    struct stat st;
    return stat(GP_MENU_OWNS, &st) == 0;
}
static int gp_needed(const char *id) {
    return strcmp(id, "gpumem") == 0 || strcmp(id, "fx-lifetime") == 0 || strncmp(id, "pssr-", 5) == 0 ||
           strncmp(id, "ps5-preset", 10) == 0;
}
'''),
('''    if (!said) {
        out("game patches: this console's direct memory''', '''    const int menu = gp_menu_owns();
    if (menu) {
        for (int i = 0; i < GP_COUNT; i++)
            if (want[i] && !gp_needed(GP_PATCHES[i].id)) {
                want[i] = 0;
                n--;
                if (!said)
                    out("game patches: \\"%s\\" left to the Leonida menu - not applied here\\n", GP_PATCHES[i].name);
            }
        if (up_want && !said)
            out("your patches: %d switched on, left out - the Leonida menu patches the game\\n", up_want);
        for (int k = 0; k < up_n; k++)
            if (up_ents[k].state == UP_WANT)
                up_ents[k].state = UP_OFF;
        up_want = 0;
    }
    if (!said) {
        out("game patches: this console's direct memory'''),
('''    const int res_prof = gp_res_profile_want();
''', '''    const int res_prof = menu ? 0 : gp_res_profile_want(); /* the menu's 1080p / 720p write the same place */
'''),
])
sub('cave.inc', [
('''0x8f6b000u, one_threadblob_len(), 0};
''', '''0x8f6b000u, one_threadblob_len(), 0};
    /* LenonART 2026-12-17: with the Leonida menu in charge of the patches the module loader goes to the bottom of the
     * padding. Leonida's Freecam takes 0x8f6b000..0x8f6b3b1, GTA6-FM 0x8f6b400..0x8f6b52d and Leonida v0.7's hooks
     * 0x8f6b600..0x8f6be0e + its 120 Hz cave at 0x8f6be10, all written when the world is up, before this piece. Down
     * here only No clothing and Mandy/Vicky write, and those need the launch hook's place too, so Leonida refuses them. */
    if (gp_menu_owns())
        g_cl[1].pref = 0x8f69300u;
'''),
])
print('ok')
