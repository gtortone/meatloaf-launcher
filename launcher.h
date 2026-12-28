/* Copyright (c) 2026 Gennaro Tortone
 * SPDX-License-Identifier: MIT */

/*
 * Meatloaf Launcher for the Commodore 64
 *
 * Text is kept in PETSCII everywhere in RAM: it is what the keyboard gives and
 * what Meatloaf sends and expects on the bus (it maps PETSCII <-> UTF-8 itself).
 * Only what comes straight from a server (JSON, PROPFIND) and the config file
 * are ASCII, converted by asc2pet() / pet2asc().
 */
#ifndef LAUNCHER_H
#define LAUNCHER_H

typedef unsigned char byte;

/* cc65 translates literals to PETSCII and turns '_' into $A4. Up to 2.19 it
   translates \x escapes in strings too: use numbers, and arrays for strings */
#define CH_LEFTARROW  0x5F      /* left arrow key, '_' for Meatloaf */
#define CH_UPARROW    0x5E      /* up arrow key, '^' for Meatloaf */

#define KEY_STOP      0x03
#define KEY_RETURN    0x0D
#define KEY_DOWN      0x11
#define KEY_HOME      0x13
#define KEY_DEL       0x14
#define KEY_RIGHT     0x1D
#define KEY_F1        0x85
#define KEY_SH_RETURN 0x8D
#define KEY_F3        0x86
#define KEY_F5        0x87
#define KEY_F6        0x8B
#define KEY_F7        0x88
#define KEY_F8        0x8C
#define KEY_UP        0x91
#define KEY_CLR       0x93
#define KEY_LEFT      0x9D

/* Logical files */
#define LFN_DATA      2
#define LFN_CMD       15

/* Meatloaf N: network device, used for WebDAV listings */
#define DEV_NETWORK   16

/* ---- screen.c ------------------------------------------------------------ */

#define COL_FRAME     14        /* light blue */
#define COL_TEXT      15        /* light grey */
#define COL_DIM       12        /* grey */
#define COL_DIR       7         /* yellow */
#define COL_IMAGE     3         /* cyan */
#define COL_RUN       13        /* light green */
#define COL_ERROR     10        /* light red */

#define ROW_TITLE     0
#define ROW_PATH      1
#define ROW_LIST      2
#define LIST_ROWS     19
#define ROW_INFO      21
#define ROW_NAME      22        /* two rows */
#define ROW_STATUS    24

void scr_init(void);
/* Write s padded with spaces to width w; rev is 0x00 or 0x80 */
void __fastcall__ scr_put(byte x, byte y, byte w, const char *s);
extern byte scr_color, scr_rev;
void __fastcall__ scr_clear_rows(byte y, byte n);
void __fastcall__ scr_status(const char *s, byte color);
/* Edit buf (max characters). Returns 1 on RETURN, 0 on RUN/STOP.
   With is_url set, F3 cycles the URL scheme */
byte scr_input(const char *prompt, char *buf, byte max, byte is_url);
char *utoa5(unsigned v);        /* right aligned in 5 characters */

/* ---- joystick.s ---------------------------------------------------------- */

/* Both joysticks arrive as keys. They need an interrupt handler: switch it off
   before the memory of the launcher is overwritten */
void joy_on(void);
void joy_off(void);

/* ---- meatloaf.c ---------------------------------------------------------- */

extern byte dev;                /* current drive */
extern byte fast_drive;         /* the drive has JiffyDOS */
extern char status[256];        /* last status read, without the CR */
extern const char cd_parent[];  /* arguments of CD */
extern const char cd_root[];

char __fastcall__ asc2pet(char c);
char __fastcall__ pet2asc(char c);
/* Send a+b on the command channel and read the status. Returns the DOS error
   code (0 = ok; codes below 20 are not errors and return 0), 255 if there is no
   device. The reply of commands like PWD is left in status */
byte __fastcall__ ml_cmd(const char *a, const char *b);
byte __fastcall__ ml_status(byte d);
byte __fastcall__ ml_probe(byte d);
byte ml_find(void);             /* set dev to the first drive answering */

/* ---- listing.c ----------------------------------------------------------- */

enum { K_DIR, K_DISK, K_ARCHIVE, K_LINK, K_RUN, K_OTHER };

