/* Copyright (c) 2026 Gennaro Tortone
 * SPDX-License-Identifier: MIT */

/*
 * Directory listings, loaded a bit at a time so that the user can move around
 * while the rest is still coming over the serial bus.
 *
 * There are four sources:
 *  - BASIC: the "$" of the drive, for everything Meatloaf can browse itself
 *    (flash, SD, TNFS, FTP, SMB, NFS, disk images, archives...). Web servers
 *    made for Meatloaf answer in this format too.
 *  - LINKS: the drive cannot list an http:// directory, but it can get the
 *    index page of the server: the entries are its links. Meatloaf finds them
 *    ("hq" command of its HTTP client) and only those come over the bus.
 *  - HTML:  the same for a firmware without that command: the C64 reads all of
 *    the page. Slow, some servers put 60 KB of icons in it.
 *  - DAV:   PROPFIND listing from the N: network device (16).
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <cbm.h>
#include "launcher.h"

#define NAME_MAX  200

enum { SRC_NONE, SRC_BASIC, SRC_LINKS, SRC_HTML, SRC_DAV };

Entry **entries;
unsigned entry_count;
byte list_full;
char filter[17];

char path[256];
byte cont_pos;
byte cont_kind;

static byte *arena;             /* entries go up from here... */
static byte *top;               /* ...while entries[] comes down */
static byte src;
static byte lfn_open;
static byte bad_talks;          /* times in a row the drive did not answer */
static byte list_dev, list_sa;  /* where the listing comes from */

static char web_buf[256];
static char line[256];
static char show[NAME_MAX + 1];

/* HTML scanner state */
static byte html_state;
static byte html_len;
static byte html_quote;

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

/* ASCII to PETSCII, escaping what cannot go in a URL sent on the bus: a comma
   would end the file name. If all is set the name is not a URL yet: escape any
   character with a special meaning too. 0 if it does not fit */
static byte __fastcall__ url_escape(char *s, byte all)
{
    static const char digits[] = "0123456789abcdef";
    static char tmp[NAME_MAX + 1];
    const char *p = s;
    byte n = 0;
    byte c;

    while ((c = *p++) != 0) {
        if (n > NAME_MAX - 3)
            return 0;
        if (c <= ' ' || c == ',' || c == '"' || c >= 0x7F ||
            (all && (c == '%' || c == '#' || c == '?'))) {
            tmp[n++] = '%';
            tmp[n++] = digits[c >> 4];
            tmp[n++] = digits[c & 15];
        } else {
            tmp[n++] = asc2pet(c);
        }
    }
    tmp[n] = 0;
    strcpy(s, tmp);
    return 1;
}

/* ---- Entries ------------------------------------------------------------- */

