#!/usr/bin/env python3
"""
Checks a built mpega.library: SwapCall() in src/library_init.c has to remove its 12
bytes of arguments before the second StackSwap(). gcc may do that later, and then the
stack pointer of the caller is wrong (see -fno-defer-pop in the Makefile).

    check_swap_cleanup.py <library>...
"""
import sys

# jsr a6@(-732), StackSwap()
SWAP = bytes.fromhex("4eaefd24")

# the two ways to remove the arguments
POPS = {
    "lea sp@(12),sp": bytes.fromhex("4fef000c"),   # gcc 6 and 16
    "adda.w #12,sp":  bytes.fromhex("defc000c"),   # gcc 2.95 (the 2004 build)
}


def find_all(haystack, needle):
    out, i = [], haystack.find(needle)
    while i != -1:
        out.append(i)
        i = haystack.find(needle, i + 1)
    return out


def check(path):
    try:
        data = open(path, "rb").read()
    except OSError as e:
        print(f"  {path}: cannot read ({e})")
        return 1

    swaps = find_all(data, SWAP)
    counts = "  ".join(f"{n}={len(find_all(data, op))}" for n, op in POPS.items())
    print(f"  {path}")
    print(f"    {len(data)} bytes, {len(swaps)} StackSwap calls, {counts}")

    if len(swaps) not in (2, 6):
        print("    not mpega.library for the 68k? It has 2 of them, up to 3.1 it had 6")
        return 1

    bad = 0
    for n in range(0, len(swaps), 2):
        a, b = swaps[n], swaps[n + 1]
        window = data[a + 4:b]
        hit = [name for name, op in POPS.items() if op in window]
        if hit:
            print(f"    pair {n // 2 + 1} at {a}: ok, {hit[0]}")
        else:
            print(f"    pair {n // 2 + 1} at {a}: arguments not removed before the second swap")
            bad += 1
    return bad


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    bad = sum(check(p) for p in argv[1:])
    print("FAIL" if bad else "PASS")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
