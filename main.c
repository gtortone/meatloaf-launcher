/* Copyright (c) 2026 Gennaro Tortone
 * SPDX-License-Identifier: MIT */

/*
 * Meatloaf Launcher: a list of favorite URLs and a browser for what is behind
 * them.
 *
 * path is the URL shown at the top. For what the drive can browse, its current
 * directory follows path with relative CDs (the command channel is short). For
 * web servers the drive is not moved and files are opened by complete URL,
 * until a disk image or an archive is entered: from there on it is the drive.
 */

#include <stdlib.h>
#include <string.h>
#include <cbm.h>
#include <peekpoke.h>
#include "launcher.h"
#include "version.h"

#define MAX_DEPTH  16
#define PATH_MAX   250

enum { SCREEN_FAVS, SCREEN_BROWSE };

byte resident;

static byte screen;
static byte loading;
static unsigned sel;            /* selected line. In a directory it may be not
                                   loaded yet */
static unsigned first;          /* first line shown */
static byte fav_sel;

static byte root_len;           /* path up to here is the favorite */
static byte depth;
static unsigned saved_sel[MAX_DEPTH];
static unsigned drawn_count;

static byte confirm;            /* key already pressed once */

static char edit_name[FAV_NAME_MAX + 1];
static char edit_url[FAV_URL_MAX + 1];

static const byte kind_color[] = {
    COL_DIR, COL_IMAGE, COL_IMAGE, COL_DIR, COL_RUN, COL_DIM
};

/* ---- Drawing --------------------------------------------------------------- */

/* Lines to keep before the selected one, when the directory is read again */
#define KEEP_LINES  300

static unsigned count(void)
{
    return screen == SCREEN_FAVS ? fav_count : entry_count;
}

static const char version[] = VERSION;

static void draw_title(void)
{
    static char title[41] = " Meatloaf Launcher             drive    ";

    byte i;

    memcpy(title + 26, resident ? "fast" : "    ", 4);
    /* The tag alone, with a + if there is something more. All of it is in the
       help */
    for (i = 0; i < 11 && version[i] && version[i] != '-'; ++i)
        title[19 + i] = version[i];
    if (version[i] == '-')
        title[19 + i] = '+';
    title[37] = dev >= 10 ? '1' : ' ';
    title[38] = '0' + dev % 10;
    scr_color = COL_FRAME;
    scr_rev = 0x80;
    scr_put(0, ROW_TITLE, 40, title);
    scr_rev = 0;
}

static void draw_path(void)
{
    const char *s = screen == SCREEN_FAVS ? "Favorites" : path;
    byte len = strlen(s);

    scr_rev = 0;
    scr_color = COL_FRAME;
    scr_put(0, ROW_PATH, 40, len > 40 ? s + len - 40 : s);
    if (len > 40)
        scr_put(0, ROW_PATH, 2, "..");
}

static void __fastcall__ draw_row(unsigned i)
{
    byte y = ROW_LIST + (byte)(i - first);
    Entry *e;

    if (i >= count()) {
        scr_clear_rows(y, 1);
        return;
    }
    scr_rev = i == sel ? 0x80 : 0;
    if (screen == SCREEN_FAVS) {
        scr_color = COL_TEXT;
        scr_put(0, y, 40, fav_name(i));
    } else {
        e = entry(i);
        scr_color = kind_color[e->kind];
        scr_put(0, y, 31, show_name(e->name));
        scr_put(31, y, 6, e->kind == K_DIR || e->blocks == NO_BLOCKS
                          ? "" : utoa5(e->blocks));
        scr_put(37, y, 3, e->type);
    }
    scr_rev = 0;
}

