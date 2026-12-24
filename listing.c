/* Copyright (c) 2026 Gennaro Tortone
 * SPDX-License-Identifier: MIT */

/*
 * Directory listings, loaded a bit at a time so that the user can move around
 * while the rest is still coming over the serial bus.
 *
 * There are three sources:
 *  - BASIC: the "$" of the drive, for everything Meatloaf can browse itself
 *    (flash, SD, TNFS, FTP, SMB, NFS, disk images, archives...). A web server
 *    with the script of Meatloaf answers in this format too.
 *  - JSON:  a web server with the format of nginx, "autoindex_format json".
 *  - DAV:   PROPFIND listing from the N: network device (16).
 */

#include <stdlib.h>
#include <string.h>
#include <cbm.h>
#include <peekpoke.h>
#include "launcher.h"

#define NAME_MAX  200

enum { SRC_NONE, SRC_BASIC, SRC_JSON, SRC_DAV };

Entry **entries;
unsigned entry_first;
unsigned entry_count;
unsigned list_skip;
byte list_full;
char filter[17];

char path[256];
byte cont_pos;
byte cont_kind;
byte cont_tape;

static byte *arena;             /* entries go up from here... */
static byte *top;               /* ...while entries[] comes down */
static byte src;
static byte lfn_open;
static unsigned full_time;      /* when the memory got full, see now() */
static byte bad_talks;          /* times in a row the drive did not answer */
static byte list_dev, list_sa;  /* where the listing comes from */

static char web_buf[256];
char io_row[256];           /* also written by fastio.s */
#define line io_row
static char show[NAME_MAX + 1];

void list_init(void)
{
    size_t size = _heapmaxavail();

    arena = malloc(size);
    entries = (Entry **)(arena + (size & ~1u));
}

/* ---- Names --------------------------------------------------------------- */

/* Three letters each, as in the type column of a Meatloaf listing */
static const char disk_types[] =
    "d64d71d80d81d82d8bd90d1md2md4mdfig64g71g81m2inbznibp64p81"
    "dnpdhdhddt64tcrcsmtapdxm";
static const char archive_types[] =
    "zip7z rartargz tgzbz2tbztxzxz lz lz4zstz  isocpilhalzhlbrarcarklnxspywrasda";
static const char run_types[] = "prgp00crt";
static const char dir_types[] = "dircbm";

static byte __fastcall__ in_table(const char *table, const char *type)
{
    while (*table) {
        if (memcmp(table, type, 3) == 0)
            return 1;
        table += 3;
    }
    return 0;
}

static byte __fastcall__ classify_type(const char *type)
{
    if (in_table(run_types, type))      return K_RUN;
    if (in_table(dir_types, type))      return K_DIR;
    if (in_table(disk_types, type))     return K_DISK;
    if (in_table(archive_types, type))  return K_ARCHIVE;
    if (memcmp(type, "url", 3) == 0)    return K_LINK;
    return K_OTHER;
}

static char __fastcall__ fold(char c)
{
    return ((byte)c >= 0xC1 && (byte)c <= 0xDA) ? c - 0x80 : c;
}

/* Kind of a file from the extension, that is copied to type (3 characters) */
byte __fastcall__ classify_name(const char *name, char *type)
{
    const char *dot = strrchr(name, '.');
    byte i;

    strcpy(type, "   ");
    if (!dot || dot == name)
        return K_OTHER;
    for (i = 0; i < 3 && dot[i + 1]; ++i)
        type[i] = fold(dot[i + 1]);
    return classify_type(type);
}

char * __fastcall__ web_url(const char *name)
{
    char *d = web_buf;

    if (memcmp(path, "dav", 3) == 0) {
        strcpy(d, "http");
        strcpy(d + 4, path + 3);
    } else {
        strcpy(d, path);
    }
    if (strlen(d) + strlen(name) < 255)
        strcat(d, name);
    return d;
}

