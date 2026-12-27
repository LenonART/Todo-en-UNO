#!/usr/bin/env python3
"""Editor de opciones del menú Leonida v0.2 beta.

    python3 editar.py                    lee opciones.json y crea LeonidaEditado.elf
    python3 editar.py mio.json -o X.elf  con otros nombres
    python3 editar.py --plantilla        vuelve a crear opciones.json como venía
    python3 editar.py --ver X.elf        muestra las filas que lleva un .elf ya creado

Solo necesita Python 3.8 o posterior. base_v0.2.elf no se modifica nunca.
"""
import argparse
import collections
import hashlib
import json
import re
import struct
import sys
import unicodedata
from pathlib import Path

HERE = Path(__file__).resolve().parent
BASE = HERE / "base_v0.2.elf"
SPANISH = HERE / "idioma_es.json"
LANGUAGE_CODE = HERE / "idioma.bin"  # codigo/idioma.c and codigo/emotes.c, compiled
EMOTES = HERE / "emotes.json"  # what --plantilla starts from
BASE_SHA256 = "ead94b7742317df07ddc86afb27adf1222c87c4bae6b6d5edd2578e2cf1b067b"

MENU_OFFSET, MENU_SIZE = 0x12180, 945384  # the menu ELF inside the loader

# What the loader never copies to the game: from the end of .data to the section headers.  New data goes here.
FREE_START, FREE_END = 0xE02A0, 0xE6868
NEW_VADDR, NEW_VADDR_END = 0xF8000, 0x100000  # after .bss; the loader refuses images over 0x100000
SPARE_SECTION = 13  # .llvm_jump_table_sizes, turned into a second relocation section
# The language piece: code, translations and message buffers.  It covers the relocation table in memory, which nothing
# reads there (the loader reads the file).  In the file it is spread over two gaps of zeros and the free space.
LANGUAGE_START, LANGUAGE_HOOK, LANGUAGE_END = 0xC8210, 0xC8250, 0xD93F8
GROUP = 16  # translations per group, as in codigo/idioma.c
FILE_GAPS = [(0x120, 0x4000), (0xDD418, 0xE0000)]
HTML_SITE, HTML_CODE = 0x21DF2, bytes.fromhex("554889e54157")  # html_c, start of the function
SCOPED = "~"  # in idioma_es.json, "21~Clear" is only for page 21
LANGUAGE_ROW, LANGUAGES = "principal.idioma", ["English", "Español"]
# The Emotes section: pages of ours after the menu's own 0 to 51, see codigo/emotes.c.
EMOTES_ROW, EMOTES_PAGE, MAX_GROUPS = "principal.emotes", 52, 11
EMOTE_HOOKS = [  # site, its bytes, the jump that takes their place, entry of codigo/emotes.c
    (0x21BA2, "83ff227f30", "e9", 1), (0x22970, "48b88cf7d78fc8bb0100", "e9", 2), (0x15A00, "0f87ad030000", "0f87", 3),
    (0x25B17, "0f870a020000", "0f87", 4), (0x190, "4c8d3529ce0d00", "e8", 5)]
EMOTE_STOP = ("Stop emote", "Parar emote")
LOG_PATH = b"/data/mod_menu.log"
DEAD_SECTIONS = (14, 15, 16, 17)  # .comment, .symtab, .shstrtab, .strtab

ROW = 64
PT_LOAD, SHT_NULL, SHT_RELA, R_NONE, R_RELATIVE = 1, 0, 4, 0, 8
ACTION, SUBMENU, TOGGLE, NUMBER, CHOICE, INFO, HEADING = range(7)
KINDS = {ACTION: "accion", SUBMENU: "submenu", TOGGLE: "interruptor", NUMBER: "numero", CHOICE: "lista",
         INFO: "dato", HEADING: "titulo"}

MAIN_COUNT_SITE = 0x21DCE  # page_items: mov $9,%eax, the main page without its Debug row

# key, page number, table, address of the lea that loads the page title (0: "Main Menu" is the default title)
PAGES = [
    ("principal", 0, "kMain", 0x15DB3), ("self", 49, "kSelf", 0x15DAA), ("stats", 50, "kStats", 0x15C28),
    ("wanted", 51, "kWantedPage", 0x15A2E), ("teleport", 11, "kTeleport", 0x15B09),
    ("player_model", 19, "kPlayer", 0x15A76), ("vehicle", 37, "kVehicle", 0x15DA1),
    ("paint", 42, "kVehPaint", 0x15BD7), ("weapon", 46, "kWeapon", 0x15A6A), ("world", 29, "kWorld", 0x15B15),
    ("weather", 30, "kWeatherPage", 0x15B2D), ("time", 32, "kTime", 0x15CB8), ("water", 36, "kWater", 0x15D10),
    ("misc", 33, "kMisc", 0x15B39), ("post_effects", 34, "kPostFx", 0x15A3A), ("debug", 1, "kDebug", 0x15A16),
    ("preview", 4, "kPreview", 0x15B21), ("sub_menu", 5, "kNested", 0x15BEF), ("textures", 6, "kTextures", 0x15C80),
    ("notification", 21, "kNotify", 0x15D8F), ("esp", 28, "kEsp", 0x15D98),
]
# Texts drawn around the rows, same idea.
TEXTS = [("cabecera", 0x15EC2), ("direccion", 0x16346), ("pie", 0x16446), ("version", 0x15974)]

# Notifications of the game itself: they do not go through html_c, so each one gets a buffer.  Same order as "avisos".
MESSAGES = [0x3B8E, 0x3C01, 0x3C44, 0x3CBF, 0x3D78, 0x3D8E, 0x3DEA, 0x3E44, 0x3ECC]

# The look.  Colours are immediates, sizes and gradients are shared constants and text colours are strings.
COLOURS = {  # field -> (factory colour, sites of the mov)
    "fondo": (0x0A0A0A, [0x158B4]), "control_fondo": (0x20202C, [0x1FFFD, 0x2016A]),
    "control_relleno": (0x5B6CA0, [0x2004B, 0x201B4]), "control_activo": (0xEDEDF0, [0x2005E, 0x201D1]),
    "control_detalle": (0x143AAE, [0x2009E, 0x20117, 0x2025C, 0x202EB]),
}
TEXT_COLOURS = {  # field -> (factory colour, sites of the lea)
    "texto_cabecera": ("#FFFFFF", [0x15EBB, 0x1633F]), "texto_titulo": ("#FFFFFF", [0x15DEA, 0x1F307]),
    "texto_filas": ("#FFFFFF", [0x205BE, 0x1FBFA, 0x1FA0A]), "texto_valores": ("#FFFFFF", [0x20BD8]),
    "texto_pie": ("#FFFFFF", [0x1643F]), "texto_detalle": ("#8090E0", [0x209B6]),
}
GRADIENT = [(0x1E5BFF, (0x39520, 0x398A8, 0x39840)), (0x0A1A5E, (0x396E0, 0x39718, 0x395A8))]  # red, green, blue
GRADIENT_READS = {  # constant -> the instructions of grad_rect and grad_pill that read it
    0x39520: [0x22835, 0x24BEC, 0x24C9D, 0x24D85],
    0x398A8: [0x2282C, 0x24BD2, 0x24C7B, 0x24D7C],
    0x39840: [0x2280A, 0x24BB8, 0x24C61, 0x24D5A],
    0x396E0: [0x22824, 0x24BE4, 0x24C8D, 0x24D74],
    0x39718: [0x2281C, 0x24BCA, 0x24C73, 0x24D6C],
    0x395A8: [0x227FE, 0x24BB0, 0x24C59, 0x24D4E],
}
GRADIENT_CAPS = [0x1F002, 0x1F02B]  # both ends of the scroll bar
GRADIENT_ENDS = {"degradado_cabecera": 0x16561, "degradado_pie": 0x165BF, "degradado_seleccion": 0x1F142}
GLOW_COLOUR, GLOW_FACTORY = 0x2BAD0 + 0x68 + 8, 0x0090FF
OPACITY_SITE, OPACITY_TABLE_SITE, OPACITY_TABLE = 0x15886, 0x15875, 0x39AE0
CORNER = 18
# (site, factory value, how many times the change of radius goes into it)
CORNERS = [(0x1649B, 191, 1), (0x164A3, 18, 1), (0x164C1, 93, 1), (0x164C9, 18, 1), (0x164DD, -18, -1),
           (0x16724, 255, 1), (0x1672C, 18, 1), (0x1674A, 93, 1), (0x16752, 18, 1), (0x16769, -18, -1),
           (0x20ECD, 191, 1), (0x20ED5, 18, 1), (0x20F7A, 93, 1), (0x20F82, 18, 1), (0x20F9C, -18, -1)]