static void draw_info(void)
{
    static char info[56];
    const char *s = "";
    byte len;

    if (screen == SCREEN_BROWSE) {
        if (loading && sel >= entry_count && sel) {
            strcpy(info, utoa5(entry_count - list_skip));
            strcat(info, " files, going to");
            strcat(info, utoa5(sel + 1));
        } else if (list_full || entry_first) {
            /* Not all in memory */
            strcpy(info, utoa5(sel + 1));
            strcat(info, " of");
            strcat(info, utoa5(entry_count));
            if (list_full || loading)
                strcat(info, "+");
        } else {
            strcpy(info, utoa5(entry_count));
            strcat(info, loading ? " files, loading..." : " files");
        }
        if (filter[0]) {
            strcat(info, "  /");
            strncat(info, filter, 12);
        }
        if (sel < entry_count)
            s = show_name(entry(sel)->name);
    } else {
        info[0] = 0;
        if (fav_count)
            s = fav_url((byte)sel);
    }
    scr_color = COL_FRAME;
    scr_put(0, ROW_INFO, 40, info);
    scr_color = COL_TEXT;
    len = strlen(s);
    scr_put(0, ROW_NAME, 40, s);
    if (len > 40)
        s += 40;
    else
        s = "";
    scr_put(0, ROW_NAME + 1, 40, s);
}

static void draw_help(void)
{
    scr_status(screen == SCREEN_FAVS
        ? "F1 help  A add  E edit  D del  F3 drive"
        : "F1 help  F3 reload  F5 fav  F7 home", COL_DIM);
    confirm = 0;
}

static void draw_list(void)
{
    byte i;

    for (i = 0; i < LIST_ROWS; ++i)
        draw_row(first + i);
    drawn_count = entry_count;
}

static void draw_all(void)
{
    draw_title();
    draw_path();
    draw_list();
    draw_info();
    draw_help();
}

static void busy(void)
{
    scr_status("Please wait...", COL_DIR);
}

/* Reason of the last error, as given by Meatloaf */
static void show_error(void)
{
    scr_status(status[0] ? status : "Error", COL_ERROR);
}

static byte __fastcall__ load_list(unsigned want);

/* Put the selected line in the middle */
static void set_first(void)
{
    unsigned from = screen == SCREEN_FAVS ? 0 : entry_first;

    first = sel - from > LIST_ROWS / 2 ? sel - LIST_ROWS / 2 : from;
}

static void __fastcall__ select(unsigned i)
{
    unsigned n = count();
    unsigned old = sel;

    if (sel >= n && i)          /* not here yet: only HOME */
        return;
    if (screen == SCREEN_BROWSE && i < entry_first) {
        busy();
        load_list(i);           /* not here anymore */
        return;
    }
    if (!n)
        return;
    if (i >= n)
        i = n - 1;
    sel = i;
    if (i < first || i >= first + LIST_ROWS) {
        /* Not line by line: redrawing it all is slow */
        set_first();
        draw_list();
    } else if (i != old) {
        draw_row(old);
        draw_row(i);
    }
    draw_info();
    if (confirm)
        draw_help();
}

/* ---- Moving around ----------------------------------------------------------- */

static void show_favs(void)
{
    list_close();
    loading = 0;
    filter[0] = 0;
    screen = SCREEN_FAVS;
    sel = fav_sel;
    if (sel >= fav_count)
        sel = fav_count ? fav_count - 1 : 0;
    first = sel >= LIST_ROWS ? sel - LIST_ROWS / 2 : 0;
    draw_all();
}

/* List path, the drive is already there. want is the line to select */
static byte __fastcall__ load_list(unsigned want)
{
    byte r;

    screen = SCREEN_BROWSE;
    sel = want;
    first = want < LIST_ROWS ? 0 : want - LIST_ROWS / 2;
    scan_path();
    list_clear(want > KEEP_LINES ? want - KEEP_LINES : 0);
    r = list_open();
    if (r) {
        list_clear(0);
        sel = first = 0;
    }
    loading = !r;
    draw_all();
    if (r)
        show_error();
    return r;
}

/* Move the drive to path from anywhere */
static byte cd_path(void)
{
    byte len = strlen(path);
    byte r = 0;

    if (is_web())
        return 0;
    if (path[0] == '/') {
        r = ml_cmd("cd", cd_root);
        if (r || len == 1)
            return r;
    }
    /* No slash at the end, unless it is all there is after the scheme */
    if (path[len - 2] != '/')
        path[len - 1] = 0;
    r = ml_cmd("cd", web_url(""));
    path[len - 1] = '/';
    return r;
}