byte is_web_url(void)
{
    return (memcmp(path, "http", 4) == 0 || memcmp(path, "dav", 3) == 0) &&
           strstr(path, "://") != NULL;
}

byte is_web(void)
{
    return !cont_pos && is_web_url();
}

/* Start of the path part, after scheme and host */
static char * __fastcall__ after_host(char *url)
{
    char *p = strstr(url, "://");

    if (!p)
        return url;
    p = strchr(p + 3, '/');
    return p ? p : url + strlen(url);
}

void scan_path(void)
{
    char *p = after_host(path);
    char *e;
    char type[4];
    byte k;

    cont_pos = 0;
    cont_kind = K_DIR;
    cont_tape = 0;
    while (*p) {
        ++p;                    /* skip the '/' */
        e = strchr(p, '/');
        if (!e)
            break;
        *e = 0;
        k = classify_name(p, type);
        *e = '/';
        if (k == K_DISK || k == K_ARCHIVE) {
            if (!cont_pos)
                cont_pos = p - path;
            cont_kind = k;
            cont_tape = memcmp(type, "tap", 3) == 0;
        }
        p = e;
    }
}

static byte __fastcall__ hex(char c)
{
    c = fold(c);
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return 0xFF;
}

char * __fastcall__ show_name(const char *name)
{
    byte n = 0;
    byte h, l;
    char c;

    if (!is_web_url() || cont_pos)
        return (char *)name;
    while ((c = *name) != 0 && n < NAME_MAX) {
        ++name;
        if (c == '%' && (h = hex(name[0])) != 0xFF && (l = hex(name[1])) != 0xFF) {
            c = asc2pet((h << 4) | l);
            if ((byte)c < 0x20 || (h & 8))
                c = '?';        /* UTF-8, there is no such character here */
            name += 2;
        }
        show[n++] = c;
    }
    show[n] = 0;
    return show;
}

/* ---- Entries ------------------------------------------------------------- */

static byte __fastcall__ matches(const char *name)
{
    const char *s;
    byte i;

    if (!filter[0])
        return 1;
    s = show_name(name);
    for (; *s; ++s) {
        for (i = 0; filter[i] && fold(s[i]) == fold(filter[i]); ++i) ;
        if (!filter[i])
            return 1;
    }
    return 0;
}

static void __fastcall__ add_entry(const char *name, const char *type,
                                   byte kind, unsigned blocks)
{
    Entry *e = (Entry *)top;
    unsigned len = strlen(name);

    if (!len || !matches(name))
        return;
    if (list_skip) {
        --list_skip;
        return;
    }
    e->blocks = blocks;
    e->kind = kind;
    strcpy(e->type, type);
    strcpy(e->name, name);
    top += sizeof(Entry) + len;
    entry(entry_count) = e;
    ++entry_count;
    /* Stop while there is still room for any name: none is lost */
    if (top + sizeof(Entry) + 256 > (byte *)&entry(entry_count))
        list_full = 1;
}

/* ---- BASIC listing -------------------------------------------------------- */

/* Read one line. 0 at the end of the listing */
static byte basic_line(void)
{
    unsigned blocks;
    byte n, c, kind;
    char *name, *p;
    char type[4], type2[4];

    c = io_get();
    n = io_get();
    if ((c | n) == 0 || cbm_k_readst())
        return 0;               /* null link: end of the program */
    blocks = io_get();
    blocks |= (unsigned)io_get() << 8;
    n = 0;
    for (;;) {
        c = io_get();
        if (c == 0)
            break;
        if (n < 254)
            line[n++] = c;
        if (cbm_k_readst())
            return 0;
    }
    line[n] = 0;

    if (line[0] == 0x12)
        return 1;               /* title */
    name = strchr(line, '"');
    if (!name)
        return 1;               /* blocks free */
    ++name;
    p = strrchr(name, '"');     /* there could be a quote in the name */
    if (!p)
        return 1;
    *p++ = 0;
    while (*p == ' ' || *p == '*')
        ++p;
    strcpy(type, "   ");
    for (n = 0; n < 3 && p[n]; ++n)
        type[n] = fold(p[n]);
    if (memcmp(type, "nfo", 3) == 0)
        return 1;               /* where we are: we know it */

    kind = classify_type(type);
    if (type[0] == ' ')
        kind = K_RUN;
    if (kind == K_RUN) {
        /* A listing without real extensions shows a D64 as PRG */
        n = classify_name(name, type2);
        if (n == K_DISK || n == K_ARCHIVE || n == K_LINK) {
            kind = n;
            strcpy(type, type2);
        }
    }
    if (strlen(name) > NAME_MAX)
        return 1;
    if (is_web()) {
        for (p = name; *p; ++p)
            *p = pet2asc(*p);
        if (!url_escape(name, 0))
            return 1;
    }
    add_entry(name, type, kind, blocks);
    return 1;
}

