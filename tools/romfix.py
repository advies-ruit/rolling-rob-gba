#!/usr/bin/env python3
"""Fills in the GBA header's complement check (byte 0xBD) and pads the ROM
to a multiple of 256 bytes.  romfix.py ROM"""
import sys

p = sys.argv[1]
b = bytearray(open(p, 'rb').read())
c = 0
for i in range(0xA0, 0xBD):
    c = (c - b[i]) & 0xFF
b[0xBD] = (c - 0x19) & 0xFF
b += bytes(-len(b) % 256)
open(p, 'wb').write(b)
