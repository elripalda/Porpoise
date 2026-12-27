#!/usr/bin/env python3
"""A PowerPC ELF as a GameCube .dol: make-dol.py in.elf out.dol"""
import struct, sys
e = open(sys.argv[1], "rb").read()
at, = struct.unpack_from(">I", e, 28)
count, = struct.unpack_from(">H", e, 44)
head, body, k = bytearray(256), b"", 0
for i in range(count):
    s = struct.unpack_from(">8I", e, at + 32 * i)
    if s[0] != 1 or not s[4]:
        continue
    data = e[s[1]:s[1] + s[4]]
    data += b"\0" * (-len(data) % 32)
    for where, v in ((0, 256 + len(body)), (0x48, s[2]), (0x90, len(data))):
        struct.pack_into(">I", head, where + k * 4, v)
    k += 1
    body += data
struct.pack_into(">I", head, 0xE0, struct.unpack_from(">I", e, 24)[0])
open(sys.argv[2], "wb").write(head + body)
