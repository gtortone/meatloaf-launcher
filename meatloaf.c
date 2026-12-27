/* Copyright (c) 2026 Gennaro Tortone
 * SPDX-License-Identifier: MIT */

/* Command channel of a Meatloaf drive */

#include <string.h>
#include <cbm.h>
#include <peekpoke.h>
#include "launcher.h"

byte dev;
byte fast_drive;
char status[256];

const char cd_parent[] = { CH_LEFTARROW, 0 };
const char cd_root[] = { CH_UPARROW, 0 };

static char cmd_buf[256];

char __fastcall__ asc2pet(char c)
{
    byte b = c;
    if (b >= 0x61 && b <= 0x7A) return b - 0x20;
    if (b >= 0x41 && b <= 0x5A) return b + 0x80;
    return b;
}

char __fastcall__ pet2asc(char c)
{
    byte b = c;
    if (b >= 0x41 && b <= 0x5A) return b + 0x20;
    if (b >= 0xC1 && b <= 0xDA) return b - 0x80;
    return b;
}

/* Read the status with LFN_CMD already open, then close it */
static byte __fastcall__ read_status(byte d)
{
    byte n = 0;
    byte c;

    status[0] = 0;
    io_talk(d, 15);
    if (d == dev)
        fast_drive = io_fast;
    if (cbm_k_readst() == 0) {
        do {
            c = io_get();
            if (c == 0x0D || c == 0x0A || (cbm_k_readst() & 0x83))
                break;
            status[n++] = c;
        } while (n < 255 && cbm_k_readst() == 0);
        io_untalk();
    }
    status[n] = 0;
    cbm_k_close(LFN_CMD);

    /* "NN,TEXT,TT,SS": anything else is the reply of a command */
    if (n > 2 && status[2] == ',' && status[0] >= '2' && status[0] <= '9')
        return (status[0] - '0') * 10 + (status[1] - '0');
    return 0;
}

byte __fastcall__ ml_status(byte d)
{
    cbm_open(LFN_CMD, d, 15, "");
    return read_status(d);
}

byte __fastcall__ ml_cmd(const char *a, const char *b)
{
    if (strlen(a) + strlen(b) > 254) {
        strcpy(status, "Path too long");
        return 32;
    }
    strcpy(cmd_buf, a);
    strcat(cmd_buf, b);
    if (cbm_open(LFN_CMD, dev, 15, cmd_buf)) {
        cbm_k_close(LFN_CMD);
        strcpy(status, "Device not present");
        return 255;
    }
    return read_status(dev);
}

byte __fastcall__ ml_probe(byte d)
{
    byte old = dev;
    byte r;

    dev = d;
    r = ml_cmd("pwd", "");
    dev = old;
    return r != 255;
}

byte ml_find(void)
{
    byte start = PEEK(0xA2);
    byte d;

    dev = PEEK(0xBA);           /* the launcher was loaded from here */
    if (dev >= 8 && dev <= 15 && ml_probe(dev))
        return 1;
    /* From a cartridge it starts so fast after a reset that the drive could be
       not ready: insist for 2 seconds */
    do {
        for (d = 8; d <= 15; ++d) {
            if (ml_probe(d)) {
                dev = d;
                return 1;
            }
        }
    } while ((byte)(PEEK(0xA2) - start) < 120);
    dev = 8;
    return 0;
}
