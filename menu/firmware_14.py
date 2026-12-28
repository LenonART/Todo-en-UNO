#!/usr/bin/env python3
"""Lets prebuilt ps5-payload-sdk payloads start on firmware 14.00 to 14.42.

The SDK's start code picks the kernel's addresses by firmware and ends the payload, without a word, on one it does not
know. All of 14.00-14.42 share one set (crt/kernel.c of the SDK). Two shapes are handled, in every ELF inside the file:
  a) knows 14.22: the three comparisons 14.10/14.20/14.22 become one, "below 14.43";
  b) knows 13.60 only: its last comparison goes on to a new block with the 14.xx set, in the padding after .text.
Nothing changes for the firmwares the payload already knew.

usage: firmware_14.py in.elf out.elf
"""
import re
import struct
import sys

LAST = 0x14430000
SET14 = (-0x0CE0000, 0x28D9EA0, 0x0DA4064, 0x315B510)   # text base, allproc, security flags, rootvnode
BUS14 = 0x20A8878


def rel(at_end, to):
    return struct.pack('<i', to - at_end)


def shape_a(d):
    """cmp ebx,14.10; je X; cmp ebx,14.20; je X; cmp ebx,14.22; je X; jmp default"""
    pat = re.compile(b''.join(b'\\x81\\xfb' + re.escape(struct.pack('<I', v)) + b'\\x0f\\x84(....)'
                              for v in (0x14100000, 0x14200000, 0x14220000)), re.S)
    n = 0
    for m in list(pat.finditer(d)):
        o = m.start()
        to = {o + 12 * (i + 1) + struct.unpack('<i', m.group(i + 1))[0] for i in range(3)}
        if len(to) != 1 or d[m.end()] != 0xE9:
            raise SystemExit(f'{o:#x}: not the expected switch')
        new = b'\x81\xfb' + struct.pack('<I', LAST) + b'\x0f\x8c' + rel(o + 12, to.pop())
        d[o:m.end()] = new + b'\x90' * (m.end() - o - len(new))
        n += 1
    return n


def shape_b(d):
    pat = re.compile(rb'\x41\x81\xfe\x00\x00\x60\x13\x0f\x85(....)\x48\x8b\x03'
                     rb'\x48\x8d\x88\x00\x00\x34\xff\x48\x8d\x15(....)\x48\x89\x0a'
                     rb'\x48\x8d\x88....\x48\x8d\x15(....)\x48\x89\x0a'
                     rb'\x48\x8d\x88....\x48\x8d\x15(....)\x48\x89\x0a'
                     rb'\x48\x8d\x88....\x48\x8d\x15(....)\x48\x89\x0a'
                     rb'\x48\x05....\xe9(....)', re.S)
    n = 0
    for m in list(pat.finditer(d)):
        elf = d.rfind(b'\x7fELF\x02\x01\x01', 0, m.start())
        ph = elf + struct.unpack_from('<Q', d, elf + 0x20)[0]
        typ, flg, off, va, _, fsz, msz, _ = struct.unpack_from('<IIQQQQQQ', d, ph)
        nxt_off, nxt_va = struct.unpack_from('<QQ', d, ph + 56 + 8)
        if typ != 1 or not flg & 1 or fsz != msz or not elf + off <= m.start() < elf + off + fsz:
            raise SystemExit('not the expected code segment')
        v = lambda o: o - elf - off + va                       # file offset -> address
        tgt = lambda g: v(m.end(g)) + struct.unpack('<i', m.group(g))[0]
        cave = (va + fsz + 15) & ~15
        at = elf + off + cave - va
        c = bytearray()
        def put(b): c.extend(b)
        put(b'\x41\x81\xfe' + struct.pack('<I', 0x14000000)); put(b'\x0f\x8c' + rel(cave + len(c) + 6, tgt(1)))
        put(b'\x41\x81\xfe' + struct.pack('<I', LAST));       put(b'\x0f\x8d' + rel(cave + len(c) + 6, tgt(1)))
        put(b'\x48\x8b\x03')
        for g, add in zip((2, 3, 4, 5), SET14):
            put(b'\x48\x8d\x88' + struct.pack('<i', add))
            put(b'\x48\x8d\x15' + rel(cave + len(c) + 7, tgt(g)))
            put(b'\x48\x89\x0a')
        put(b'\x48\x05' + struct.pack('<i', BUS14))
        put(b'\xe9' + rel(cave + len(c) + 5, tgt(6)))
        if at + len(c) > elf + nxt_off or cave + len(c) > nxt_va or any(d[at:at + len(c)]):
            raise SystemExit('no room after .text')
        d[at:at + len(c)] = c
        size = cave + len(c) - va
        struct.pack_into('<QQ', d, ph + 32, size, size)
        d[m.start(1):m.end(1)] = rel(v(m.end(1)), cave)
        n += 1
    return n


def main():
    src, dst = sys.argv[1:3]
    d = bytearray(open(src, 'rb').read())
    size = len(d)
    a, b = shape_a(d), shape_b(d)
    if not a + b or len(d) != size:
        raise SystemExit('nothing to change')
    open(dst, 'wb').write(d)
    print(f'{dst}: {a} switches widened, {b} given the 14.xx set')


if __name__ == '__main__':
    main()
