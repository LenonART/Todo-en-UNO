"""v20: no header/footer clips on any version (the game closed at the fourth one, in v11 and in v19, two different ways
of getting memory), and one last look at the game before the first hook. usage: v20edit.py LeonidaLoader/source/main.c"""
import sys
p=sys.argv[1]; s=open(p).read()
def R(a,b):
    global s
    assert s.count(a)==1,(a,s.count(a)); s=s.replace(a,b)
R('	if (version == 0) install_pictures(image);\n	else LOG("pictures: off on this game version");','	(void)install_pictures;\n	LOG("pictures: off, plain header and footer");')
R('	/* Hook 1: pad callback. */\n','''	/* a game that died answers zeros: look at three known things before the first hook */
	{
		uint8_t look[16] = {0};
		const uint64_t pad_now = rd64(GAME_PAD_CALLBACK_SLOT), mark = rd64(CTRL_ADDR);
		dbg_read(PID, GAME_PLAYER_PED_ID, look, sizeof(look));
		int any = 0;
		for (int i = 0; i < 16; i++) any |= look[i];
		snprintf(msg, sizeof(msg), "before the hooks: pad 0x%lx (0x%lx), mark %d, code %d", pad_now, cb.orig_pad_cb, mark == CTRL_MAGIC, any != 0);
		LOG(msg);
		if (!pad_now || pad_now != cb.orig_pad_cb || mark != CTRL_MAGIC || !any)
			return finish(10, "FALLO el juego dejo de responder, nada enganchado");
	}

	/* Hook 1: pad callback. */
''')
R('	uint8_t code[0x40];','	uint8_t code[0x40] = {0};')
open(p,'w').write(s)
