# the test build: candidates for 01.003.001 behind switches per group, and a report of what was used
def R(p, a, b, n=1):
    s = open(p, encoding='utf-8').read(); assert s.count(a) == n, (p, a, s.count(a)); open(p, 'w', encoding='utf-8').write(s.replace(a, b))
S = 'LeonidaMenu/src/'
R(S + 'gameaddr.h', 'static inline uint64_t ga_raw(int id) { return g_game_version ? g_game_addrs[id].v003 : g_game_addrs[id].v002; }',
'''/* test build: one candidate per address without a verified pair (0: off), what was used, and the last one */
extern uint64_t g_ga_cand[GA_COUNT];
extern uint32_t g_ga_used[(GA_COUNT + 31) / 32];
extern uint32_t g_ga_last;
extern void (*g_ga_wait)(uint32_t);
static inline uint64_t ga_raw(int id)
{
	if (!g_game_version) return g_game_addrs[id].v002;
	if (g_game_addrs[id].v003) return g_game_addrs[id].v003;
	const uint64_t v = g_ga_cand[id];
	if (v && !(g_ga_used[id / 32] & (1u << (id % 32)))) {
		__atomic_fetch_or(&g_ga_used[id / 32], 1u << (id % 32), __ATOMIC_SEQ_CST);
		g_ga_last = (uint32_t)id;
		if (g_ga_wait) g_ga_wait(100000); /* the loader writes it down before it is used */
	}
	return v;
}''')
R(S + 'gameaddr.c', 'uint32_t g_game_version;\n', '''uint32_t g_game_version;
uint64_t g_ga_cand[GA_COUNT];
uint32_t g_ga_used[(GA_COUNT + 31) / 32];
uint32_t g_ga_last;
void (*g_ga_wait)(uint32_t);
''')
R(S + 'runtime.c', 'g_game_version = c->game_version;', 'g_game_version = c->game_version;\n\tg_ga_wait = c->usleep;')
M = 'LeonidaLoader/Makefile'
R(M, 'image_hook g_media g_picHook g_game_version', 'image_hook g_media g_picHook g_game_version g_ga_cand g_ga_used g_ga_last')
R('LeonidaMenu/Makefile', 'KEEP += image_hook g_media g_picHook g_game_version', 'KEEP += image_hook g_media g_picHook g_game_version g_ga_cand g_ga_used g_ga_last')
L = 'LeonidaLoader/source/main.c'
R(L, '#include "visual_sites.h"', '#include "candidatas003.h"\n#include <signal.h>\n#include <sys/stat.h>\n#include "visual_sites.h"')
R(L, '// 0x8820\nint main(void)\n{', r'''/* ---- the test report for 01.003.001 ---- */
#define REPORT_DIR "/data/todo-en-uno"
#define REPORT REPORT_DIR "/informe003.txt"
#define SWITCHES REPORT_DIR "/funciones003.txt"

static void report(const char *fmt, ...)
{
	FILE *f = fopen(REPORT, "a");
	if (!f) return;
	va_list a;
	va_start(a, fmt);
	vfprintf(f, fmt, a);
	va_end(a);
	fclose(f);
}

static void save_switches(const int on[CAND_GROUPS])
{
	FILE *f = fopen(SWITCHES, "w");
	if (!f) return;
	for (int g = 0; g < CAND_GROUPS; g++) fprintf(f, "%s=%d\n", cand_group[g], on[g]);
	fclose(f);
}

/* all groups on but the doubtful one, unless the file says otherwise */
static void load_switches(int on[CAND_GROUPS])
{
	for (int g = 0; g < CAND_GROUPS; g++) on[g] = strcmp(cand_group[g], "dudosas") != 0;
	FILE *f = fopen(SWITCHES, "r");
	if (!f) return;
	char line[80];
	while (fgets(line, sizeof(line), f))
		for (int g = 0; g < CAND_GROUPS; g++) {
			size_t n = strlen(cand_group[g]);
			if (!strncmp(line, cand_group[g], n) && line[n] == '=') on[g] = line[n + 1] == '1';
		}
	fclose(f);
}

static void install_candidates(uint64_t image, const int on[CAND_GROUPS])
{
	static uint64_t table[GA_COUNT];
	memset(table, 0, sizeof(table));
	report("\n==== 01.003.001, pid %d ====\n", PID);
	for (unsigned i = 0; i < sizeof(cand) / sizeof(cand[0]); i++) {
		if (on[cand[i].group]) table[cand[i].id] = cand[i].at;
		report("%s %-9s %s 0x%lx (%d de 3)\n", on[cand[i].group] ? "cargada " : "saltada ", cand_group[cand[i].group], cand[i].name,
		       (unsigned long)cand[i].at, cand[i].sure);
	}
	for (unsigned i = 0; i < sizeof(cand_none) / sizeof(cand_none[0]); i++) report("sin direccion: %s\n", cand_none[i]);
	dbg_write(PID, image + MENU_SYM_g_ga_cand, table, sizeof(table));
}

/* Stays while the game runs and writes down each candidate the first time the menu uses it.  A game that ends within
 * 30 s of a new one has that group switched off for the next start, so one bad address does not hide the others. */
static void watch_candidates(uint64_t image, int on[CAND_GROUPS])
{
	uint32_t seen[(GA_COUNT + 31) / 32] = {0}, now[(GA_COUNT + 31) / 32];
	int last = -1, group = -1;
	time_t when = 0;
	while (kill(PID, 0) == 0) {
		memset(now, 0, sizeof(now));
		dbg_read(PID, image + MENU_SYM_g_ga_used, now, sizeof(now));
		for (unsigned i = 0; i < sizeof(cand) / sizeof(cand[0]); i++) {
			const int id = cand[i].id;
			const uint32_t bit = 1u << (id % 32);
			if (!(now[id / 32] & bit) || (seen[id / 32] & bit)) continue;
			seen[id / 32] |= bit;
			last = (int)i, group = cand[i].group, when = time(NULL);
			report("usada    %-9s %s\n", cand_group[group], cand[i].name);
		}
		usleep(20000);
	}
	if (last >= 0 && time(NULL) - when <= 30) {
		on[group] = 0;
		save_switches(on);
		report("EL JUEGO SE CERRO justo despues de usar %s: el grupo %s queda apagado para la proxima vez\n", cand[last].name,
		       cand_group[group]);
	} else
		report("juego cerrado; ultima usada: %s\n", last >= 0 ? cand[last].name : "ninguna");
}

// 0x8820
int main(void)
{''')
R(L, '	/* The pictures need game structures', '	int groups[CAND_GROUPS] = {0};\n	if (version == 1) {\n		mkdir(REPORT_DIR, 0777);\n		load_switches(groups);\n		install_candidates(image, groups);\n	}\n\n	/* The pictures need game structures')
R(L, 'if (version == 0) install_pictures(image);', 'if (version == 0 || groups[5] /* imagenes */) install_pictures(image);')
R(L, '	LOG("menu installed: L3 + Square");\n', '	LOG("menu installed: L3 + Square");\n	if (version == 1) {\n		save_switches(groups);\n		report("menu puesto en el juego\\n");\n		watch_candidates(image, groups);\n	}\n')
R(L, '#include <stdbool.h>\n', '#include <stdarg.h>\n#include <stdbool.h>\n#include <time.h>\n')
# v11: every log of the menu in one folder
R(L, '"/data/leonida_loader.log"', '"/data/mod menu/leonida_loader.log"')
R(L, '#define REPORT_DIR "/data/todo-en-uno"', '#define REPORT_DIR "/data/mod menu"')
R(L, '	FILE *f = fopen(LOG_PATH, "a");', '	mkdir("/data/mod menu", 0777);\n	FILE *f = fopen(LOG_PATH, "a");')
R(L, '#include <time.h>\n', '#include <time.h>\n#include <sys/stat.h>\n')
# v12: nothing is hooked unless the menu's bytes are really in the game; on 01.003.001 the two places that did not
# look as expected are chained to what they really hold
R(L, 'static void dbg_write(int pid, uint64_t addr, const void *buf, int len)', 'static int g_write_failed;\nstatic void dbg_write(int pid, uint64_t addr, const void *buf, int len)')
R(L, '	if (!send_all(buf, len)) return;\n	dbg_status();', '	if (!send_all(buf, len)) return;\n	if (dbg_status()) g_write_failed = 1;')
R(L, '	int groups[CAND_GROUPS] = {0};', '''	if (g_write_failed) {
		LOG("the menu could not be written into the game: nothing was hooked");
		return 8;
	}

	int groups[CAND_GROUPS] = {0};''')