/* ---- JSON listing --------------------------------------------------------- */

/* Characters of the page, in ASCII */
#define J_QUOTE    0x22
#define J_COMMA    0x2C
#define J_COLON    0x3A
#define J_BEGIN    0x5B         /* [ */
#define J_ESCAPE   0x5C
#define J_END      0x5D         /* ] */
#define J_OBJ_END  0x7D         /* } */
#define J_DIR      0x64         /* "directory" */
#define J_NAME     0x6E         /* "name" */
#define J_SIZE     0x73         /* "size" */
#define J_TYPE     0x74         /* "type" */
#define J_UNICODE  0x75

/* Read a string in line, after the opening quote */
static void json_name(void)
{
    byte n = 0;
    byte c;

    for (;;) {
        c = io_get();
        if (c == J_QUOTE || cbm_k_readst())
            break;
        if (c == J_ESCAPE) {
            c = io_get();
            if (c == J_UNICODE) {       /* \u00xx: a control character */
                io_get();
                io_get();
                c = hex(asc2pet(io_get())) << 4;
                c |= hex(asc2pet(io_get()));
            }
        }
        if (n < 254)
            line[n++] = c;
    }
    line[n] = 0;
}

/* Of the other strings the first letter is enough */
static byte json_letter(void)
{
    byte c = io_get();

    if (c != J_QUOTE)
        io_skip(J_QUOTE);
    return c;
}

/* Read an entry, 0 at the end of the listing:
   { "name":"a.prg", "type":"file", "mtime":"Tue, ... GMT", "size":1234 }, */
static byte json_line(void)
{
    unsigned long size = 0;
    unsigned blocks = NO_BLOCKS;
    byte kind = K_OTHER;
    byte key = 0;
    byte value = 0;
    byte c;
    char type[4];

    line[0] = 0;
    do {
        c = io_get();
        if (c == J_QUOTE) {
            if (value && key == J_NAME) {
                json_name();
            } else {
                c = json_letter();
                if (!value)
                    key = c;
                else if (key == J_TYPE && c == J_DIR)
                    kind = K_DIR;
                c = 0;
            }
        } else if (c == J_COLON) {
            value = 1;
        } else if (c == J_COMMA) {
            value = 0;
        } else if (c >= '0' && c <= '9' && value && key == J_SIZE) {
            size = (size << 3) + (size << 1) + (c - '0');
            blocks = 0;
        }
        if (c == J_END || cbm_k_readst())
            return 0;
    } while (c != J_OBJ_END);

    if (blocks == 0) {
        /* Of 256 bytes, as in the listing of a Meatloaf server */
        if (size > 0xFFFE00UL)
            blocks = NO_BLOCKS - 1;
        else
            blocks = (unsigned)((size + 255) >> 8);
    }
    if (url_escape(line, 1)) {
        if (kind == K_DIR)
            strcpy(type, "dir");
        else
            kind = classify_name(line, type);
        add_entry(line, type, kind, blocks);
    }
    return 1;
}

/* ---- Size of a file on a web server ----------------------------------------- */

