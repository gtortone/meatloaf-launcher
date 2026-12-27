#!/usr/bin/env python3
# Copyright (c) 2026 Gennaro Tortone
# SPDX-License-Identifier: MIT

"""Compress a PRG that starts with SYS 2061, to load it in less time.

usage: crunch.py decrunch.bin launcher.prg mll64.prg

The packed data is a sequence of blocks, as in ZX0 by Einar Saukas:
  literals     number: how many. The bytes follow
  same offset  number: length. Copy from the same distance as the last time
  new offset   number: high part of the distance + 1, then a byte with the low
               7 bits of it and the first bit of the length, then the rest of
               the number: length - 1. The high part 256 is the end
The first block is of literals. Then a bit tells the next one: 1 is a new offset,
0 is literals after a match, or the same offset after literals.

Bits are taken from bytes mixed with the others, bit 7 first. A number is a 1,
then for each other binary digit a 0 bit and the digit; a 1 bit ends it.
"""
import struct
import sys

LOAD = 0x0801
MAX_DISTANCE = 255 * 128


def number_bits(n):
    return 2 * n.bit_length() - 1


def parse(data):
    """The cheapest blocks: a list of (length, distance), distance 0 for literals"""
    size = len(data)
    # At each position the best way to get there with literals and with a match:
    # (cost in bits, last distance, length, distance, previous state)
    literal = [None] * (size + 1)
    match = [None] * (size + 1)
    seen = {}

    def better(table, pos, state):
        if table[pos] is None or state[0] < table[pos][0]:
            table[pos] = state

    literal[1] = (number_bits(1) + 8, 0, 1, 0, None)
    for pos in range(1, size):
        seen.setdefault(data[pos - 1:pos + 1], []).append(pos - 1)
        lit, mat = literal[pos], match[pos]

        # one more literal, or the first one after a match
        if lit:
            cost, last, length, _, previous = lit
            cost += 8 + number_bits(length + 1) - number_bits(length)
            better(literal, pos + 1, (cost, last, length + 1, 0, previous))
        if mat:
            better(literal, pos + 1, (mat[0] + 1 + number_bits(1) + 8, mat[1], 1, 0, mat))

        # the last distance again
        if lit and lit[1]:
            cost, last = lit[0] + 1, lit[1]
            length = 0
            while pos + length < size and data[pos + length] == data[pos + length - last]:
                length += 1
                better(match, pos + length, (cost + number_bits(length), last, length, last, lit))

        # a new distance: the nearest one for each length
        best = min((s for s in (lit, mat) if s), key=lambda s: s[0])
        longest = 1
        for start in reversed(seen.get(data[pos:pos + 2], [])):
            distance = pos - start
            if distance > MAX_DISTANCE or pos + longest >= size:
                break
            if data[start:start + longest + 1] != data[pos:pos + longest + 1]:
                continue
            length = longest + 1
            while pos + length < size and data[start + length] == data[pos + length]:
                length += 1
            cost = best[0] + 1 + number_bits((distance - 1) // 128 + 1) + 7
            for n in range(longest + 1, length + 1):
                better(match, pos + n, (cost + number_bits(n - 1), distance, n, distance, best))
            longest = length

    state = min((s for s in (literal[size], match[size]) if s), key=lambda s: s[0])
    blocks = []
    while state:
        blocks.append((state[2], state[3]))
        state = state[4]
    return blocks[::-1]


class Writer:
    def __init__(self):
        self.out = bytearray()
        self.free = 0           # bits not used in the last byte of bits
        self.where = 0

    def bit(self, value):
        if not self.free:
            self.where = len(self.out)
            self.out.append(0)
            self.free = 8
        self.free -= 1
        self.out[self.where] |= value << self.free

    def number(self, n):
        for digit in bin(n)[3:]:
            self.bit(0)
            self.bit(int(digit))
        self.bit(1)


def pack(data):
    w = Writer()
    pos = last = 0
    after_literals = None
    for length, distance in parse(data):
        if not distance:
            if pos:
                w.bit(0)
            w.number(length)
            w.out += data[pos:pos + length]
        elif distance == last and after_literals:
            w.bit(0)
            w.number(length)
        else:
            w.bit(1)
            w.number((distance - 1) // 128 + 1)
            # the first bit of the length is in the byte
            w.out.append((distance - 1) % 128 << 1 | (length == 2))
            digits = bin(length - 1)[3:]
            for i, digit in enumerate(digits):
                w.bit(int(digit))
                w.bit(int(i == len(digits) - 1))
            last = distance
        after_literals = not distance
        pos += length
    w.bit(1)
    w.number(256)
    return bytes(w.out)


def unpack(packed, start):
    """As decrunch.s does. Also check that the packed data, that is in memory from
    start, is never overwritten before it is read"""
    out = bytearray()
    pos = 0
    bits = []

    def byte():
        nonlocal pos
        if LOAD + len(out) > start + pos:
            sys.exit("the unpacked data overwrites the packed data")
        pos += 1
        return packed[pos - 1]

    def bit():
        if not bits:
            value = byte()
            bits.extend(value >> i & 1 for i in range(8))
        return bits.pop()

    def number(first=None):
        n = 1
        stop = bit() if first is None else first
        while not stop:
            n = n << 1 | bit()
            stop = bit()
        return n

    distance = 0
    literals = True
    while True:
        if literals:
            for _ in range(number()):
                out.append(byte())
            new = bit()
        if new:
            high = number()
            if high == 256:
                return bytes(out)
            low = byte()
            distance = (high - 1) * 128 + (low >> 1) + 1
            length = number(low & 1) + 1
        else:
            length = number()
        for _ in range(length):
            out.append(out[-distance])
        new = bit()
        literals = not new


def main():
    code = open(sys.argv[1], "rb").read()
    prg = open(sys.argv[2], "rb").read()

    stub_size, src_page, pages, read, top = struct.unpack_from("<5H", code)
    stub = bytearray(code[10:10 + stub_size])
    decruncher = bytearray(code[10 + stub_size:])

    load, = struct.unpack_from("<H", prg)
    data = prg[2:]
    if load != LOAD or data[4:9] != b"\x9e2061":
        sys.exit("the PRG must load at $0801 and start with SYS 2061")

    packed = pack(data)
    start = top - len(decruncher) - len(packed)
    if unpack(packed, start) != data:
        sys.exit("the unpacked data is different")

    struct.pack_into("<H", decruncher, read, start)
    moved = packed + decruncher
    end = LOAD + len(stub) + len(moved)
    stub[pages] = (len(moved) + 255) // 256
    struct.pack_into("<H", stub, src_page, end - 256)
    if end > top - stub[pages] * 256:
        sys.exit("the PRG is too big to be moved")

    out = prg[:2] + stub + moved
    with open(sys.argv[3], "wb") as f:
        f.write(out)
    print("%s: %d bytes, %d%% of %d" % (sys.argv[3], len(out), 100 * len(out) // len(prg), len(prg)))


main()