CORNER_BLUR_SITE = 0x16ABE  # diameter, as an immediate
FONT, FONTS = 0xDC238, 31
FONT_FIELDS = ["fuente_cabecera", "fuente_pie", "fuente_opciones"]
HEADER_SIZE_SITE, HEADER_SIZE = 0x15EC9, 97
TITLE_ALIGN_SITE, TITLE_X_SITE, TITLE_W_SITE, WARNING_ALIGN_SITE = 0x15DE3, 0x15E04, 0x15E0C, 0x15961
PANEL_X, TEXT_X, PANEL_W, TEXT_W = (2804, 0x39538), (2822, 0x39828), (805, 0x39820), (769, 0x397E8)

# Panel on the left: the mirror of the factory place on a 3840 wide screen.  The preview box goes to its other side.
MOVE = -2573
PREVIEW_MOVE = 1084 - 2158
MOVED = {  # constant -> factory value; nothing but the panel reads them
    0x39790: 2774, 0x39538: 2804, 0x39828: 2822, 0x39528: 2954, 0x39558: 3206.5, 0x39780: 3263, 0x39798: 3459,
    0x39838: 3535.8, 0x395D8: 3554.2, 0x395D0: 3556, 0x39608: 3563, 0x395C0: 3568, 0x39568: 3591,
    0x395F0: 3511.875, 0x39888: 3546.372,
}
MOVED_NEGATIVE = {0x39890: -2822}
MOVED_PREVIEW = {0x39690: 2158}
MOVED_DOUBLES = [(0x16B8F, 2774)] + [(site, 2804) for site in (0x16152, 0x16602, 0x166A7, 0x16A4D, 0x1F182, 0x2223C)]
MOVED_INTEGERS = [(0x1FF0A, 3192), (0x1FF20, 3395), (0x1FF25, 3462), (0x1FF2A, 3193), (0x1FF2F, 3192)]
MOVED_FLOATS = [(site, 3568) for site in (0x176A0, 0x17B83, 0x17C90, 0x17D7A, 0x17EB3)] + [
    (site, 2847.5) for site in (0x177D0, 0x17897, 0x17991)]
PREVIEW_FLOATS = [(site, 2457) for site in (0x18516, 0x185B1)]
PREVIEW_VECTOR = 0x393A0

# Opening the menu: the test is "(buttons & both) == both".
BUTTONS = {"L3": (0x2, "L3", "L3"), "R3": (0x4, "R3", "R3"), "ARRIBA": (0x10, "Up", "flecha arriba"),
           "DERECHA": (0x20, "Right", "flecha derecha"), "ABAJO": (0x40, "Down", "flecha abajo"),
           "IZQUIERDA": (0x80, "Left", "flecha izquierda"), "L2": (0x100, "L2", "L2"), "R2": (0x200, "R2", "R2"),
           "L1": (0x400, "L1", "L1"), "R1": (0x800, "R1", "R1"), "TRIANGULO": (0x1000, "Triangle", "Triángulo"),
           "CUADRADO": (0x8000, "Square", "Cuadrado")}
ARROWS = {"ARRIBA", "DERECHA", "ABAJO", "IZQUIERDA"}
OPEN_FACTORY, OPEN_SITES = ["L3", "CUADRADO"], [0x18020, 0x18067]
OPEN_GLYPHS = "~INPUT_SCRIPT_LS~ + ~INPUT_SCRIPT_RLEFT~"
# "Jump (L3)" of the vehicles shares the first half of that test.  With other buttons its four exits go back to the
# instruction that reads them (0x1801D), three bytes for the read and five for the mask before the old target.
OPEN_EXITS, OPEN_OLD, OPEN_NEW = [(0x17499, 6), (0x174A6, 6), (0x174B8, 6), (0x174C8, 5)], 0x18025, 0x1801D
LOADER_TEXT_AT, LOADER_TEXT = 0x112BD, b"menu installed: L3 + Square"

FACTORY_LOOK = {
    "lado": "derecha", "esquinas": CORNER, "degradado": ["#1E5BFF", "#0A1A5E"], "degradado_cabecera": 100,
    "degradado_pie": 100, "degradado_seleccion": 100, "opacidad": 95, "opacidad_desenfoque": 40, "brillo": "#0090FF",
    "titulo_pagina": "centro", "tamano_cabecera": HEADER_SIZE, "fuente_cabecera": 25, "fuente_pie": 30,
    "fuente_opciones": 30, **{name: f"#{colour:06X}" for name, (colour, _) in COLOURS.items()},
    **{name: colour for name, (colour, _) in TEXT_COLOURS.items()},
}
# What --plantilla writes over the factory values.
OWN_LOOK = {
    "lado": "izquierda", "esquinas": 40, "degradado": ["#D81B84", "#4B1FA6"], "degradado_seleccion": 45,
    "opacidad": 92, "opacidad_desenfoque": 60, "brillo": "#FF4FB0", "titulo_pagina": "izquierda",
    "fondo": "#120A1E", "control_fondo": "#2E1D47", "control_relleno": "#8A5BD6", "control_activo": "#F5EDFF",
    "control_detalle": "#D81B84", "texto_titulo": "#FFD6EE", "texto_filas": "#F3ECFF", "texto_valores": "#FFB8DE",
    "texto_detalle": "#E46BB4",
}
OWN_TEXTS = {"cabecera": "Mod Menu", "direccion": "Mod Menu", "pie": "Support: LenonART", "version": "",
             "aviso_carga": "~BLIP_EMOJI_FIRE~ ~b~Mod Menu~b~ loaded~n~Open it with {botones}~n~"
                            "~COLOR_GREY~Support: LenonART"}
OWN_TEXTS_ES = {"cabecera": "Mod Menu", "direccion": "Mod Menu", "pie": "Soporte: LenonART", "version": "",
                "aviso_carga": "~BLIP_EMOJI_FIRE~ ~b~Mod Menu~b~ cargado~n~Ábrelo con {botones}~n~"
                               "~COLOR_GREY~Soporte: LenonART"}
OWN_OPEN = ["R3", "DERECHA"]

# The menu fills these in from the game, so a starting value would be lost or forced on the save.
GAME_VALUES = {"g_relLvl", "g_relVal", "g_stTemp", "g_stAttr", "g_tmH", "g_tmM", "g_vDirt", "g_wFlood", "g_moneyAmt",
               "g_wStars"}
# Plain distances.  Every other slider may index a table, so its range can only be made smaller.
FREE_RANGE = {"g_tpFwd": 5000, "g_tpMin": 5000, "g_espDist": 5000}

MAX_LABEL, MAX_ROWS, MAX_HEADINGS = 60, 64, 48


class EditError(Exception):
    pass


def fail(message):
    raise EditError(message)