/* Read one line of the answer, in ASCII. 0 at the end */
static byte read_line(void)
{
    byte n = 0;
    byte c;

    do {
        c = io_get();
        if ((cbm_k_readst() & 0x83) || c == 0x0D)
            break;
        if (n < 254)
            line[n++] = pet2asc(c);
    } while (cbm_k_readst() == 0);
    line[n] = 0;
    return cbm_k_readst() == 0;
}

static void __fastcall__ write_line(const char *s)
{
    while (*s)
        cbm_k_bsout(*s++);
    cbm_k_bsout(0x0D);
}

/* Size in blocks of 256 bytes (rounded down) of a file on a web server, from
   the headers of a HEAD request. NO_BLOCKS if the server does not say it */
unsigned __fastcall__ web_size(const char *name)
{
    static const char length[] = {      /* content-length: */
        0x63, 0x6F, 0x6E, 0x74, 0x65, 0x6E, 0x74, 0x2D,
        0x6C, 0x65, 0x6E, 0x67, 0x74, 0x68, 0x3A
    };
    unsigned blocks = NO_BLOCKS;
    unsigned long size;
    byte more;

    /* On this secondary address an URL is a HTTP client that takes commands */
    if (cbm_open(LFN_DATA, dev, LFN_DATA, web_url(name)) == 0 &&
        cbm_k_ckout(LFN_DATA) == 0) {
        write_line("m head");
        write_line("s");
        cbm_k_clrch();
        io_talk(dev, LFN_DATA);
        /* The status, then the headers. read_line makes them lowercase */
        more = read_line();
        if (line[0] == '2') {
            while (more) {
                more = read_line();
                if (memcmp(line, length, sizeof(length)) == 0) {
                    size = atol(line + sizeof(length));
                    if (size)
                        blocks = size >= 0xFF0000UL ? NO_BLOCKS - 1
                                                    : (unsigned)(size >> 8);
                    break;
                }
            }
        }
        io_untalk();
    }
    cbm_k_clrch();
    cbm_k_close(LFN_DATA);
    return blocks;
}

/* ---- WebDAV listing -------------------------------------------------------- */

/* "NAME/          SIZE": 0 at the end */
static byte dav_line(void)
{
    byte n, len;
    byte c, st, kind;
    unsigned size, mul;
    char *p;
    char type[4];

    do {                        /* rows end with CR LF: skip the empty ones */
        n = len = io_line();
        st = cbm_k_readst();
        if (st & 0x83)
            return 0;
    } while (!n && !st);

    while (n && line[n - 1] != ' ')
        --n;                    /* start of the size, it is short */
    if (n) {
        p = line + n - 1;
        size = atoi(p + 1);
        c = fold(line[len - 1]);
        mul = 0;                /* bytes: round to blocks */
        if (c == 'k') mul = 4;
        if (c == 'm') mul = 4096;
        if (!mul)
            size = (size >> 8) + ((size & 0xFF) != 0);
        else if (size > 65535u / mul)
            size = 65535u - 1;
        else
            size *= mul;
        while (p > line && p[-1] == ' ')
            --p;
        *p = 0;
        n = p - line;
        kind = K_OTHER;
        if (n && line[n - 1] == '/') {
            line[n - 1] = 0;
            kind = K_DIR;
            strcpy(type, "dir");
        }
        if (n <= NAME_MAX && !strchr(line, '/') && url_escape(line, 1)) {
            if (kind != K_DIR)
                kind = classify_name(line, type);
            add_entry(line, type, kind, size);
        }
    }
    return st == 0;
}

/* ---- Interface ------------------------------------------------------------- */

void list_close(void)
{
    if (lfn_open) {
        cbm_k_close(LFN_DATA);
        lfn_open = 0;
    }
    src = SRC_NONE;
}

/* Time in units of 256/60 seconds */
static unsigned now(void)
{
    return ((unsigned)PEEK(160) << 8) | PEEK(161);
}

