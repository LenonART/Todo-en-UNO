"""v19: the loader asks ps5debug-NG (744) first, as the original does, and the launcher's own server (745) only when
nothing listens there. Memory refused: it stops, nothing written. It leaves its outcome in menu-estado.txt for the launcher to show.
usage: v19edit.py LeonidaLoader/source/main.c"""
import sys
p=sys.argv[1]; s=open(p).read()
def R(a,b,n=1):
    global s
    assert s.count(a)==n,(a,s.count(a)); s=s.replace(a,b)
R('#define PS5DEBUG_PORT 745 /* LenonART: the launcher answers these requests itself */','''#ifndef PS5DEBUG_PORT
#define PS5DEBUG_PORT 744
#endif
#define OWN_PORT 745 /* LenonART: the launcher answers the same requests itself, the second choice */
#define STATE_PATH "/data/mod menu/menu-estado.txt"''')
R('static bool send_all(const void *buf, int len)','''/* the outcome, one line: "OK ..." or "FALLO ..." */
static int finish(int rc, const char *text)
{
	mkdir("/data/mod menu", 0777);
	FILE *f = fopen(STATE_PATH ".tmp", "w");
	if (f) {
		fputs(text, f);
		fclose(f);
		rename(STATE_PATH ".tmp", STATE_PATH);
	}
	LOG(text);
	return rc;
}

static int g_port;
static bool dbg_connect(int port)
{
	if (g_sock >= 0) close(g_sock);
	g_sock = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in sa = {0};
	sa.sin_family = AF_INET;
	sa.sin_port = htons(port);
	sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	/* an answer that never comes must not hang the loader */
	struct timeval tv = {.tv_sec = 60};
	setsockopt(g_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	if (g_sock < 0 || connect(g_sock, (struct sockaddr *)&sa, sizeof(sa)) != 0) return false;
	g_port = port;
	return true;
}

static bool send_all(const void *buf, int len)''')
R('#include <sys/time.h>\n','#include <sys/time.h>\n') if '#include <sys/time.h>' in s else R('#include <time.h>\n','#include <time.h>\n#include <sys/time.h>\n')
# a write that got no answer is a failed write too
R('''	if (!send_cmd(CMD_PROC_WRITE, &wp, sizeof(wp))) return;
	if (!recv_status_ok()) return;
	if (!send_all(buf, len)) return;
	if (dbg_status()) g_write_failed = 1;''','''	if (!send_cmd(CMD_PROC_WRITE, &wp, sizeof(wp)) || !recv_status_ok() || !send_all(buf, len)) {
		g_write_failed = 1;
		return;
	}
	(void)dbg_status();
	/* what counts is what is there now */
	uint8_t *back = calloc(1, len);
	if (back) dbg_read(pid, addr, back, len);
	if (!back || memcmp(back, buf, len)) g_write_failed = 1;
	free(back);''')
if '#include <errno.h>' not in s: s=s.replace('#include <stdarg.h>','#include <errno.h>\n#include <stdarg.h>',1)
a=s.index('	g_sock = socket(AF_INET, SOCK_STREAM, 0);\n	struct sockaddr_in sa = {0};\n	sa.sin_family = AF_INET;\n	sa.sin_port = htons(PS5DEBUG_PORT);')
b=s.index('	if (rd64(CTRL_ADDR) == CTRL_MAGIC) {')
s=s[:a]+'''	g_sock = -1;
	if (!dbg_connect(PS5DEBUG_PORT) && !dbg_connect(OWN_PORT)) return finish(2, "FALLO debug NG no responde");
	snprintf(msg, sizeof(msg), "pid %d, port %d", PID, g_port);
	LOG(msg);

'''+s[b:]
R('''		LOG("game not running");
		return 1;''','''		return finish(1, "FALLO el juego no esta abierto");''')
R('''		LOG("menu already loaded - restart the game");
		return 0;''','''		return finish(0, "OK ya estaba cargado");''')
i=s.index('		LOG("game version not recognised'); j=s.index('		return 6;\n',i)
s=s[:i]+'		return finish(6, "FALLO version del juego no reconocida");\n'+s[j+len('		return 6;\n'):]
a=s.index('	uint64_t image = dbg_alloc(PID, image_size);'); b=s.index('	(void)dbg_protect(PID, image, image_size);')
s=s[:a]+'''	uint64_t image = 0, tramp = 0, ext = 0, ctrl = 0;
	{
		image = dbg_alloc(PID, image_size);
		tramp = image ? dbg_alloc(PID, 0x4000) : 0;
		/* the hooked call site must reach it with a rel32: ask again for a place below 2 GB */
		for (uint64_t at = 0x10000000; tramp > 0x7f000000 && at < 0x70000000; at += 0x8000000) {
			uint64_t low = dbg_alloc_hinted(PID, at, 0x4000);
			if (low && low <= 0x7f000000) tramp = low;
		}
		ext = tramp ? dbg_alloc(PID, EXT_SIZE) : 0;
		ctrl = ext ? dbg_alloc_hinted(PID, CTRL_ADDR, CTRL_PAGE_SIZE) : 0;
		snprintf(msg, sizeof(msg), "port %d: IMAGE 0x%lx T 0x%lx ext 0x%lx ctrl 0x%lx", g_port, image, tramp, ext, ctrl);
		LOG(msg);
		/* refused once is enough: no second way is tried on a game that may be in a bad state (v5, 2026-12-26) */
		if (kill(PID, 0) != 0 && errno == ESRCH) return finish(3, "FALLO el juego se cerro al pedir memoria");
	}
	if (!image || !tramp || !ext) return finish(3, "FALLO el juego no dio memoria");
	if (ctrl != CTRL_ADDR) return finish(4, "FALLO la pagina de control no quedo en su sitio");
	if (tramp > 0x7f000000) return finish(5, "FALLO la memoria quedo demasiado lejos");
'''+s[b:]
R('''		LOG("the menu could not be written into the game: nothing was hooked");
		return 8;''','''		return finish(8, "FALLO no se pudo escribir el menu, nada enganchado");''')
R('	LOG("menu installed: L3 + Square");','	if (g_write_failed) return finish(9, "FALLO un gancho no se pudo escribir");\n	finish(0, "OK menu puesto: L3 + Cuadrado");')
open(p,'w').write(s)
