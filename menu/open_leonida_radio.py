"""Prepares extra/menu.elf from OpenLeonidaMenu-v0.4.0.elf. Three small changes:
 1. Its loader no longer gives up when the sound slot already leads to Miami YTRadio (it keeps that value and calls it first,
    so both sound). The launcher looks at the slot before sending the menu and accepts only the game's own routine or
    YTRadio's (src/player/game.c, game_sound_slot).
 2. Spanish always: the ELF carries its Spanish texts, but writes them over the English ones only when
    /data/openleonida/es.txt can be opened. Now it does so without the file too.
 3. The menu starts on the left of the screen (its own "anchor" setting: 0 right, 1 centre, 2 left): the generator's menu
    has the right side.
usage: open_leonida_radio.py in.elf out.elf"""
import struct
import sys
CHANGES = [  # (file offset, bytes around it that must be there, offset of the change in them, new bytes)
    (0x58ACA, "84c0" "0f84cd040000", 2, "660f1f440000"),        # installHooks: test al,al / je <give up>, after the sound slot's check
    (0x8944A, "4885c0" "742f" "4889c7", 4, "09"),               # fopen gave nothing: past the fclose, not past the texts
]
IMAGE = 0x102A40 - 0x88000 + 0x8C000    # the menu's own image (ol::image::bytes) in the file
STYLE = IMAGE + 0x5EE40                 # its first style: header 190, row 56, corners 15, anchor 0
CHANGES.append((STYLE, struct.pack("<4i", 190, 56, 15, 0).hex(), 12, "02000000"))
d = bytearray(open(sys.argv[1], "rb").read())
for at, there, k, new in CHANGES:
    there, new = bytes.fromhex(there), bytes.fromhex(new)
    if d[at:at + len(there)] != there:
        sys.exit("not the OpenLeonidaMenu 0.4.0 this was made for (0x%x): nothing written" % at)
    d[at + k:at + k + len(new)] = new
open(sys.argv[2], "wb").write(d)
