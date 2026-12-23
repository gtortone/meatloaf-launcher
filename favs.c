/* Copyright (c) 2026 Gennaro Tortone
 * SPDX-License-Identifier: MIT */

/*
 * Favorites, kept in LAUNCHER.CFG in the root of the Meatloaf flash.
 * Plain ASCII, one "name|url" per line, so it can be edited from a PC too.
 */

#include <string.h>
#include <cbm.h>
#include "launcher.h"

#define FAV_BUF   4096
#define FAV_MAX   60

byte fav_count;
byte fav_read;

static char buf[FAV_BUF];       /* name 0 url 0 name 0 url 0 ... */
static char *end = buf;
static char line[FAV_NAME_MAX + FAV_URL_MAX + 2];

static char * __fastcall__ skip(char *p)
{
    return p + strlen(p) + 1;
}

char * __fastcall__ fav_name(byte i)
{
    char *p = buf;
    while (i--)
        p = skip(skip(p));
    return p;
}

char * __fastcall__ fav_url(byte i)
{
    return skip(fav_name(i));
}

byte __fastcall__ fav_add(const char *name, const char *url)
{
    unsigned ln = strlen(name) + 1;
    unsigned lu = strlen(url) + 1;

    if (fav_count == FAV_MAX || end + ln + lu > buf + FAV_BUF)
        return 0;
    memcpy(end, name, ln);
    end += ln;
    memcpy(end, url, lu);
    end += lu;
    ++fav_count;
    return 1;
}

void __fastcall__ fav_delete(byte i)
{
    char *p = fav_name(i);
    char *q = skip(skip(p));

    memmove(p, q, end - q);
    end -= q - p;
    --fav_count;
}

static void add_line(void)
{
    char *sep = strchr(line, 0x7C);
    char *url = line;

    if (!line[0] || line[0] == '#')
        return;
    if (sep) {
        *sep = 0;
        url = sep + 1;
        if (sep - line > FAV_NAME_MAX)
            line[FAV_NAME_MAX] = 0;
    }
    if (strlen(url) > FAV_URL_MAX)
        url[FAV_URL_MAX] = 0;
    if (*url)
        fav_add(line, url);
}

/* Set fav_read if all of the file was read, or if there is no file */
static void read_file(void)
{
    byte n = 0;
    byte got = 0;
    byte tries = 3;
    byte c, st;

    do {
        if (ml_cmd("cd", cd_root))
            return;
        st = 0x80;
        if (cbm_open(LFN_DATA, dev, LFN_DATA, "launcher.cfg,s,r") == 0) {
            io_talk(dev, LFN_DATA);
            do {
                c = io_get();
                st = cbm_k_readst();
                if (st & 0x83)
                    break;
                got = 1;
                if (c == 0x0A || c == 0x0D) {
                    line[n] = 0;
                    add_line();
                    n = 0;
                } else if (n < sizeof(line) - 1) {
                    line[n++] = asc2pet(c);
                }
            } while (st == 0);
            line[n] = 0;
            add_line();
            io_untalk();
        }
        cbm_k_close(LFN_DATA);
        c = ml_status(dev);
        if (got) {
            fav_read = (st & 0x83) == 0;        /* or it stopped in the middle */
            return;
        }
        if (c == 62) {
            fav_read = 1;                       /* file not found */
            return;
        }
        /* Nothing, but no error: the drive was busy, or the file is empty */
    } while (--tries);
    fav_read = c == 0 && (st & 0x80) == 0;
}

void fav_load(void)
{
    end = buf;
    fav_count = 0;
    fav_read = 0;
    read_file();

    if (fav_count == 0) {
        fav_add("Flash", "/");
        fav_add("SD card", "/sd");
        fav_add("Local network", "mdns://");
        fav_add("Meatloaf.cc", "https://c64.meatloaf.cc");
    }
}

static void write_str(const char *s)
{
    while (*s)
        cbm_k_bsout(pet2asc(*s++));
}

byte fav_save(void)
{
    char *p = buf;
    byte r;

    r = ml_cmd("cd", cd_root);
    if (r)
        return r;
    if (cbm_open(LFN_DATA, dev, LFN_DATA, "@:launcher.cfg,s,w") == 0 &&
        cbm_k_ckout(LFN_DATA) == 0) {
        while (p != end) {
            write_str(p);
            cbm_k_bsout(0x7C);
            p = skip(p);
            write_str(p);
            cbm_k_bsout(0x0A);
            p = skip(p);
        }
    }
    cbm_k_clrch();
    cbm_k_close(LFN_DATA);
    return ml_status(dev);
}