R(L, '	/* Hook 1: pad callback. */', '	g_write_failed = 0; /* a picture that did not arrive is only a picture */\n\n	/* Hook 1: pad callback. */')
R(L, '''	if (rd64(GAME_ONACQUIRE_SLOT) != GAME_ONACQUIRE_ORIG) LOG("warn: OnAcquire slot mismatch");
	put64(GAME_ONACQUIRE_SLOT, image + MENU_SYM_acq_hook);''', '''	{
		const uint64_t had = rd64(GAME_ONACQUIRE_SLOT);
		snprintf(msg, sizeof(msg), "OnAcquire slot holds 0x%lx, expected 0x%lx", had, (uint64_t)GAME_ONACQUIRE_ORIG);
		LOG(msg);
		if (had >= GAME_IMAGE_BASE && had < GAME_IMAGE_BASE + 0x9000000ul) { /* a routine of the game: go on to it */
			put64(image + MENU_SYM_g_acq_orig, had);
			put64(CTRL_ADDR + 0x38, had);
			put64(GAME_ONACQUIRE_SLOT, image + MENU_SYM_acq_hook);
		} else
			LOG("warn: OnAcquire not hooked");
	}''')
R(L, '''	int site = -1;
	for (int i = 0; i <= 0x3a && site < 0; ++i)
		if (code[i] == 0xe8 && (int64_t)GAME_PLAYER_PED_ID + i + 5 + *(int32_t *)(code + i + 1) == GAME_NATIVE_LOCK)
			site = i;''', '''	int site = -1;
	uint64_t lock = GAME_NATIVE_LOCK;
	for (int i = 0; i <= 0x3a && site < 0; ++i)
		if (code[i] == 0xe8 && (int64_t)GAME_PLAYER_PED_ID + i + 5 + *(int32_t *)(code + i + 1) == GAME_NATIVE_LOCK)
			site = i;
	if (site < 0) {
		char hex[3 * 16 + 1];
		for (int i = 0; i < 16; i++) snprintf(hex + 3 * i, 4, "%02x ", code[0x28 + i]);
		snprintf(msg, sizeof(msg), "PLAYER_PED_ID +0x28: %s", hex);
		LOG(msg);
		if (code[0x2b] == 0xe8) { /* the call the 01.002.001 build has there, to another place */
			const uint64_t to = GAME_PLAYER_PED_ID + 0x30 + (int64_t)*(int32_t *)(code + 0x2c);
			if (to >= GAME_IMAGE_BASE && to < GAME_IMAGE_BASE + 0x9000000ul) site = 0x2b, lock = to;
		}
	}''')
R(L, 'int32_t rel = (int32_t)(GAME_NATIVE_LOCK - (tramp + sizeof(stub)));', 'int32_t rel = (int32_t)(lock - (tramp + sizeof(stub)));')
R(L, '''		rel = (int32_t)(tramp - (GAME_PLAYER_PED_ID + site + 5));
		dbg_write''', '''		rel = (int32_t)(tramp - (GAME_PLAYER_PED_ID + site + 5));
		if (!g_write_failed) dbg_write''')
# v12: the clips stay off on 01.003.001 (cosmetic, many large pieces; the game closed while they were going in)
R(L, 'if (version == 0 || groups[5] /* imagenes */) install_pictures(image);', 'if (version == 0) install_pictures(image);')
