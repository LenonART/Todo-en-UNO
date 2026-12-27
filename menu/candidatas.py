# writes LeonidaMenu/src/candidatas003.h from the matcher (two fingerprint files of the game). usage: candidatas.py menu_src
import sys, re
sys.path.insert(0, '/tmp/lector2')
from empareja import V, Par
S = sys.argv[1]
H = '/mnt/project-files/lector-versiones/huellas/completo-PPSA38500-01.00%d.001.bin'
P = Par(V(H % 2), V(H % 3))
def group(n, conf):
    if conf < 2: return 'dudosas'
    for g, keys in (('mensajes', 'MESSAGE NOTIFICATION TIMED_HELP TICKER TOAST OBJECTIVE_TEXT LABEL'), ('sonidos', 'SOUND'),
                    ('esp', 'DRAW_ ESP_'), ('vehiculos', 'VEHICLE_'), ('imagenes', 'TEXTURE SURFACE TXD_ ASSET_'),
                    ('ropa', 'APPEARANCE WARDROBE OUTFIT REQUEST MODEL PED_INIT'), ('mundo', 'WEATHER FLOOD CLOCK WATER CAMERA'),
                    ('nativas', 'NATIVE_'), ('resto', '')):
        if any(k in n for k in keys.split()) or g == 'resto':
            return g
G = ['nativas', 'mensajes', 'sonidos', 'esp', 'vehiculos', 'imagenes', 'ropa', 'mundo', 'resto', 'dudosas']
rows, none = [], []
for n, va in re.findall(r'\[(GA_\w+)\] = \{UINT64_C\((0x[0-9a-f]+)\), UINT64_C\(0x0\)', open(S + '/gameaddr.c').read()):
    m = P.busca(int(va, 16) - 0x400000)
    if m[0] is None: none.append(n); continue
    rows.append((n, m[0] + 0x400000, G.index(group(n, m[1])), m[1]))
with open(S + '/candidatas003.h', 'w') as f:
    f.write('/* 01.003.001 addresses that are CANDIDATES: found by matching the two versions of the game (Todo en UNO), not\n'
            ' * checked on a console. Written by candidatas.py. */\n#pragma once\n#include <stdint.h>\n#include "gameaddr.h"\n')
    f.write('#define CAND_GROUPS %d\nstatic const char *const cand_group[CAND_GROUPS] = {%s};\n' % (len(G), ', '.join('"%s"' % g for g in G)))
    f.write('typedef struct { uint16_t id; uint8_t group, sure; uint64_t at; const char *name; } Candidate;\nstatic const Candidate cand[] = {\n')
    for n, at, g, c in rows: f.write('\t{%s, %d, %d, UINT64_C(%#x), "%s"},\n' % (n, g, c, at, n[3:]))
    f.write('};\nstatic const char *const cand_none[] = {%s};\n' % ', '.join('"%s"' % n[3:] for n in none))
from collections import Counter
print(len(rows), 'candidates', len(none), 'none', Counter(G[r[2]] for r in rows))
