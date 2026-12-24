#!/usr/bin/env python3
# Fails when the code for the 68060 (mad/dsp060.h) has a 64-bit MULS.L, MULU.L,
# DIVS.L or DIVU.L. Looks at the bytes at every even offset, as a disassembler gets
# lost in the tables.
import sys

bad = []
for f in sys.argv[1:]:
    b = open(f, 'rb').read()
    bad += ['%s: 64-bit MUL/DIV.L at offset %#x' % (f, o) for o in range(0, len(b) - 3, 2)
            if b[o] == 0x4C and b[o + 1] < 0x80 and (b[o + 2] << 8 | b[o + 3]) & 0x87F8 == 0x0400]
sys.exit('\n'.join(bad) or 0)