void __fastcall__ list_clear(unsigned start)
{
    top = arena;
    entry_first = entry_count = start;
    list_full = 0;
}

/* Forget the first n lines */
static void __fastcall__ drop(unsigned n)
{
    byte *from = (byte *)entry(entry_first + n);
    unsigned size = from - arena;
    Entry **p = entries;
    Entry **q = entries - n;
    Entry **last = &entry(entry_count - 1);

    memmove(arena, from, top - from);
    top -= size;
    do {
        --p;
        --q;
        *p = (Entry *)((byte *)*q - size);
    } while (q != last);        /* cc65 2.19 fails with a 16 bit --counter */
    entry_first += n;
}

byte __fastcall__ list_next(unsigned sel)
{
    unsigned n = entry_count - entry_first;

    if (!list_full || sel - entry_first <= n / 2)
        return NEXT_NO;
    /* Servers close a connection that is not read for a while, often after a
       minute. It would look like the end of the directory */
    if (src == SRC_NONE || (is_web() && now() - full_time > 10)) {
        if (list_open()) {
            list_full = 1;
            return NEXT_ERROR;
        }
    }
    drop(n / 4);
    list_full = 0;
    return NEXT_OK;
}

byte list_open(void)
{
    byte d = dev;
    byte c;

    list_close();
    list_sa = 0;
    list_skip = entry_count;
    list_full = 0;
    bad_talks = 0;

    if (is_web() && path[0] == 'd') {
        /* Mode 6 = directory, translation $80 = long names */
        d = DEV_NETWORK;
        list_sa = LFN_DATA;
        line[0] = 0x01;
        line[1] = 0x06;
        line[2] = 0x80;
        strcpy(line + 3, web_url(""));
        c = cbm_open(LFN_DATA, d, LFN_DATA, line);
        src = SRC_DAV;
    } else {
        /* Secondary address 0: on others an URL is opened read/write */
        c = cbm_open(LFN_DATA, d, 0, is_web() ? web_url("") : "$");
        src = SRC_BASIC;
    }
    lfn_open = 1;
    list_dev = d;

    if (c) {
        list_close();
        strcpy(status, d == DEV_NETWORK ? "No network device (16)"
                                        : "Device not present");
        return 1;
    }
    if (src == SRC_DAV) {
        ml_status(d);
        /* "N,text,..." with the number not padded */
        if (atoi(status) > 1) {
            list_close();
            return 1;
        }
        return 0;
    }

    io_talk(d, list_sa);
    c = io_get();
    if ((cbm_k_readst() & 0x83) == 0) {
        if (c == 0x01)
            io_get();           /* rest of the load address */
        io_untalk();
        if (c == 0x01)
            return 0;
        if (c == J_BEGIN && is_web()) {
            src = SRC_JSON;
            return 0;
        }
        list_close();
        strcpy(status, is_web() ? "No Meatloaf or JSON list here"
                                : "Not a directory");
        return 1;
    }
    io_untalk();
    list_close();
    if (ml_status(d) == 0)
        strcpy(status, "Cannot read directory");
    return 1;
}

byte list_step(void)
{
    byte more = 0;
    byte n = 6;

    if (src == SRC_NONE)
        return 0;
    io_talk(list_dev, list_sa);
    if (cbm_k_readst()) {
        /* The drive was busy with the network: nothing was read, try again */
        io_untalk();
        if (++bad_talks < 10)
            return 1;
        list_close();
        return 0;
    }
    bad_talks = 0;
    /* Addressing the drive takes time: read some, if no key is waiting */
    do {
        if (src == SRC_BASIC)      more = basic_line();
        else if (src == SRC_JSON)  more = json_line();
        else                       more = dav_line();
    } while (more && !list_full && --n && !PEEK(198));
    io_untalk();
    if (!more) {
        list_full = 0;          /* it was the last one */
        list_close();
        return 0;
    }
    full_time = now();
    return !list_full;
}