#define NO_BLOCKS     0xFFFFu

typedef struct {
    unsigned blocks;
    byte     kind;
    char     type[4];
    char     name[1];           /* as Meatloaf wants it back; URL encoded on web */
} Entry;

/* Lines are counted from the beginning of the directory, but only the ones from
   entry_first to entry_count - 1 are in memory */
extern Entry **entries;         /* grows down: use entry(i) */
#define entry(i) (entries[-1 - (int)((i) - entry_first)])
extern unsigned entry_first;
extern unsigned entry_count;
extern unsigned list_skip;      /* lines still to read again, up to entry_count */
extern byte list_full;          /* there is more, but no room: see list_next() */
extern char filter[17];

extern char path[256];          /* always ends with '/' */
extern byte cont_pos;           /* offset in path of the outermost disk image or
                                   archive, 0 if not inside one */
extern byte cont_kind;          /* K_DISK or K_ARCHIVE, the innermost */
extern byte cont_tape;          /* it is a tape */

void list_init(void);
byte __fastcall__ classify_name(const char *name, char *type);
void scan_path(void);           /* set cont_pos and cont_kind from path */
byte is_web_url(void);          /* path is http, https, dav or davs */
byte is_web(void);              /* listed by the launcher, not by the drive */
/* path (dav:// changed to http://) + name into web_buf */
char * __fastcall__ web_url(const char *name);
/* Name to show on screen: %xx decoded on web */
/* names.s: ASCII name to PETSCII, with %xx where needed. 0 if too long */
byte __fastcall__ url_escape(char *s, byte all);
char * __fastcall__ show_name(const char *name);

unsigned __fastcall__ web_size(const char *name);

void __fastcall__ list_clear(unsigned start);   /* the first line to keep */
/* Read from entry_count on. 0 if ok, else status has the reason */
byte list_open(void);
byte list_step(void);           /* load a bit more; 0 when the list is complete */
void list_close(void);
/* When full and the line sel is in the second half of the memory, forget the
   oldest lines and go on reading. Returns NEXT_... */
enum { NEXT_NO, NEXT_OK, NEXT_ERROR };
byte __fastcall__ list_next(unsigned sel);

/* ---- favs.c -------------------------------------------------------------- */

#define FAV_NAME_MAX  30
#define FAV_URL_MAX   200

extern byte fav_count;
extern byte fav_read;           /* 0: not all in memory, do not save them */
char * __fastcall__ fav_name(byte i);
char * __fastcall__ fav_url(byte i);
byte __fastcall__ fav_add(const char *name, const char *url);
void __fastcall__ fav_delete(byte i);
void fav_load(void);
byte fav_save(void);            /* 0 if ok. Leaves the drive in "/" */

/* ---- fastio.s ------------------------------------------------------------ */

/* Reading from an open file, with JiffyDOS if the drive has it. The status is
   the one of the KERNAL, cbm_k_readst() */
extern byte io_fast;            /* set by io_talk: JiffyDOS found */
void __fastcall__ io_talk(byte d, byte sa);
byte io_get(void);
void __fastcall__ io_skip(byte c);       /* read up to c, or to the end */
extern char io_row[256];
byte io_line(void);             /* a row in io_row, without the spaces at the end */
void io_untalk(void);

/* ---- launch.s ------------------------------------------------------------ */

/* LOAD name,d,1 and RUN it. Returns only if the LOAD fails */
byte __fastcall__ launch_load(byte d, const char *name);
/* Set before launch_load for a program that loads below $02A7, over the stack
   or the KERNAL variables: the screen and BASIC are set up before the LOAD, as
   the program can take over while it loads, and not touched after it */
extern byte launch_low;
/* The same for a file already open as LFN_DATA, with JiffyDOS active and the
   load address already read. Never returns */
void __fastcall__ launch_fast(unsigned addr);
/* The programs started by launch_fast load their other files with JiffyDOS too,
   if set. Call resident_copy before opening the file */
extern byte resident;
void __fastcall__ resident_copy(byte d);        /* resident.s */
/* Progress bar of launch_fast, in the last row: every page loaded it goes on by
   bar_step / bar_pages */
extern byte bar_step, bar_pages;
extern byte bar_chars[4];       /* screen codes of 2, 4, 6 and 8 pixels */

#endif