/* Name of a file for a CD or a LOAD in the current directory of the drive */
static char * __fastcall__ drive_name(const char *name)
{
    /* Special as first character of a name: _ ^ $ # @ : */
    static const char special[] = {
        CH_LEFTARROW, CH_UPARROW, 0x24, 0x23, 0x40, 0x3A, 0
    };
    static char b[256];
    char *p = b;

    if (cont_kind == K_DISK) {
        /* These would be taken as separators: let the drive match any */
        strcpy(b, name);
        for (; *p; ++p)
            if (*p == ',' || *p == '/' || *p == ':')
                *p = '?';
    } else {
        if (!cont_pos && strchr(special, name[0])) {
            *p++ = '.';
            *p++ = '/';
        }
        strcpy(p, name);
    }
    return b;
}

static byte __fastcall__ cd_name(const char *name)
{
    return ml_cmd("cd", is_web() ? web_url(name) : drive_name(name));
}

/* Add a name to path */
static byte __fastcall__ push(const char *name)
{
    if (strlen(path) + strlen(name) + 1 > PATH_MAX) {
        strcpy(status, "Path too long");
        return 0;
    }
    strcat(path, name);
    strcat(path, "/");
    return 1;
}

/* Prepare the bar for a file of some blocks, or a count of kilobytes if the
   size is not known */
static void __fastcall__ draw_bar(unsigned blocks)
{
    static byte * const colors = (byte *)(0xD800 + ROW_STATUS * 40);

    /* The zeros stay black until the number gets there */
    scr_status("Loading                           000", COL_DIR);
    colors[34] = colors[35] = 0;
    scr_color = COL_DIR;
    if (blocks == NO_BLOCKS || blocks > 254) {
        scr_put(37, ROW_STATUS, 3, " KB");
        memset(bar_chars, 0x20, 4);
        bar_step = 1;
        bar_pages = 4;
        return;
    }
    scr_put(37, ROW_STATUS, 1, "%");
    memset((byte *)(0x0400 + ROW_STATUS * 40 + 8), 0x64, 25);
    if (cont_kind == K_DISK)
        blocks -= blocks >> 7;  /* 254 bytes each */
    else
        ++blocks;               /* rounded down */
    bar_step = 100;
    bar_pages = blocks ? blocks : 1;
}

/* Meatloaf gives the programs of a tape one at a time, but nothing on the
   cassette port. What most games have first is a small loader that reads the
   rest from there: it would wait forever. It starts by itself from low memory,
   or it is a few lines of BASIC. The other parts cannot start alone.
   0 if the program seems good */
static const char * __fastcall__ tape_problem(unsigned addr, unsigned blocks)
{
    if (addr < 0x0400 || (addr == 0x0801 && blocks <= 2))
        return "Needs a datasette. RETURN=load anyway";
    if (addr != 0x0801)
        return "Part of a tape. RETURN=load anyway";
    return 0;
}

/* The loader of launch.s can write to all the memory. The LOAD of the KERNAL
   writes to the registers of the hardware from $D000 on, serial bus included:
   the C64 would stop while it is loading */
#define END_FAST   0x100        /* pages */
#define END_KERNAL 0xD0
static const char too_big[] = "Too big for the C64. RETURN=load anyway";