static byte __fastcall__ matches(const char *name)
{
    const char *s = show_name(name);
    byte i;

    if (!filter[0])
        return 1;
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
    if (top + sizeof(Entry) + len > (byte *)(entries - entry_count - 1)) {
        list_full = 1;
        return;
    }
    e->blocks = blocks;
    e->kind = kind;
    strcpy(e->type, type);
    strcpy(e->name, name);
    top += sizeof(Entry) + len;
    entries[-1 - (int)entry_count] = e;
    ++entry_count;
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

/* ---- HTML index ----------------------------------------------------------- */

/* line has the target of a link: add it if it is a file of this directory */
static void html_link(void)
{
    static const char amp[] = { 0x26, 0x61, 0x6D, 0x70, 0x3B };     /* &amp; */
    char *s = line;
    char *base, *p;
    char type[4];
    byte n, kind;

    /* &amp; to & */
    for (p = s, base = s; *p; ++p) {
        *base++ = *p;
        if (memcmp(p, amp, 5) == 0)
            p += 4;
    }
    *base = 0;
    if (!url_escape(s, 0))
        return;

    if (s[0] == '.' && s[1] == '/')
        s += 2;
    base = web_url("");
    if (strstr(s, "://") == NULL)
        base = after_host(base);
    if (*s == '/' || strstr(s, "://") != NULL) {
        /* Absolute: only what is below here */
        n = strlen(base);
        if (strncmp(s, base, n) != 0)
            return;
        s += n;
    }
    if (!*s || *s == '.' || strpbrk(s, "?#:"))
        return;                 /* parent, sort links, mailto:... */

    kind = K_OTHER;
    n = strlen(s);
    if (s[n - 1] == '/') {
        s[n - 1] = 0;
        kind = K_DIR;
        strcpy(type, "dir");
    }
    if (strchr(s, '/'))
        return;
    if (kind != K_DIR)
        kind = classify_name(s, type);

    /* Icon and name are often two links to the same file */
    if (entry_count && strcmp(entry(entry_count - 1)->name, s) == 0)
        return;
    add_entry(s, type, kind, NO_BLOCKS);
}

/* 0 at the end of the page */
static byte html_step(void)
{
    static const char href[] = { 0x68, 0x72, 0x65, 0x66, 0x3D };   /* href= */
    byte budget = 120;
    byte c, st;

    do {
        c = io_get();
        st = cbm_k_readst();
        if (st & 0x83)
            return 0;
        if (html_state < 5) {
            if (html_state < 4 && c >= 0x41 && c <= 0x5A)
                c += 0x20;
            html_state = (c == href[html_state]) ? html_state + 1
                                                 : (c == href[0]);
            html_len = 0;
            html_quote = 0;
        } else if (!html_len && !html_quote && (c == 0x22 || c == 0x27)) {
            html_quote = c;
        } else if ((html_quote && c == html_quote) ||
                   (!html_quote && (c == 0x3E || c <= 0x20))) {
            line[html_len] = 0;
            html_state = 0;
            html_link();
            return st == 0;
        } else if (html_len < 254) {
            line[html_len++] = c;
        }
    } while (st == 0 && --budget);
    return st == 0;
}

/* ---- Links found by Meatloaf ----------------------------------------------- */

/* Read one link in line. 0 at the end */
static byte read_link(void)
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

static byte links_line(void)
{
    byte more = read_link();

    html_link();
    return more;
}

static void __fastcall__ write_line(const char *s)
{
    while (*s)
        cbm_k_bsout(*s++);
    cbm_k_bsout(0x0D);
}

enum { LINKS_NO, LINKS_NONE, LINKS_OK };

/* Ask for the links of the page. LINKS_NO if this firmware cannot, LINKS_NONE
   if it can but there are none (or there was an error) */
static byte links_open(void)
{
    static const char error[] = { 0x48, 0x54, 0x4D, 0x4C, 0x20 };  /* HTML */
    byte r = LINKS_NONE;
    byte more;

    /* On this secondary address an URL is a HTTP client that takes commands */
    list_sa = LFN_DATA;
    if (cbm_open(LFN_DATA, dev, LFN_DATA, web_url("")) == 0 &&
        cbm_k_ckout(LFN_DATA) == 0) {
        write_line("s");                /* send the request */
        write_line("hq[*]@href a");     /* href of all the <a> */
        cbm_k_clrch();
        io_talk(dev, LFN_DATA);
        more = read_link();
        io_untalk();
        if (isdigit(line[0]) && isdigit(line[1]) && isdigit(line[2]) &&
            !line[3]) {
            /* Without the command the answer is the HTTP status, "200" */
            r = LINKS_NO;
        } else if (memcmp(line, error, 5) != 0 && (more || line[0])) {
            /* The line is empty for an <a> without href */
            html_link();
            if (more) {
                src = SRC_LINKS;
                lfn_open = 1;
                list_dev = dev;
                return LINKS_OK;
            }
            r = LINKS_OK;               /* just one, it is all here */
        }
    }
    cbm_k_clrch();
    cbm_k_close(LFN_DATA);
    list_sa = 0;
    return r;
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

    if (cbm_open(LFN_DATA, dev, LFN_DATA, web_url(name)) == 0 &&
        cbm_k_ckout(LFN_DATA) == 0) {
        write_line("m head");
        write_line("s");
        cbm_k_clrch();
        io_talk(dev, LFN_DATA);
        /* The status, then the headers. read_link makes them lowercase */
        more = read_link();
        if (line[0] == '2') {
            while (more) {
                more = read_link();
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
    byte n = 0;
    byte c, st, kind;
    unsigned size, mul;
    char *p;
    char type[4];

    for (;;) {
        c = io_get();
        st = cbm_k_readst();
        if (st & 0x83)
            return 0;
        if (c == 0x0A || c == 0x0D)
            break;
        if (c == 0x9B)
            c = ' ';            /* names over 30 characters are on two rows */
        if (n < 254)
            line[n++] = c;
        if (st)
            break;
    }
    while (n && line[n - 1] == ' ')
        --n;
    line[n] = 0;

    p = strrchr(line, ' ');
    if (p) {
        size = atoi(p + 1);
        c = fold(line[n - 1]);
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

byte list_open(void)
{
    byte d = dev;
    byte c;

    list_close();
    list_sa = 0;
    top = arena;
    entry_count = 0;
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
        list_close();
        if (!is_web()) {
            strcpy(status, "Not a directory");
            return 1;
        }
        /* A page. Only now, since servers made for Meatloaf give a listing to
           a plain request, and may not like the one of links_open */
        c = links_open();
        if (c == LINKS_OK)
            return 0;
        if (c == LINKS_NONE) {
            strcpy(status, "No files in this page");
            return 1;
        }
        /* Read it all, from the start */
        list_sa = 0;
        if (cbm_open(LFN_DATA, d, 0, web_url(""))) {
            cbm_k_close(LFN_DATA);
            strcpy(status, "Device not present");
            return 1;
        }
        src = SRC_HTML;
        html_state = 0;
        lfn_open = 1;
        return 0;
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
    if (src == SRC_BASIC)      more = basic_line();
    else if (src == SRC_LINKS) more = links_line();
    else if (src == SRC_HTML)  more = html_step();
    else                       more = dav_line();
    io_untalk();
    if (!more || list_full) {
        list_close();
        return 0;
    }
    return 1;
}