class Menu:
    """The menu ELF, addressed the way it ends up in memory."""

    def __init__(self, data):
        self.data = bytearray(data)
        (self.phoff, self.shoff), self.phnum = struct.unpack_from("<QQ", data, 32), struct.unpack_from("<H", data, 56)[0]
        self.shnum = struct.unpack_from("<H", data, 60)[0]
        self.segments = [struct.unpack_from("<IIQQQQQQ", data, self.phoff + 56 * i) for i in range(self.phnum)]
        self.sections = [struct.unpack_from("<IIQQQQIIQQ", data, self.shoff + 64 * i) for i in range(self.shnum)]
        self.relocs = {}  # address -> (target, position of the entry in the file)
        for section in self.sections:
            if section[1] != SHT_RELA:
                continue
            for at in range(section[4], section[4] + section[5], 24):
                where, info, addend = struct.unpack_from("<QQq", data, at)
                if info & 0xFFFFFFFF == R_RELATIVE:
                    self.relocs[where] = (addend, at)

    def symbols(self):
        table = self.sections[15]
        names = self.sections[table[6]][4]
        out = {}
        for at in range(table[4], table[4] + table[5], 24):
            name, _, _, _, value, size = struct.unpack_from("<IBBHQQ", self.data, at)
            if name and size:
                end = self.data.index(0, names + name)
                out[self.data[names + name:end].decode()] = (value, size)
        return out

    def offset(self, address):
        # Later segments win, as they are copied later.
        for segment in reversed(self.segments):
            if segment[0] == PT_LOAD and segment[3] <= address < segment[3] + segment[5]:
                return segment[2] + address - segment[3]
        return None

    def read(self, address, form):
        at = self.offset(address)
        return struct.unpack_from(form, self.data, at) if at is not None else (0,)

    def text(self, address):
        at = self.offset(address)
        return self.data[at:self.data.index(0, at)].decode("utf-8")

    def lea_target(self, site):
        at = self.offset(site)
        if self.data[at] not in (0x48, 0x4C) or self.data[at + 1] != 0x8D or self.data[at + 2] & 0xC7 != 0x05:
            fail(f"No hay un texto en {site:#x}: base_v0.2.elf no es el esperado.")
        return site + 7 + struct.unpack_from("<i", self.data, at + 3)[0]


def slug(text):
    plain = unicodedata.normalize("NFKD", text).encode("ascii", "ignore").decode().lower()
    return re.sub(r"[^a-z0-9]+", "_", plain).strip("_") or "fila"


class Row:
    """One factory row: its 64 bytes and the pointers inside them."""

    def __init__(self, menu, address, names_of):
        at = menu.offset(address)
        self.raw = bytes(menu.data[at:at + ROW])
        self.kind, self.page, self.action, self.flags = self.raw[:4]
        self.arg, = struct.unpack_from("<i", self.raw, 4)
        self.minimum, self.maximum, self.step = struct.unpack_from("<3i", self.raw, 24)
        self.icon, = struct.unpack_from("<I", self.raw, 56)
        self.pointers = {f: menu.relocs[address + f][0] for f in range(0, ROW, 8) if address + f in menu.relocs}
        self.label = menu.text(self.pointers[8])
        self.value = self.pointers.get(16)
        self.variable = names_of(self.value) if self.value else ""
        self.choices, self.initial = None, None
        if self.kind == CHOICE:
            self.choices = [menu.text(menu.relocs[self.pointers[40] + 8 * i][0]) for i in range(self.maximum + 1)]
        if self.kind in (TOGGLE, NUMBER, CHOICE) and self.variable not in GAME_VALUES:
            self.initial = menu.read(self.value, "<i")[0]


class LanguageRow:
    """The one row that is ours: English or Spanish."""

    kind, page, action, flags, arg, icon = CHOICE, 0, 0, 0, 0, 0
    minimum, maximum, step = 0, 1, 0
    raw = bytes([CHOICE]).ljust(24, b"\0") + struct.pack("<3i", 0, 1, 0) + bytes(ROW - 36)
    pointers = {16: LANGUAGE_START}
    label, value, variable = "Language", LANGUAGE_START, "language"
    choices, initial = LANGUAGES, 1


class EmotesRow:
    """The row that opens the Emotes section."""

    kind, page, action, flags, arg, icon = SUBMENU, EMOTES_PAGE, 0, 0, 0, 0
    minimum, maximum, step = 0, 0, 0
    raw = bytes([SUBMENU, EMOTES_PAGE]).ljust(ROW, b"\0")
    pointers = {}
    label, value, variable = "Emotes", None, ""
    choices, initial = None, None


class Spanish:
    """The dictionary of idioma_es.json."""

    def __init__(self):
        for path in (SPANISH, LANGUAGE_CODE):
            if not path.is_file():
                fail(f"Falta {path.name} junto a editar.py.")
        data = read_json(SPANISH)
        check_keys(data, {"avisos", "frases"}, SPANISH.name)
        self.messages, phrases = data.get("avisos"), data.get("frases")
        if not isinstance(self.messages, list) or len(self.messages) != len(MESSAGES):
            fail(f"{SPANISH.name}: 'avisos' tiene que tener {len(MESSAGES)} textos.")
        for text in self.messages:
            if not isinstance(text, str) or not 0 < len(text) <= 200:
                fail(f"{SPANISH.name}, 'avisos': cada aviso tiene que tener entre 1 y 200 caracteres.")
        if not isinstance(phrases, dict):
            fail(f"{SPANISH.name}: falta el bloque 'frases'.")
        self.phrases = {(None, "Language"): "Idioma"}  # (page or None, English) -> Spanish
        for name, text in phrases.items():
            page, scoped, english = name.partition(SCOPED)
            key = (int(page), english) if scoped and page.isdigit() else (None, name)
            self.phrases[key] = check_text(text, f"{SPANISH.name}, '{name}'")

    def find(self, page, english):
        return self.phrases.get((page, english), self.phrases.get((None, english), english))


def phrase_hash(page, english):
    """The same FNV-1a hash as codigo/idioma.c."""
    value = 0x811C9DC5
    for byte in (b"" if page is None else bytes([page + 1, 1])) + english.encode("utf-8"):
        value = (value ^ byte) * 0x01000193 & 0xFFFFFFFF
    return value


def game_hash(name):
    """The game's own hash of a name (Jenkins one-at-a-time)."""
    value = 0
    for byte in name.lower().encode("ascii"):
        value = (value + byte) * 1025 & 0xFFFFFFFF
        value ^= value >> 6
    value = value * 9 & 0xFFFFFFFF
    value ^= value >> 11
    return value * 32769 & 0xFFFFFFFF


def pack_texts(texts):
    """Byte pair compression: a byte that no text uses stands for the most common pair, again and again."""
    data = b"\0".join(text.encode("utf-8") for text in texts)
    pairs, depth = {}, {}
    used = set(data)
    for code in (c for c in range(1, 256) if c not in used):
        counts = collections.Counter(zip(data, data[1:]))
        best = next((pair for pair, count in counts.most_common(40) if count > 3 and 0 not in pair
                     and max(depth.get(c, 0) for c in pair) < 24), None)
        if not best:
            break
        pairs[code] = best
        depth[code] = 1 + max(depth.get(c, 0) for c in best)
        data = data.replace(bytes(best), bytes([code]))
    return pairs, data.split(b"\0")