static void __fastcall__ launch(const char *name, unsigned blocks)
{
    const char *problem = 0;
    byte check = cont_tape && !confirm;
    unsigned addr;
    unsigned pages;
    char type[4];
    byte is_crt;                /* it goes to a cartridge, not to the memory */
    byte low = 0;               /* loads over the fast loader: KERNAL LOAD */

    classify_name(name, type);
    is_crt = memcmp(type, "crt", 3) == 0;
    scr_clear_rows(ROW_INFO, 4);
    scr_color = COL_TEXT;
    scr_put(0, ROW_NAME, 40, show_name(name));
    scr_status("Loading...", COL_DIR);
    list_close();
    loading = 0;

    if (is_web()) {
        /* For the progress bar */
        if (blocks == NO_BLOCKS && fast_drive && !is_crt)
            blocks = web_size(name);
        name = web_url(name);
    } else {
        if (!cont_pos && strchr(name, ',')) {
            /* A comma ends the name in an OPEN but not in a CD */
            if (cd_name(name)) {
                draw_info();
                show_error();
                return;
            }
            name = "*";
        } else {
            name = drive_name(name);
        }
    }
    /* For sure not less than this: blocks are rounded up, 254 bytes on a disk */
    pages = 0;
    if (!confirm && !is_crt && blocks && blocks != NO_BLOCKS) {
        pages = blocks - 1;
        if (cont_kind == K_DISK)
            pages -= blocks >> 6;
    }
    if (!fast_drive && pages > END_KERNAL)
        problem = too_big;
    if (!problem && (fast_drive || check)) {
        if (resident && fast_drive)
            resident_copy(dev);
        if (cbm_open(LFN_DATA, dev, 0, name) == 0) {
            io_talk(dev, 0);
            addr = io_get();
            addr |= (unsigned)io_get() << 8;
            if (cbm_k_readst() == 0) {
                if (check)
                    problem = tape_problem(addr, blocks);
                if (!problem && pages) {
                    if (pages + (addr >> 8) > END_FAST)
                        problem = too_big;
                }
                /* Over the KERNAL variables or the stack, where the fast
                   loader runs: often a program that starts itself from the
                   stack when the LOAD returns. The LOAD of the KERNAL, as with
                   LOAD"",8,1, is what it expects */
                if (!problem && addr < 0x02A7)
                    low = 1;
                else if (!problem && io_fast) {
                    draw_bar(blocks);
                    joy_off();
                    launch_fast(addr);
                }
            }
            io_untalk();
        }
        cbm_k_close(LFN_DATA);
    }
    if (problem) {
        draw_all();
        scr_status(problem, COL_ERROR);
        confirm = 1;
        return;
    }
    if (!fast_drive || low) {
        launch_low = low;
        joy_off();
        launch_load(dev, name);
        joy_on();
    }

    /* Still here: it failed */
    scr_init();
    ml_status(dev);
    draw_all();
    show_error();
}

static void __fastcall__ open_url(const char *url)
{
    char type[4];
    char *p;
    byte len;

    strcpy(path, url);
    len = strlen(path);
    depth = 0;
    filter[0] = 0;

    /* A program: run it from its directory. The host is not a file name */
    p = strrchr(path, '/');
    if (p && p > path && p[1] && p[-1] != '/' &&
        classify_name(p + 1, type) == K_RUN) {
        strcpy(edit_url, p + 1);
        p[1] = 0;
        scan_path();
        root_len = strlen(path);
        busy();
        if (cd_path())
            show_error();
        else {
            list_clear(0);
            sel = first = 0;
            screen = SCREEN_BROWSE;
            launch(edit_url, NO_BLOCKS);
            load_list(0);
            show_error();
        }
        return;
    }

    if (path[len - 1] != '/')
        strcat(path, "/");
    root_len = strlen(path);
    scan_path();
    busy();
    if (cd_path()) {
        show_error();
        return;
    }
    load_list(0);
}

static void enter(void)
{
    Entry *e = entry(sel);
    byte len = strlen(path);
    byte r = 0;

    list_close();
    loading = 0;
    busy();
    if (!is_web() || e->kind != K_DIR) {
        if (e->kind == K_LINK && is_web()) {
            /* Followed only by a relative CD */
            r = ml_cmd("cd", web_url(""));
            if (!r)
                r = ml_cmd("cd", e->name);
        } else {
            r = cd_name(e->name);
        }
        if (!r && e->kind == K_LINK) {
            /* Meatloaf followed the link: ask where we are */
            ml_cmd("pwd", "");
            strcpy(edit_url, "");
            if (strlen(status) <= FAV_URL_MAX && status[0])
                strcpy(edit_url, status);
            if (edit_url[0]) {
                open_url(edit_url);
                return;
            }
            r = 1;
        }
    }
    if (r || !push(e->name)) {
        path[len] = 0;
        draw_info();
        show_error();
        return;
    }
    if (depth < MAX_DEPTH)
        saved_sel[depth] = sel;
    ++depth;
    filter[0] = 0;
    load_list(0);
}

