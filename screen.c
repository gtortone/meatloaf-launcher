/* Copyright (c) 2026 Gennaro Tortone
 * SPDX-License-Identifier: MIT */

/* Screen output and the line editor */

#include <string.h>
#include <cbm.h>
#include <peekpoke.h>
#include "launcher.h"

#define SCREEN ((byte *)0x0400)
#define COLORS ((byte *)0xD800)

byte scr_color, scr_rev;

static byte scode[256];         /* PETSCII to screen code, lowercase charset */

void scr_init(void)
{
    byte c = 0;

    do {
        if (c < 0x20)       scode[c] = 0x3F;
        else if (c < 0x40)  scode[c] = c;
        else if (c < 0x60)  scode[c] = c - 0x40;
        else if (c < 0x80)  scode[c] = c - 0x20;
        else if (c < 0xA0)  scode[c] = 0x3F;
        else if (c < 0xC0)  scode[c] = c - 0x40;
        else                scode[c] = c - 0x80;
    } while (++c);
    /* ASCII characters PETSCII draws as something else */
    scode[0x5F] = 0x64;         /* _ */
    scode[0x60] = 0x27;         /* ` */
    scode[0x7B] = 0x28;         /* { */
    scode[0x7C] = 0x5D;         /* | */
    scode[0x7D] = 0x29;         /* } */
    scode[0x7E] = 0x40;         /* ~ */

    VIC.bordercolor = 0;
    VIC.bgcolor0 = 0;
    POKE(0xD018, 0x17);         /* lowercase charset */
    POKE(0x0291, 0x80);         /* lock SHIFT+C= */
    POKE(0x028A, 0x80);         /* repeat all keys */
    POKE(0x00CC, 1);            /* cursor off */
    scr_clear_rows(0, 25);
}

void __fastcall__ scr_clear_rows(byte y, byte n)
{
    memset(SCREEN + y * 40u, 0x20, n * 40u);
    memset(COLORS + y * 40u, COL_TEXT, n * 40u);
}

void __fastcall__ scr_put(byte x, byte y, byte w, const char *s)
{
    register byte *d = SCREEN + y * 40u + x;
    register const char *p = s;
    byte i;
    byte c;

    memset(COLORS + y * 40u + x, scr_color, w);
    for (i = 0; i < w; ++i) {
        c = *p;
        if (c) {
            ++p;
            d[i] = scode[c] | scr_rev;
        } else {
            d[i] = 0x20 | scr_rev;
        }
    }
}

void __fastcall__ scr_status(const char *s, byte color)
{
    scr_color = color;
    scr_rev = 0;
    scr_put(0, ROW_STATUS, 40, s);
}

char *utoa5(unsigned v)
{
    static char b[6];
    byte i = 5;

    do {
        b[--i] = '0' + (byte)(v % 10);
        v /= 10;
    } while (v);
    while (i)
        b[--i] = ' ';
    return b;
}

static const char * const schemes[] = {
    "http://", "https://", "dav://", "davs://", "tnfs://",
    "ftp://", "smb://", "nfs://", "sftp://"
};
#define SCHEMES (sizeof(schemes) / sizeof(schemes[0]))

/* Replace the scheme of the URL in buf with the next one */
static void next_scheme(char *buf, byte max)
{
    char *rest = strstr(buf, "://");
    const char *s = schemes[0];
    byte i;

    if (rest) {
        rest += 3;
        for (i = 0; i < SCHEMES - 1; ++i)
            if (strncmp(buf, schemes[i], strlen(schemes[i])) == 0)
                s = schemes[i + 1];
    } else {
        rest = buf;
        while (*rest == '/')
            ++rest;
    }
    i = strlen(s);
    if ((unsigned)i + strlen(rest) > max)
        return;
    memmove(buf + i, rest, strlen(rest) + 1);
    memcpy(buf, s, i);
}

byte scr_input(const char *prompt, char *buf, byte max, byte is_url)
{
    byte len = strlen(buf);
    byte pos = len;
    byte first = 0;             /* first character shown */
    byte k, col;
    byte *cur;

    scr_clear_rows(ROW_INFO, 4);
    scr_rev = 0;
    scr_color = COL_DIR;
    scr_put(0, ROW_INFO, 40, prompt);
    scr_status(is_url ? "RETURN=ok  STOP=cancel  F3=scheme"
                      : "RETURN=ok  STOP=cancel", COL_DIM);

    for (;;) {
        if (pos < first)
            first = pos;
        if (pos > first + 38)
            first = pos - 38;
        scr_color = COL_TEXT;
        scr_put(0, ROW_NAME, 40, buf + first);
        col = pos - first;
        cur = SCREEN + ROW_NAME * 40u + col;
        *cur |= 0x80;

        while ((k = cbm_k_getin()) == 0) ;

        switch (k) {
        case KEY_RETURN:
        case KEY_STOP:
            scr_clear_rows(ROW_INFO, 4);
            return k == KEY_RETURN;
        case KEY_DEL:
            if (pos) {
                memmove(buf + pos - 1, buf + pos, len - pos + 1);
                --pos;
                --len;
            }
            break;
        case KEY_LEFT:
            if (pos) --pos;
            break;
        case KEY_RIGHT:
            if (pos < len) ++pos;
            break;
        case KEY_HOME:
            pos = 0;
            break;
        case KEY_DOWN:
            pos = len;
            break;
        case KEY_CLR:
            *buf = 0;
            len = pos = 0;
            break;
        case KEY_F3:
            if (is_url) {
                next_scheme(buf, max);
                pos = len = strlen(buf);
            }
            break;
        default:
            if (k == 0xDE || k == 0xFF)
                k = 0x7E;       /* pi types ~ */
            if (k == 0xA0)
                k = ' ';
            /* '|' separates the fields of the config file */
            if (len < max && ((k >= 0x20 && k < 0x7F && k != 0x7C) ||
                              (k >= 0xC1 && k <= 0xDA))) {
                memmove(buf + pos + 1, buf + pos, len - pos + 1);
                buf[pos] = k;
                ++pos;
                ++len;
            }
        }
    }
}