class Factory:
    """Everything known about the untouched v0.2 menu."""

    def __init__(self):
        if not BASE.is_file():
            fail(f"Falta {BASE.name} junto a editar.py.")
        self.loader = BASE.read_bytes()
        if hashlib.sha256(self.loader).hexdigest() != BASE_SHA256:
            fail(f"{BASE.name} no es el LeonidaLoader v0.2 original (la suma SHA-256 no coincide).")
        self.menu = Menu(self.loader[MENU_OFFSET:MENU_OFFSET + MENU_SIZE])
        symbols = self.menu.symbols()
        ranges = sorted((start, start + size, name) for name, (start, size) in symbols.items())

        def name_of(address):
            return next((name for start, end, name in ranges if start <= address < end), "")

        self.pages_table = symbols["kPages"][0]
        icons = {}
        start, size = symbols["kRowBlip"]
        for at in range(start, start + size, 16):
            icons[self.menu.text(self.menu.relocs[at][0])] = self.menu.read(at + 8, "<I")[0]
        self.tables, self.rows, self.page_rows = {}, {}, {}
        for key, number, table, _ in PAGES:
            address = symbols[table][0]
            count, = self.menu.read(self.pages_table + 16 * number + 8, "<Q")
            if self.menu.relocs[self.pages_table + 16 * number][0] != address:
                fail(f"La página {number} no está donde se esperaba.")
            self.tables[key] = (address, count)
            self.page_rows[key] = []
            for i in range(count):
                row = Row(self.menu, address + ROW * i, name_of)
                # The menu finds some icons by the factory label.  Kept in the row, the icon survives a new label.
                if row.kind == SUBMENU and not row.icon:
                    row.icon = icons.get(row.label, 0)
                base = name = f"{key}.{slug(row.label)}"
                n = 2
                while name in self.rows:
                    name, n = f"{base}_{n}", n + 1
                self.rows[name] = row
                self.page_rows[key].append(name)
        self.rows[LANGUAGE_ROW] = LanguageRow()
        self.page_rows["principal"].insert(-1, LANGUAGE_ROW)  # before the hidden Debug row
        self.rows[EMOTES_ROW] = EmotesRow()

    def template(self):
        spanish = Spanish()
        pages = []
        targets = {number: key for key, number, _, _ in PAGES}
        for key, number, _, site in PAGES:
            rows = []
            for name in self.page_rows[key]:
                row = self.rows[name]
                entry = {"id": name, "nombre": row.label, "nombre_es": spanish.find(number, row.label),
                         "tipo": KINDS[row.kind]}
                if name == "principal.debug_menu":
                    entry["visible"] = False
                if row.kind == SUBMENU and row.page in targets:
                    entry["abre"] = targets[row.page]
                if row.initial is not None:
                    entry["inicial"] = (bool(row.initial) if row.kind == TOGGLE else
                                        row.choices[row.initial] if row.kind == CHOICE else row.initial)
                if row.kind == NUMBER:
                    entry.update(min=row.minimum, max=row.maximum, paso=row.step)
                if row.kind == CHOICE:
                    entry["valores"] = row.choices
                    entry["valores_es"] = [spanish.find(number, choice) for choice in row.choices]
                rows.append(entry)
            title = self.menu.text(self.menu.lea_target(site))
            pages.append({"pagina": key, "titulo": title, "titulo_es": spanish.find(number, title), "filas": rows})
        texts = {name: self.menu.text(self.menu.lea_target(site)) for name, site in TEXTS}
        return {"textos": texts, "textos_es": {name: spanish.find(None, text) for name, text in texts.items()},
                "abrir": OPEN_FACTORY, "diseno": dict(FACTORY_LOOK), "paginas": pages}

    def own_template(self):
        """The factory rows with our texts, look and buttons."""
        config = self.template()
        config.update(textos=OWN_TEXTS, textos_es=OWN_TEXTS_ES, abrir=OWN_OPEN)
        config["diseno"].update(OWN_LOOK)
        rows = config["paginas"][0]["filas"]
        at = next(i for i, row in enumerate(rows) if row["id"] == LANGUAGE_ROW)
        rows.insert(at, {"id": EMOTES_ROW, "nombre": "Emotes", "nombre_es": "Emotes", "tipo": KINDS[SUBMENU]})
        config = {**{k: v for k, v in config.items() if k != "paginas"}, "emotes": read_json(EMOTES),
                  "paginas": config["paginas"]}
        return config


def check_text(value, where, limit=MAX_LABEL):
    if not isinstance(value, str) or not value.strip():
        fail(f"{where}: el texto está vacío.")
    if len(value) > limit:
        fail(f"{where}: '{value}' tiene {len(value)} caracteres y el máximo es {limit}.")
    if any(c in "<>" or unicodedata.category(c) == "Cc" for c in value):
        fail(f"{where}: '{value}' no puede llevar <, > ni saltos de línea.")
    return value


def check_free_text(value, where, limit):
    """The texts around the rows may be left empty: a space draws nothing."""
    return " " if isinstance(value, str) and not value.strip() else check_text(value, where, limit)


def check_colour(value, where):
    if not isinstance(value, str) or not re.fullmatch(r"#[0-9A-Fa-f]{6}", value):
        fail(f"{where}: se esperaba un color como \"#D81B84\", no {value!r}.")
    return value.upper()


def check_int(value, where):
    if isinstance(value, bool) or not isinstance(value, int) or not -2**31 <= value < 2**31:
        fail(f"{where}: se esperaba un número entero, no {value!r}.")
    return value


def read_json(path):
    try:
        return json.loads(path.read_text(encoding="utf-8-sig"))
    except json.JSONDecodeError as error:
        fail(f"{path.name}, línea {error.lineno}: falta o sobra una coma, comilla o llave ({error.msg}).")


def check_keys(entry, allowed, where):
    if not isinstance(entry, dict):
        fail(f"{where}: se esperaba un bloque entre llaves.")
    for key in entry:
        if key not in allowed:
            fail(f"{where}: no conozco el campo '{key}'. Campos: {', '.join(sorted(allowed))}.")