static void go_up(void)
{
    byte len = strlen(path);
    byte r = 0;

    if (len <= root_len) {
        show_favs();
        return;
    }
    list_close();
    loading = 0;
    busy();
    path[len - 1] = 0;
    strrchr(path, '/')[1] = 0;
    scan_path();
    if (!is_web())
        r = ml_cmd("cd", path[1] ? cd_parent : cd_root);
    if (depth)
        --depth;
    filter[0] = 0;
    if (r) {
        r = cd_path();          /* try with the complete path */
        if (r) {
            show_favs();
            show_error();
            return;
        }
    }
    load_list(depth < MAX_DEPTH ? saved_sel[depth] : 0);
}

/* RETURN on a file, or SHIFT+RETURN (run) */
static void __fastcall__ activate(byte run)
{
    Entry *e;
    byte kind;

    if (sel >= count())
        return;
    if (screen == SCREEN_FAVS) {
        fav_sel = sel;
        open_url(fav_url((byte)sel));
        return;
    }
    e = entry(sel);
    kind = e->kind;
    if (kind == K_RUN) {
        launch(e->name, e->blocks);
    } else if (kind == K_OTHER) {
        if (confirm) {
            launch(e->name, e->blocks);
        } else {
            scr_status("Not a known program: again to load it", COL_ERROR);
            confirm = 1;
        }
    } else {
        enter();
        if (run && kind == K_DISK && loading) {
            while (loading && !entry_count)     /* the first is the one of * */
                loading = list_step();
            launch("*", entry_count ? entry(0)->blocks : NO_BLOCKS);
        }
    }
}

/* ---- Favorites ------------------------------------------------------------------ */

static void save_favs(void)
{
    byte r;

    busy();
    r = fav_save();
    if (screen == SCREEN_FAVS) {
        if (sel >= fav_count)
            sel = fav_count ? fav_count - 1 : 0;
        if (first > sel)
            first = 0;
    }
    draw_all();
    if (r)
        show_error();
}

/* Ask name and URL and add them. 0 if canceled */
static byte edit_fav(void)
{
    if (scr_input("Address:", edit_url, FAV_URL_MAX, 1) && edit_url[0] &&
        scr_input("Name:", edit_name, FAV_NAME_MAX, 0)) {
        if (!edit_name[0])
            strncat(edit_name, edit_url, FAV_NAME_MAX);
        return 1;
    }
    draw_all();
    return 0;
}

/* Saving favorites that were not read would lose the ones in the file */
static byte favs_ready(void)
{
    if (!fav_read)
        scr_status("Favorites not read: F7 F3 to try again", COL_ERROR);
    return fav_read;
}

/* 1 if the file was written: the drive is not where it was */
static byte __fastcall__ add_fav(const char *url)
{
    if (!favs_ready())
        return 0;
    if (url != edit_url)
        strcpy(edit_url, url);
    edit_name[0] = 0;
    if (!edit_fav())
        return 0;
    if (!fav_add(edit_name, edit_url)) {
        draw_all();
        scr_status("Too many favorites", COL_ERROR);
        return 0;
    }
    if (screen == SCREEN_FAVS)
        sel = fav_count - 1;
    if (sel >= first + LIST_ROWS)
        first = sel - LIST_ROWS + 1;
    save_favs();
    return 1;
}

static void change_fav(void)
{
    static char old_name[FAV_NAME_MAX + 1];
    byte i = sel;
    byte n;

    if (!fav_count || !favs_ready())
        return;
    strcpy(edit_name, fav_name(i));
    strcpy(edit_url, fav_url(i));
    if (!edit_fav())
        return;
    /* Out and in again, then turn the list to keep the order */
    fav_delete(i);
    fav_add(edit_name, edit_url);
    for (n = fav_count - 1 - i; n; --n) {
        strcpy(old_name, fav_name(i));
        strcpy(edit_url, fav_url(i));
        fav_delete(i);
        fav_add(old_name, edit_url);
    }
    save_favs();
}

static void no_drive(void)
{
    fav_count = 0;
    fav_read = 0;
    show_favs();
    scr_status("No drive found: F3 to try again", COL_ERROR);
}

