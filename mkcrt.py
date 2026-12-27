#!/usr/bin/env python3
# Copyright (c) 2026 Gennaro Tortone
# SPDX-License-Identifier: MIT

"""Build a Magic Desk CRT (type 19) that copies a PRG to RAM and runs it.

usage: mkcrt.py cartboot.bin launcher.prg mll64.crt
"""
import struct
import sys

BANK = 0x2000
PAGES_OFFSET = 9        # "pages" and "end" in cartboot.s


def main():
    boot = bytearray(open(sys.argv[1], "rb").read())
    prg = open(sys.argv[2], "rb").read()

    load, = struct.unpack_from("<H", prg)
    data = prg[2:]
    if load != 0x0801:
        sys.exit("the PRG must load at $0801")
    if load + len(data) > 0x8000:
        sys.exit("the PRG is too big: it would end under the cartridge ROM")

    struct.pack_into("<BH", boot, PAGES_OFFSET, (len(data) + 255) // 256, load + len(data))

    banks = [bytes(boot)] + [data[i:i + BANK] for i in range(0, len(data), BANK)]
    # A power of two, as the real boards
    while len(banks) & (len(banks) - 1):
        banks.append(b"")

    with open(sys.argv[3], "wb") as f:
        f.write(b"C64 CARTRIDGE   ")
        f.write(struct.pack(">IHHBB6x", 0x40, 0x0100, 19, 0, 1))
        f.write(b"MEATLOAF LAUNCHER".ljust(32, b"\0"))
        for number, bank in enumerate(banks):
            f.write(b"CHIP" + struct.pack(">IHHHH", BANK + 16, 0, number, 0x8000, BANK))
            f.write(bank.ljust(BANK, b"\xff"))
    print("%s: %d banks" % (sys.argv[3], len(banks)))


main()