class Builder:
    def __init__(self, factory):
        self.factory = factory
        self.menu = Menu(bytes(factory.menu.data))
        self.blob = bytearray()  # new memory at NEW_VADDR
        self.strings = {}
        self.pointers = {}  # address -> target, for new and rewritten places
        self.initial = {}  # variable address -> (value, row name)
        self.free_entries = []
        self.spanish = Spanish()
        self.moved = set()  # every byte of the look, so that no site is changed twice
        self.loading = {}  # language -> loading message, where it is not the usual one
        self.loader_text = LOADER_TEXT
        self.groups = []  # emotes: (title, [(hash, name)])
        self.shown = {}  # (page or None, English) -> Spanish, for every text of opciones.json

    def translated(self, page, english, original, entry, field, where, limit=MAX_LABEL):
        """Note the Spanish of one text.  Returns the English text to use in the menu.

        The Spanish comes from the field; without it, a factory text has its usual translation and any other text is
        used in both languages."""
        spanish = self.spanish.find(page, english) if english == original else english
        if field is not None:
            spanish = check_text(entry, f"{where}, '{field}'", limit)
        # The menu translates by the English text.  Two equal ones with different Spanish: a space tells them apart.
        while self.shown.setdefault((page, english), spanish) != spanish or (
                page is None and self.spanish.phrases.get((None, english), spanish) != spanish):
            english += " "
        return english

    def put(self, data, align=1):
        self.blob += bytes(-len(self.blob) % align)
        address = NEW_VADDR + len(self.blob)
        self.blob += data
        return address

    def string(self, text):
        if text not in self.strings:
            self.strings[text] = self.put(text.encode("utf-8") + b"\0")
        return self.strings[text]

    def set_text(self, site, text):
        if text != self.menu.text(self.menu.lea_target(site)):
            struct.pack_into("<i", self.menu.data, self.menu.offset(site) + 3, self.string(text) - site - 7)

    def change(self, site, old, new, room=0):
        """Replace the bytes `old`, which start in the first `room` bytes from the site."""
        at = self.menu.offset(site)
        start = self.factory.menu.data.find(old, at, at + room + len(old))
        if start < 0 or len(old) != len(new) or not self.moved.isdisjoint(range(start, start + len(old))):
            fail(f"base_v0.2.elf no tiene el valor esperado en {site:#x}.")
        self.moved.update(range(start, start + len(old)))
        self.menu.data[start:start + len(old)] = new

    def change_number(self, site, old, new, form, room=4):
        self.change(site, struct.pack(form, old), struct.pack(form, new), room)

    def reference(self, site, old, new):
        """Make one instruction read `new` instead of the constant `old`."""
        at = self.menu.offset(site)
        for length in range(7, 11):  # the displacement is always the end of these instructions
            if site + length + struct.unpack_from("<i", self.factory.menu.data, at + length - 4)[0] == old:
                self.change(site + length - 4, struct.pack("<i", old - site - length),
                            struct.pack("<i", new - site - length))
                return
        fail(f"base_v0.2.elf no lee {old:#x} en {site:#x}.")

    def number(self, value):
        key = ("number", float(value))
        if key not in self.strings:
            self.strings[key] = self.put(struct.pack("<d", value), 8)
        return self.strings[key]

    def constant_of(self, site):
        """Address and value of the constant an instruction reads."""
        at = self.factory.menu.offset(site)
        for length in (8, 9):
            address = site + length + struct.unpack_from("<i", self.factory.menu.data, at + length - 4)[0]
            if self.factory.menu.data[at] in (0xC5, 0xC4) and 0x39100 <= address < 0x39C00 and not address % 8:
                return address, self.factory.menu.read(address, "<d")[0]
        fail(f"base_v0.2.elf no tiene el código esperado en {site:#x}.")

    def look(self, given):
        """Colours, sizes and place of the panel.  What keeps its factory value is not touched."""
        check_keys(given, set(FACTORY_LOOK), "'diseno'")
        look = {**FACTORY_LOOK, **given}

        def option(name, values):
            if look[name] not in values:
                fail(f"'diseno', '{name}': tiene que ser {' o '.join(values)}.")
            return look[name]

        def between(name, low, high):
            if not low <= check_int(look[name], f"'diseno', '{name}'") <= high:
                fail(f"'diseno', '{name}': tiene que quedar entre {low} y {high}.")
            return look[name]

        def colour(name):
            return check_colour(look[name], f"'diseno', '{name}'")

        for name, (old, sites) in COLOURS.items():
            new = int(colour(name)[1:], 16)
            for site in sites if new != old else ():
                self.change_number(site, old, new, "<I")
        for name, (old, sites) in TEXT_COLOURS.items():
            if colour(name) != old:
                for site in sites:
                    if self.menu.text(self.menu.lea_target(site)) != old:
                        fail(f"base_v0.2.elf no tiene el color esperado en {site:#x}.")
                    self.set_text(site, colour(name))

        ends = look["degradado"]
        if not isinstance(ends, list) or len(ends) != 2:
            fail("'diseno', 'degradado': tienen que ser dos colores.")
        for text, (old, parts), cap in zip(ends, GRADIENT, GRADIENT_CAPS):
            new = int(check_colour(text, "'diseno', 'degradado'")[1:], 16)
            if new == old:
                continue
            self.change_number(cap, old, new, "<I")
            for part, shift in zip(parts, (16, 8, 0)):
                if self.factory.menu.read(part, "<d")[0] != old >> shift & 255:
                    fail("base_v0.2.elf no tiene el degradado esperado.")
                for site in GRADIENT_READS[part]:
                    self.reference(site, part, self.number(new >> shift & 255))
        for name, site in GRADIENT_ENDS.items():
            if between(name, 0, 100) != 100:
                self.reference(site, self.constant_of(site)[0], self.number(look[name] / 100))

        glow = int(colour("brillo")[1:], 16)
        if glow != GLOW_FACTORY:
            self.change_number(GLOW_COLOUR, GLOW_FACTORY, glow, "<d", 0)
        solid, blurred = between("opacidad", 10, 100), between("opacidad_desenfoque", 10, 100)
        if solid != 95:
            self.reference(OPACITY_SITE, self.constant_of(OPACITY_SITE)[0], self.number(solid / 100))
        if (solid, blurred) != (95, 40):
            self.reference(OPACITY_TABLE_SITE, OPACITY_TABLE,
                           self.put(struct.pack("<2d", blurred / 100, solid / 100), 8))

        radius = between("esquinas", 0, 60)
        if radius != CORNER:
            for site, old, times in CORNERS:
                address, value = self.constant_of(site)
                if value != old:
                    fail(f"base_v0.2.elf no tiene la esquina esperada en {site:#x}.")
                self.reference(site, address, self.number(old + times * (radius - CORNER)))
            self.change_number(CORNER_BLUR_SITE, 2 * CORNER, 2 * radius, "<d")

        for i, name in enumerate(FONT_FIELDS):
            struct.pack_into("<i", self.menu.data, self.menu.offset(FONT) + 4 * i, between(name, 0, FONTS - 1))
        if between("tamano_cabecera", 40, 110) != HEADER_SIZE:
            self.change_number(HEADER_SIZE_SITE, HEADER_SIZE, look["tamano_cabecera"], "<I")
        if option("titulo_pagina", ("izquierda", "centro")) == "izquierda":
            # The version, or the warning in its place, was on the left: it goes to the middle.
            for site, text in ((TITLE_ALIGN_SITE, "left"), (WARNING_ALIGN_SITE, "center")):
                self.set_text(site, text)
            for site, old, new in ((TITLE_X_SITE, PANEL_X, TEXT_X), (TITLE_W_SITE, PANEL_W, TEXT_W)):
                self.reference(site, old[1], new[1])
        if option("lado", ("izquierda", "derecha")) == "izquierda":
            self.move_left()

    def move_left(self):
        for table, by in ((MOVED, MOVE), (MOVED_NEGATIVE, -MOVE), (MOVED_PREVIEW, PREVIEW_MOVE)):
            for address, old in table.items():
                self.change_number(address, old, old + by, "<d", 0)
        for site, old in MOVED_DOUBLES:
            self.change_number(site, old, old + MOVE, "<d")
        for site, old in MOVED_INTEGERS:
            self.change_number(site, old, old + MOVE, "<I")
        for sites, by in ((MOVED_FLOATS, MOVE), (PREVIEW_FLOATS, PREVIEW_MOVE)):
            for site, old in sites:
                self.change_number(site, old / 3840, (old + by) / 3840, "<f", 7)
        self.change_number(PREVIEW_VECTOR, 2457 / 3840, (2457 + PREVIEW_MOVE) / 3840, "<f", 0)

    def open_with(self, names):
        if (not isinstance(names, list) or len(names) != 2 or names[0] == names[1]
                or any(not isinstance(name, str) or name not in BUTTONS for name in names)):
            fail(f"'abrir': tienen que ser dos botones distintos de esta lista: {', '.join(BUTTONS)}.")
        if ARROWS.issuperset(names):
            fail("'abrir': usa como mucho una flecha, porque las flechas mueven el menú.")
        if set(names) == set(OPEN_FACTORY):
            return OPEN_GLYPHS, OPEN_GLYPHS
        old = sum(BUTTONS[name][0] for name in OPEN_FACTORY)
        for site in OPEN_SITES:
            self.change_number(site, old, sum(BUTTONS[name][0] for name in names), "<I", 1)
        for site, length in OPEN_EXITS:
            self.change_number(site, OPEN_OLD - site - length, OPEN_NEW - site - length, "<i", 2)
        english, spanish = (" + ".join(BUTTONS[name][i] for name in names) for i in (1, 2))
        self.loader_text = f"open: {english}".encode()
        if len(self.loader_text) > len(LOADER_TEXT):
            fail("'abrir': esos dos botones no caben en el aviso del loader.")
        return english, spanish

    def emotes(self, groups):
        """Check the emotes and note their texts.  language() writes them into the piece."""
        if not isinstance(groups, list) or not 1 <= len(groups) <= MAX_GROUPS:
            fail(f"'emotes': tiene que ser una lista de 1 a {MAX_GROUPS} grupos.")
        self.groups = []
        self.stop_text = self.translated(None, EMOTE_STOP[0], None, EMOTE_STOP[1], "", "'emotes'")
        for page, group in enumerate(groups, EMOTES_PAGE + 1):
            where = f"'emotes', grupo {page - EMOTES_PAGE}"
            check_keys(group, {"titulo", "titulo_es", "filas"}, where)
            title = self.translated(None, check_text(group.get("titulo"), f"{where}, 'titulo'", 40), None,
                                    group.get("titulo_es"), "titulo_es" if "titulo_es" in group else None, where, 40)
            if not isinstance(group.get("filas"), list) or not 1 <= len(group["filas"]) < MAX_ROWS:
                fail(f"{where}: 'filas' tiene que tener entre 1 y {MAX_ROWS - 1} emotes.")
            rows = []
            for i, entry in enumerate(group["filas"], 1):
                here = f"{where}, fila {i}"
                check_keys(entry, {"nombre", "nombre_es", "escenario"}, here)
                name = entry.get("escenario")
                if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9_]{3,64}", name):
                    fail(f"{here}: 'escenario' tiene que ser un nombre como \"stand_dance_rock_high\".")
                label = self.translated(page, check_text(entry.get("nombre"), f"{here}, 'nombre'"), None,
                                        entry.get("nombre_es"), "nombre_es" if "nombre_es" in entry else None, here)
                rows.append((game_hash(name), label))
            self.groups.append((title, rows))
        for site, old, jump, entry in EMOTE_HOOKS:
            old, jump = bytes.fromhex(old), bytes.fromhex(jump)
            new = jump + struct.pack("<i", LANGUAGE_HOOK + 8 * entry - site - len(jump) - 4)
            self.change(site, old, new.ljust(len(old), b"\x90"))

    def set_initial(self, row, value, where):
        previous = self.initial.setdefault(row.value, (value, where))
        if previous[0] != value:
            fail(f"{where} y {previous[1]} comparten el mismo valor: ponles el mismo 'inicial'.")

    def row(self, entry, where, page):
        """Bytes and pointers of one finished row."""
        def spanish(field, english, original):
            return self.translated(page, english, original, entry.get(field), field if field in entry else None, where)

        if "id" not in entry:
            check_keys(entry, {"tipo", "nombre", "nombre_es", "visible"}, where)
            if entry.get("tipo") != "titulo":
                fail(f"{where}: falta el 'id'. Solo las filas de tipo 'titulo' se pueden inventar.")
            label = spanish("nombre_es", check_text(entry.get("nombre"), where), None)
            return HEADING, bytes([HEADING]) + bytes(ROW - 1), {8: self.string(label)}

        row = self.factory.rows.get(entry["id"])
        if not row:
            fail(f"{where}: no existe ninguna fila con id '{entry['id']}'.")
        where = f"{where} ({entry['id']})"
        allowed = {"id", "nombre", "nombre_es", "tipo", "visible"}
        if row.kind == SUBMENU:
            allowed.add("abre")
        if row.initial is not None:
            allowed.add("inicial")
        if row.kind == NUMBER:
            allowed |= {"min", "max", "paso"}
        if row.kind == CHOICE:
            allowed |= {"valores", "valores_es"}
        check_keys(entry, allowed, where)
        if entry.get("tipo", KINDS[row.kind]) != KINDS[row.kind]:
            fail(f"{where}: el tipo no se puede cambiar, es '{KINDS[row.kind]}'.")

        raw, pointers = bytearray(row.raw), dict(row.pointers)
        struct.pack_into("<I", raw, 56, row.icon)
        label = spanish("nombre_es", check_text(entry.get("nombre", row.label), where), row.label)
        if label != row.label or 8 not in pointers:
            pointers[8] = self.string(label)

        choices = row.choices
        if row.kind == CHOICE:
            for field in ("valores", "valores_es"):
                if field in entry and (not isinstance(entry[field], list) or len(entry[field]) != len(row.choices)):
                    fail(f"{where}: '{field}' tiene que seguir teniendo {len(row.choices)} textos.")
            choices = [check_text(c, where) for c in entry.get("valores", row.choices)]
            in_spanish = entry.get("valores_es")
            texts = [self.translated(page, choice, original, in_spanish[i] if in_spanish else None,
                                     "valores_es" if in_spanish else None, where)
                     for i, (choice, original) in enumerate(zip(choices, row.choices))]
            if texts != row.choices or 40 not in pointers:
                targets = [self.string(text) for text in texts]
                table = self.put(bytes(8 * len(targets)), 8)
                for i, target in enumerate(targets):
                    self.pointers[table + 8 * i] = target
                pointers[40] = table

        low, high = row.minimum, row.maximum
        if row.kind == NUMBER:
            low, high, step = (check_int(entry.get(k, d), f"{where}, '{k}'") for k, d in
                               (("min", row.minimum), ("max", row.maximum), ("paso", row.step)))
            top = max(FREE_RANGE.get(row.variable, 0), row.maximum)
            if not row.minimum <= low < high <= top:
                fail(f"{where}: 'min' y 'max' tienen que quedar entre {row.minimum} y {top}.")
            if not 1 <= step <= high - low:
                fail(f"{where}: 'paso' tiene que quedar entre 1 y {high - low}.")
            struct.pack_into("<3i", raw, 24, low, high, step)

        if row.initial is not None:
            value = entry.get("inicial", None)
            if value is None:
                value = min(max(row.initial, low), high) if row.kind == NUMBER else row.initial
            elif row.kind == TOGGLE:
                if not isinstance(value, bool):
                    fail(f"{where}: 'inicial' tiene que ser true o false.")
                value = int(value)
            elif row.kind == CHOICE:
                if value in choices:
                    value = choices.index(value)
                elif value in row.choices:  # the factory name of a renamed choice
                    value = row.choices.index(value)
                elif in_spanish and value in in_spanish:
                    value = in_spanish.index(value)
                else:
                    fail(f"{where}: 'inicial' tiene que ser uno de: {', '.join(choices)}.")
            else:
                value = check_int(value, f"{where}, 'inicial'")
                if not low <= value <= high:
                    fail(f"{where}: 'inicial' tiene que quedar entre {low} y {high}.")
            self.set_initial(row, value, where)
        return row.kind, bytes(raw), pointers

    def page(self, key, number, entries):
        address, room = self.factory.tables[key]
        rows = []
        for i, entry in enumerate(entries, 1):
            where = f"Página '{key}', fila {i}"
            if not isinstance(entry, dict):
                fail(f"{where}: se esperaba un bloque entre llaves.")
            visible = entry.get("visible", True)
            if not isinstance(visible, bool):
                fail(f"{where}: 'visible' tiene que ser true o false.")
            if not visible:
                # A hidden row still sets its starting value: that is how to leave something always on.
                if "id" in entry and "inicial" in entry:
                    self.row(entry, where, number)
                continue
            rows.append(self.row(entry, where, number))
        if not any(kind <= CHOICE for kind, _, _ in rows):
            fail(f"Página '{key}': deja al menos una fila que se pueda seleccionar.")
        if len(rows) > MAX_ROWS:
            fail(f"Página '{key}': {len(rows)} filas visibles, el máximo es {MAX_ROWS}.")
        self.headings += sum(kind == HEADING for kind, _, _ in rows)

        # The pointers of the factory table stop applying; their relocation entries are used again.
        for at in range(address, address + ROW * room, 8):
            if at in self.menu.relocs:
                self.free_entries.append(self.menu.relocs.pop(at)[1])
        data = b"".join(raw for _, raw, _ in rows)
        if len(rows) <= room:
            at = self.menu.offset(address)
            self.menu.data[at:at + ROW * room] = data.ljust(ROW * room, b"\0")
        else:
            address = self.put(data, 8)
        for i, (_, _, pointers) in enumerate(rows):
            for field, target in pointers.items():
                self.pointers[address + ROW * i + field] = target
        slot = self.factory.pages_table + 16 * number
        self.free_entries.append(self.menu.relocs.pop(slot)[1])
        self.pointers[slot] = address
        struct.pack_into("<Q", self.menu.data, self.menu.offset(slot) + 8, len(rows))
        if number == 0:
            struct.pack_into("<I", self.menu.data, self.menu.offset(MAIN_COUNT_SITE) + 1, len(rows))

    def build(self, config):
        check_keys(config, {"textos", "textos_es", "abrir", "diseno", "emotes", "paginas"}, "opciones.json")
        texts, texts_es = config.get("textos", {}), config.get("textos_es", {})
        for block, where in ((texts, "'textos'"), (texts_es, "'textos_es'")):
            check_keys(block, {name for name, _ in TEXTS} | {"aviso_carga"}, where)
        self.look(config.get("diseno", {}))
        self.buttons = self.open_with(config.get("abrir", OPEN_FACTORY))
        for i, (block, where) in enumerate(((texts, "'textos'"), (texts_es, "'textos_es'"))):
            if "aviso_carga" in block:
                self.loading[i] = check_text(block["aviso_carga"], f"{where}, 'aviso_carga'", 200)
        at = self.menu.offset(MAIN_COUNT_SITE)
        if self.menu.data[at:at + 6] != bytes([0xB8, 9, 0, 0, 0, 0xC3]):
            fail("base_v0.2.elf no tiene el código esperado.")
        for name, site in TEXTS:
            original = self.menu.text(self.menu.lea_target(site))
            text = check_free_text(texts.get(name, original), f"'textos', '{name}'", 40)
            spanish = check_free_text(texts_es.get(name, text), f"'textos_es', '{name}'", 40)
            if not text.strip() and not spanish.strip():
                self.set_text(site, " ")
            elif not text.strip() or not spanish.strip():
                fail(f"'{name}': déjalo vacío en los dos idiomas o en ninguno.")
            else:
                self.set_text(site, self.translated(None, text, original, spanish, name if name in texts_es else None,
                                                    "'textos_es'", 40))

        if config.get("emotes"):
            self.emotes(config["emotes"])
        self.headings = 0
        known = {key: (number, site) for key, number, _, site in PAGES}
        done = set()
        if not isinstance(config.get("paginas"), list):
            fail("opciones.json: falta la lista 'paginas'.")
        for page in config["paginas"]:
            check_keys(page, {"pagina", "titulo", "titulo_es", "filas"}, "'paginas'")
            key = page.get("pagina")
            if key not in known:
                fail(f"No existe la página '{key}'. Páginas: {', '.join(known)}.")
            if key in done:
                fail(f"La página '{key}' está dos veces.")
            done.add(key)
            number, site = known[key]
            original, where = self.menu.text(self.menu.lea_target(site)), f"Página '{key}'"
            title = check_text(page.get("titulo", original), f"{where}, 'titulo'", 40)
            self.set_text(site, self.translated(number, title, original, page.get("titulo_es"), "titulo_es" if
                                                "titulo_es" in page else None, where, 40))
            rows = page.get("filas")
            if not isinstance(rows, list):
                fail(f"{where}: falta la lista 'filas'.")
            if number == 0 and not any(isinstance(row, dict) and row.get("id") == LANGUAGE_ROW for row in rows):
                rows = rows + [{"id": LANGUAGE_ROW}]  # an opciones.json from before there were two languages
            has_row = any(isinstance(row, dict) and row.get("id") == EMOTES_ROW for row in rows)
            if self.groups and number == 0 and not has_row:
                rows = rows + [{"id": EMOTES_ROW}]
            elif has_row and not self.groups:
                fail(f"{where}: la fila '{EMOTES_ROW}' necesita el bloque 'emotes'.")
            self.page(key, number, rows)
        if self.headings > MAX_HEADINGS:
            fail(f"Hay {self.headings} filas de tipo 'titulo' entre todas las páginas y el máximo es {MAX_HEADINGS}.")
        return self.link()

    def language(self):
        """The language piece as it goes to LANGUAGE_START, and the code that jumps to it."""
        start = self.initial.pop(LANGUAGE_START, (1, ""))[0]
        entries = dict(self.spanish.phrases)
        entries.update((key, text) for key, text in self.shown.items() if self.spanish.find(*key) != text)
        by_hash = {}
        for key, text in entries.items():
            other = by_hash.setdefault(phrase_hash(*key), (key, text))
            if other[0] != key:
                fail(f"'{key[1]}' y '{other[0][1]}' chocan en la tabla de traducciones: cambia una letra.")

        english = [self.menu.text(self.menu.lea_target(site)) for site in MESSAGES]
        spanish = list(self.spanish.messages)
        english[0] = self.loading.get(0, english[0].replace(OPEN_GLYPHS, "{botones}"))
        spanish[0] = self.loading.get(1, spanish[0] if 0 not in self.loading else english[0])
        english[0], spanish[0] = (text.replace("{botones}", names) for text, names in
                                  zip((english[0], spanish[0]), self.buttons))
        # A gap between hashes takes three bytes.  Groups are full and gaps fit thanks to a few empty entries.
        order = []
        for value in sorted(by_hash):
            while order and value - order[-1] > 0xFFFFFF:
                order.append(order[-1] + 0xFFFFFF)
            order.append(value)
        while len(order) % GROUP:
            order.append(order[-1])
        pairs, packed = pack_texts([by_hash[h][1] if h in by_hash else "" for h in order] + english + spanish)
        places, stream = [], bytearray()
        for data in packed:
            places.append(len(stream))
            stream += data + b"\0"
        if len(stream) > 0xFFFF:
            fail("No cabe tanto texto traducido: acorta las traducciones.")

        blob = bytearray(LANGUAGE_CODE.read_bytes())

        def add(data, align=4):
            blob.extend(bytes(-len(blob) % align))
            blob.extend(data)
            return len(blob) - len(data)

        groups = len(order) // GROUP
        hashes = add(struct.pack(f"<{groups}I", *order[::GROUP]))
        gaps = add(b"".join((order[i] - order[i - 1]).to_bytes(3, "little") for i in range(len(order)) if i % GROUP))
        table = add(b"".join(struct.pack("<H", place) for place in places[:len(order)][::GROUP]))
        pair_table = add(b"".join(bytes(pairs.get(code, (0, 0))) for code in range(256)))
        stream_at = add(stream)
        messages = []
        for i, (site, *both) in enumerate(zip(MESSAGES, english, spanish), len(order)):
            room = max(len(text.encode("utf-8")) for text in both) + 1
            at = add(both[start].encode("utf-8").ljust(room, b"\0"))
            messages += [at, stream_at + places[i], stream_at + places[i + len(MESSAGES)]]
            struct.pack_into("<i", self.menu.data, self.menu.offset(site) + 3, LANGUAGE_START + at - site - 7)
        message_table = add(struct.pack(f"<{len(messages)}I", *messages))
        struct.pack_into("<10I", blob, 0, start, start, groups, hashes, gaps, table, pair_table, stream_at,
                         len(MESSAGES), message_table)
        if self.groups:
            names = {}

            def name_at(text):
                if text not in names:
                    names[text] = add(text.encode("utf-8") + b"\0", 1)
                return names[text]

            # The first page is the list of groups and has no emotes of its own.
            pages, emotes = [struct.pack("<IHH", name_at(EmotesRow.label), 0, 0)], []
            for title, rows in self.groups:
                pages.append(struct.pack("<IHH", name_at(title), len(emotes), len(rows)))
                emotes += [struct.pack("<II", value, name_at(label)) for value, label in rows]
            stop = name_at(self.stop_text)
            page_table, emote_table = add(b"".join(pages)), add(b"".join(emotes))
            struct.pack_into("<4I", blob, 40, len(pages), page_table, emote_table, stop)
        if len(blob) > LANGUAGE_END - LANGUAGE_START:
            fail("No cabe tanto texto traducido: acorta las traducciones.")

        at = self.menu.offset(HTML_SITE)
        if self.menu.data[at:at + len(HTML_CODE)] != HTML_CODE:
            fail("base_v0.2.elf no tiene el código esperado.")
        jump = b"\xE9" + struct.pack("<i", LANGUAGE_HOOK - HTML_SITE - 5)
        self.menu.data[at:at + len(HTML_CODE)] = jump.ljust(len(HTML_CODE), b"\x90")
        return bytes(blob)

    def link(self):
        language = self.language()
        data = self.menu.data
        # Starting values: in .data they are in the file; in .bss each one becomes a small segment of its own.
        patches = []
        for address, (value, _) in sorted(self.initial.items()):
            at = self.factory.menu.offset(address)
            if at is not None:
                struct.pack_into("<i", data, at, value)
            elif value:
                patches.append((address, value))

        entries = [struct.pack("<QQq", where, R_RELATIVE, target) for where, target in sorted(self.pointers.items())]
        for at in self.free_entries:
            data[at:at + 24] = entries.pop() if entries else struct.pack("<QQq", 0, R_NONE, 0)

        if len(self.blob) > NEW_VADDR_END - NEW_VADDR:
            fail("No cabe tanto texto nuevo: acorta nombres o quita filas repetidas.")
        free = bytearray()

        def place(chunk, align):
            free.extend(bytes(-(FREE_START + len(free)) % align))
            at = FREE_START + len(free)
            free.extend(chunk)
            return at

        segments = list(self.menu.segments)

        def load(at, address, size):
            segments.append((PT_LOAD, 6, at, address, address, size, size, 16))

        done = 0
        for start, end in FILE_GAPS:
            chunk = language[done:done + end - start]
            data[start:start + len(chunk)] = chunk
            load(start, LANGUAGE_START + done, len(chunk))
            done += len(chunk)
        load(place(language[done:], 16), LANGUAGE_START + done, len(language) - done)
        if self.blob:
            load(place(self.blob, 16), NEW_VADDR, len(self.blob))
        if patches:
            values = place(b"".join(struct.pack("<i", value) for _, value in patches), 4)
            for i, (address, _) in enumerate(patches):
                segments.append((PT_LOAD, 6, values + 4 * i, address, address, 4, 4, 4))
        extra = place(b"".join(entries), 8)
        table = place(b"".join(struct.pack("<IIQQQQQQ", *segment) for segment in segments), 8)
        if len(free) > FREE_END - FREE_START:
            fail(f"No cabe: sobran {len(free) - (FREE_END - FREE_START)} bytes. Acorta nombres o quita filas repetidas.")
        data[FREE_START:FREE_END] = free.ljust(FREE_END - FREE_START, b"\0")

        struct.pack_into("<Q", data, 32, table)
        struct.pack_into("<H", data, 56, len(segments))
        struct.pack_into("<H", data, 62, 0)  # no section names any more
        for index in DEAD_SECTIONS + (SPARE_SECTION,):
            struct.pack_into("<IIQQQQIIQQ", data, self.menu.shoff + 64 * index, *(0,) * 10)
        if entries:
            struct.pack_into("<IIQQQQIIQQ", data, self.menu.shoff + 64 * SPARE_SECTION, 0, SHT_RELA, 0, 0, extra,
                             24 * len(entries), 0, 0, 8, 24)
        loader = bytearray(self.factory.loader)
        loader[MENU_OFFSET:MENU_OFFSET + MENU_SIZE] = data
        if loader[LOADER_TEXT_AT:LOADER_TEXT_AT + len(LOADER_TEXT) + 1] != LOADER_TEXT + b"\0":
            fail("base_v0.2.elf no tiene el aviso esperado.")
        old_log = b"/data/leonida_loader.log\0"  # the loader's only file: a log, not a folder
        at = loader.find(old_log)
        if at < 0 or loader.count(old_log) != 1:
            fail("base_v0.2.elf no tiene el archivo de registro esperado.")
        loader[at:at + len(old_log)] = LOG_PATH.ljust(len(old_log), b"\0")
        loader[LOADER_TEXT_AT:LOADER_TEXT_AT + len(LOADER_TEXT)] = self.loader_text.ljust(len(LOADER_TEXT), b"\0")
        return bytes(loader), len(free), FREE_END - FREE_START