static void next_drive(void)
{
    byte d = dev;
    byte tries = 8;             /* all of them, the current one is the last */

    busy();
    do {
        if (!tries--) {
            no_drive();
            return;
        }
        d = d == 15 ? 8 : d + 1;
    } while (!ml_probe(d));
    dev = d;
    fav_load();
    fav_sel = 0;
    show_favs();
    favs_ready();
}

/* ---- Main ------------------------------------------------------------------------- */

/* Jump to the next line that starts with a character */
static void __fastcall__ jump_to(char c)
{
    unsigned n = count();
    unsigned i = sel;
    unsigned from = screen == SCREEN_FAVS ? 0 : entry_first;
    unsigned left = n - from;
    const char *s;
    char k;

    if (sel >= n)
        return;
    while (left--) {
        if (++i >= n)
            i = from;
        s = screen == SCREEN_FAVS ? fav_name(i) : show_name(entry(i)->name);
        k = *s;
        if ((byte)k >= 0xC1 && (byte)k <= 0xDA)
            k -= 0x80;
        if (k == c) {
            select(i);
            return;
        }
    }
}

static byte __fastcall__ favs_key(byte k)
{
    if (confirm) {              /* D was pressed: any other key is a no */
        if (k == 'd') {
            fav_delete((byte)sel);
            save_favs();
        } else {
            draw_help();
        }
        return 1;
    }
    if (k == 'd' && fav_count) {
        if (!favs_ready())
            return 1;
        scr_status("Delete it?   D=yes   RUN/STOP=no", COL_ERROR);
        confirm = 1;
        return 1;
    }
    switch (k) {
    case 'a':
        add_fav("http://");
        return 1;
    case 'e':
        change_fav();
        return 1;
    case KEY_F3:
        next_drive();
        return 1;
    }
    return 0;
}

/* The selected line will not come: go to the last one, or list it all again if
   nothing was kept */
static void select_last(void)
{
    if (entry_count == entry_first) {
        if (sel)
            load_list(0);
        return;
    }
    sel = entry_count - 1;
    if (sel < first || sel >= first + LIST_ROWS)
        set_first();
    draw_list();
    draw_info();
}

/* If the memory is full, make room while the cursor goes down */
static void go_on(void)
{
    byte r;

    if (screen != SCREEN_BROWSE || loading)
        return;
    r = list_next(sel);
    if (r == NEXT_OK)
        loading = 1;
    else if (r == NEXT_ERROR)
        show_error();
}

static byte __fastcall__ browse_key(byte k)
{
    byte len;

    switch (k) {
    case CH_LEFTARROW:
    case KEY_DEL:
        go_up();
        return 1;
    case KEY_STOP:
        if (loading) {          /* keep what is already here */
            list_close();
            loading = 0;
            if (sel >= entry_count)
                select_last();
            else
                draw_info();
        }
        return 1;
    case KEY_SH_RETURN:
        activate(1);
        return 1;
    case KEY_F3:
        busy();
        load_list(sel);
        return 1;
    case KEY_F5:
        if (!favs_ready())
            return 1;
        list_close();
        loading = 0;
        len = strlen(path);
        if (len > FAV_URL_MAX) {
            scr_status("Path too long", COL_ERROR);
            return 1;
        }
        strcpy(edit_url, path);
        if (len > 1 && path[len - 2] != '/')
            edit_url[len - 1] = 0;
        if (add_fav(edit_url))
            cd_path();
        return 1;
    case KEY_F7:
        show_favs();
        return 1;
    case '/':
        list_close();
        loading = 0;
        if (scr_input("Show only names with:", filter, 16, 0)) {
            busy();
            load_list(0);
        } else {
            draw_all();
        }
        return 1;
    }
    return 0;
}

