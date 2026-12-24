# Copyright (c) 2026 Gennaro Tortone
# SPDX-License-Identifier: MIT

# Needs cc65 (https://cc65.github.io) and, for the CRT, python3

CL65   ?= cl65
CA65   ?= ca65
LD65   ?= ld65
PYTHON ?= python3

CFLAGS  = -t c64 -Oirs -Cl
SRC     = main.c listing.c meatloaf.c favs.c screen.c joystick.s fastio.s names.s launch.s

all: mll64.prg mll64.crt

mll64.prg: $(SRC) launcher.h fastio.inc
	$(CL65) $(CFLAGS) -m mll64.map -o $@ $(SRC)

mll64.crt: cartboot.s mll64.prg mkcrt.py
	$(CA65) -o cartboot.o cartboot.s
	$(LD65) -t none -o cartboot.bin cartboot.o
	$(PYTHON) mkcrt.py cartboot.bin mll64.prg $@

clean:
	rm -f *.o mll64.prg mll64.crt mll64.map cartboot.bin

.PHONY: all clean