def show(path):
    """Print the rows of a finished file, read the way the loader and the menu do."""
    loader = Path(path).read_bytes()
    if len(loader) != len(BASE.read_bytes()):
        fail(f"{path} no lo ha creado este editor.")
    menu = Menu(loader[MENU_OFFSET:MENU_OFFSET + MENU_SIZE])
    pages_table = Factory().pages_table
    for key, number, _, site in PAGES:
        slot = pages_table + 16 * number
        count, = menu.read(slot + 8, "<Q") if number else menu.read(MAIN_COUNT_SITE + 1, "<I")
        print(f"\n[{key}] {menu.text(menu.lea_target(site))}")
        for i in range(count):
            row = menu.relocs[slot][0] + ROW * i
            kind, = menu.read(row, "<B")
            line = f"  {menu.text(menu.relocs[row + 8][0])}"
            if kind == HEADING:
                line = f"  -- {line.strip()} --"
            elif kind in (TOGGLE, NUMBER, CHOICE):
                value, = menu.read(menu.relocs[row + 16][0], "<i")
                if kind == TOGGLE:
                    value = "sí" if value else "no"
                elif kind == CHOICE and value >= 0:
                    value = menu.text(menu.relocs[menu.relocs[row + 40][0] + 8 * value][0])
                line += f" = {value}"
            print(line)