/* All the keys, on a screen of its own. A directory that is loading waits */
static void show_help(void)
{
    /* One string for each row from the second, "" is an empty row. A row that
       does not start with a space is a title */
    static const char * const help[] = {
        "Everywhere",
        " CRSR HOME CLR   move, right/left: page",
        " RETURN          open or run",
        " F6              fast LOAD for all files",
        " F7  F8          favorites, C64 BASIC",
        "",
        "Favorites",
        " A  E  D         add, edit, delete",
        " F3              next drive",
        "",
        "Directories",
        " DEL             parent directory",
        " letter          next name with it",
        " /               find: show only some",
        " SHIFT+RETURN    run a disk image",
        " F3              reload",
        " F5              add to the favorites",
        " RUN/STOP        stop loading",
        "",
        "Joystick (port 1 or 2)",
        " fire            open or run",
        " fire + left     parent directory"
    };
    byte i;

    draw_title();
    scr_clear_rows(1, 24);
    for (i = 0; i < sizeof(help) / sizeof(help[0]); ++i) {
        scr_color = help[i][0] == ' ' ? COL_TEXT : COL_DIR;
        scr_put(0, i + 1, 40, help[i]);
    }
    scr_color = COL_DIM;
    if (version[0]) {
        scr_put(0, 23, 8, "Version");
        scr_put(8, 23, 32, version);
    }
    scr_status("Press a key", COL_DIM);
    scr_color = COL_FRAME;
    scr_put(16, ROW_STATUS, 24, "(c) 2026 Gennaro Tortone");
    while (!cbm_k_getin()) ;
    scr_clear_rows(1, 24);
    draw_all();
}

/* Back to BASIC with a RESET: this program is not in memory for it anymore. The
   cartridge is already off, and the drive stays in its directory */
static void quit(void)
{
    list_close();
    joy_off();
    POKE(0x8004, 0);            /* never taken for the "CBM80" of a cartridge */
    __asm__("jmp $FCE2");
}

/* The programs loaded from now on do all their LOADs with JiffyDOS, or not */
static void toggle_resident(void)
{
    if (!fast_drive && !resident) {
        scr_status("The drive has no JiffyDOS", COL_ERROR);
        return;
    }
    resident ^= 1;
    draw_title();
    scr_status(resident ? "Fast LOAD for all files, F6=off"
                        : "Fast LOAD only for the first file", COL_DIR);
}

static void __fastcall__ handle_key(byte k)
{
    byte done;

    if (k == KEY_F1 && !(confirm && screen == SCREEN_FAVS)) {
        show_help();
        return;
    }

    /* Not a ?: in the if: cc65 up to 2.19 tests the wrong flags */
    if (screen == SCREEN_FAVS)
        done = favs_key(k);
    else
        done = browse_key(k);
    if (done)
        return;
    switch (k) {
    case KEY_RETURN:
        activate(0);
        break;
    case KEY_UP:
        if (sel)
            select(sel - 1);
        break;
    case KEY_DOWN:
        select(sel + 1);
        break;
    case KEY_LEFT:
        select(sel > LIST_ROWS ? sel - LIST_ROWS : 0);
        break;
    case KEY_RIGHT:
        select(sel + LIST_ROWS);
        break;
    case KEY_HOME:
        select(0);
        break;
    case KEY_CLR:
        select(count() - 1);
        break;
    case KEY_F6:
        toggle_resident();
        break;
    case KEY_F8:
        quit();
        break;
    default:
        if (k > ' ' && k < 0x60)
            jump_to(k);
    }
}

/* Load some more of the directory and show it */
static void load_more(void)
{
    static byte tick;
    byte old_loading = loading;

    loading = list_step();
    if (list_skip && (++tick & 3) == 0)
        draw_info();
    while (entry_count != drawn_count) {
        if (drawn_count >= first && drawn_count < first + LIST_ROWS)
            draw_row(drawn_count);
        ++drawn_count;
        if (drawn_count == 1 || (drawn_count & 15) == 0)
            draw_info();
    }
    if (!loading)
        go_on();
    if (old_loading && !loading) {
        if (sel >= entry_count && sel) {
            select_last();
            return;
        }
        draw_info();
        if (!entry_count)
            scr_status(filter[0] ? "No matching files" : "No files here",
                       COL_ERROR);
    }
}

void main(void)
{
    byte k;

    scr_init();
    joy_on();
    list_init();
    draw_title();
    busy();
    if (!ml_find()) {
        no_drive();
    } else {
        fav_load();
        show_favs();
        favs_ready();
    }

    for (;;) {
        if (loading)
            load_more();
        k = cbm_k_getin();
        if (k) {
            handle_key(k);
            go_on();
        }
    }
}
