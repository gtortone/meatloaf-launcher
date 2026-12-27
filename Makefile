# Copyright (c) 2026 Gennaro Tortone
# SPDX-License-Identifier: MIT

# Needs cc65 (https://cc65.github.io) and python3

CL65   ?= cl65
CA65   ?= ca65
LD65   ?= ld65
PYTHON ?= python3

CFLAGS  = -t c64 -Oirs -Cl
SRC     = main.c listing.c meatloaf.c favs.c screen.c joystick.s fastio.s names.s launch.s \
          resident.s

# From the git tag: 1.1 is v1.1, and 5 commits later v1.1-5-gcf470eb. Without git
# (sources in a zip) it can be given: make VERSION=v1.1
VERSION ?= $(shell git describe --tags --always --dirty 2>/dev/null | sed 's/^[0-9][0-9]*\./v&/')

all: mll64.prg mll64.crt

# Written only when it changes, so that make does not build again every time
version.h: FORCE
	@echo '#define VERSION "$(VERSION)"' | cmp -s - $@ || \
		echo '#define VERSION "$(VERSION)"' > $@

# Not compressed. The CRT has this one: it starts at once and would not be smaller
launcher.prg: $(SRC) launcher.h version.h fastio.inc
	$(CL65) $(CFLAGS) -m mll64.map -o $@ $(SRC)

mll64.prg: decrunch.s launcher.prg crunch.py
	$(CA65) -o decrunch.o decrunch.s
	$(LD65) -t none -o decrunch.bin decrunch.o
	$(PYTHON) crunch.py decrunch.bin launcher.prg $@

mll64.crt: cartboot.s launcher.prg mkcrt.py
	$(CA65) -o cartboot.o cartboot.s
	$(LD65) -t none -o cartboot.bin cartboot.o
	$(PYTHON) mkcrt.py cartboot.bin launcher.prg $@

clean:
	rm -f *.o launcher.prg mll64.prg mll64.crt mll64.map cartboot.bin decrunch.bin version.h

.PHONY: all clean FORCE