def main():
    parser = argparse.ArgumentParser(description="Editor de opciones del menú Leonida v0.2 beta.")
    parser.add_argument("opciones", nargs="?", default=str(HERE / "opciones.json"))
    parser.add_argument("-o", "--salida", default=str(HERE / "LeonidaEditado.elf"))
    parser.add_argument("--plantilla", action="store_true", help="crea opciones.json como venía")
    parser.add_argument("--ver", metavar="ELF", help="muestra las filas de un .elf creado por el editor")
    args = parser.parse_args()
    if args.ver:
        show(args.ver)
        return
    path = Path(args.opciones)
    if args.plantilla:
        if path.exists():
            fail(f"{path.name} ya existe. Cámbiale el nombre antes, para no perder tus cambios.")
        text = json.dumps(Factory().own_template(), ensure_ascii=False, indent=2)
        # One row per line, so that rows are easy to move.
        text = re.sub(r"\{\s+(\"id\"[^{}]*?)\s+\}", lambda m: "{" + re.sub(r"\s*\n\s*", " ", m[1]) + "}", text)
        text = re.sub(r"\[\s+(\"[^\"]*\"),\s+(\"[^\"]*\")\s+\]", r"[\1, \2]", text)
        text = re.sub(r"\{\s+(\"nombre\"[^{}]*?)\s+\}", lambda m: "{" + re.sub(r"\s*\n\s*", " ", m[1]) + "}", text)
        path.write_text(text + "\n", encoding="utf-8")
        print(f"Creado {path}")
        return
    if Path(args.salida).resolve() == BASE:
        fail("La salida no puede ser base_v0.2.elf.")
    try:
        config = read_json(path)
    except FileNotFoundError:
        fail(f"No encuentro {path}. Créalo con: python3 editar.py --plantilla")
    data, used, room = Builder(Factory()).build(config)
    Path(args.salida).write_bytes(data)
    print(f"Creado {args.salida} ({len(data):,} bytes). Espacio usado: {used:,} de {room:,} bytes.")


if __name__ == "__main__":
    try:
        main()
    except (EditError, OSError) as error:
        sys.exit(f"Error: {error}")
