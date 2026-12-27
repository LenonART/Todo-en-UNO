#!/usr/bin/env python3
"""callar.py - LenonART, 2026-12-27 (Todo en UNO v9). Silences the on-screen messages of the payloads bundled in an ELF.
Every ELF inside the file (and inside those) that imports sceKernelSendNotificationRequest gets its jumps to it replaced
by "return 0". Their log files are written as before. usage: callar.py in.elf out.elf"""
import struct, sys

NAME = b"sceKernelSendNotificationRequest"

def one(d, base):
    """patch the ELF that starts at base; the number of jumps changed"""
    if d[base + 4:base + 6] != b"\x02\x01" or struct.unpack_from("<H", d, base + 18)[0] != 62:
        return 0
    shoff = struct.unpack_from("<Q", d, base + 0x28)[0]
    size, n = struct.unpack_from("<HH", d, base + 0x3A)
    if size != 64 or not n or base + shoff + 64 * n > len(d):
        return 0
    s = [struct.unpack_from("<IIQQQQIIQQ", d, base + shoff + 64 * i) for i in range(n)]
    got = set()
    for h in s:
        if h[1] != 4 or h[6] >= n:            # SHT_RELA with its symbol table
            continue
        sym = s[h[6]]
        if sym[6] >= n or not sym[9]:
            continue
        strs = base + s[sym[6]][4]
        for o in range(base + h[4], base + h[4] + h[5], 24):
            at, info, _ = struct.unpack_from("<QQq", d, o)
            if info & 0xFFFFFFFF not in (6, 7) or not info >> 32:
                continue
            name = strs + struct.unpack_from("<I", d, base + sym[4] + sym[9] * (info >> 32))[0]
            if d[name:name + len(NAME) + 1] == NAME + b"\0":
                got.add(at)
    done = 0
    for h in s:
        if not got or h[1] != 1 or not h[2] & 4:   # code
            continue
        a, b = base + h[4], base + h[4] + h[5]
        i = a
        while True:
            i = d.find(b"\xff", i, b - 5)
            if i < 0:
                break
            if d[i + 1] in (0x25, 0x15) and h[3] + (i - a) + 6 + struct.unpack_from("<i", d, i + 2)[0] in got:
                d[i:i + 6] = b"\x31\xc0\xc3\xcc\xcc\xcc" if d[i + 1] == 0x25 else b"\x31\xc0\x90\x90\x90\x90"
                done += 1
            i += 1
    return done

def main():
    d = bytearray(open(sys.argv[1], "rb").read())
    at, total = d.find(b"\x7fELF"), 0
    while at >= 0:
        k = one(d, at)
        if k:
            print(f"  ELF at {at:#x}: {k} call(s) silenced")
        total += k
        at = d.find(b"\x7fELF", at + 4)
    open(sys.argv[2], "wb").write(d)
    print(f"{sys.argv[1]}: {total} in all")

if __name__ == "__main__":
    main()
