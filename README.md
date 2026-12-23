# Meatloaf Launcher

A browser and program launcher for the Commodore 64 with a
[Meatloaf](https://github.com/idolpx/meatloaf) drive. Keep a list of favorite
addresses, browse them, enter disk images and archives, run programs.

| | |
|:---:|:---:|
| ![Favorites](images/favorites.png)<br>Favorites | ![Browser](images/browser.png)<br>A directory |
| ![Loading](images/loading.png)<br>Loading a program | ![Help](images/help.png)<br>Help (F1) |

## Build

    make

needs [cc65](https://cc65.github.io) and python3, and gives:

- `mll64.prg`: copy it to the Meatloaf flash or SD, then `LOAD"MLL64.PRG",8` and `RUN`
- `mll64.crt`: Magic Desk cartridge (type 19). It copies the PRG to RAM and
  switches itself off, so it can start other programs

## Addresses

| Address | Listed with |
|---|---|
| `/`, `/sd/...`, `mdns://` | `$` of the drive |
| `tnfs://` `ftp://` `smb://` `nfs://` `sftp://` `afp://` ... | `$` of the drive |
| `http://` `https://` | a [Meatloaf server or JSON](#web-servers) from the server |
| `dav://` `davs://` | WebDAV over http/https: PROPFIND from the network device (16) |

User and password go in the address: `ftp://user:password@host/dir`.

An address can also be a disk image or a program: a program is started at once.

## Keys

| Key | Favorites | Browser |
|---|---|---|
| F1 | help | help |
| CRSR, HOME, CLR | move | move (left/right: page) |
| RETURN | open | open or run |
| letter | | next name with that initial |
| DEL, left arrow | | parent directory |
| A / E / D | add / edit / delete | |
| SHIFT + RETURN | | run (disk image: first program) |
| F3 | next drive | reload |
| F5 | | add this directory to the favorites |
| F7 | | back to the favorites |
| / | | show only names with a text |
| RUN/STOP | | stop loading the directory |

D asks before deleting: D again to do it, RUN/STOP or any other key to go back.

Joystick, in port 1 or 2: up and down move, left and right change page, fire
(when released) = RETURN, fire + left = parent directory. While an address is
edited left and right move the cursor, fire + left deletes.

When typing an address F3 changes the scheme, the left arrow key types `_` and
SHIFT + up arrow types `~`.

Favorites are saved in `/launcher.cfg` on the Meatloaf flash, a text file with
one `name|address` per line. If the file could not be read (no drive, or an error)
favorites cannot be changed until F3 reads it, so that nothing in it is lost.

## Web servers

Every web server has its own page for the files of a directory, so the launcher
does not read those pages (HTML). The server has to give one of these two lists:

**Meatloaf server**: Apache or IIS with the PHP script of Meatloaf, see
[Meatloaf Server Setup](https://github.com/idolpx/meatloaf/wiki/Meatloaf-Server-Setup-and-Configuation).
The names of files and directories must be lowercase: the script does not tell
if they are not.

**JSON of nginx**, with names as they are and the size of the files:

```nginx
server {
    listen 8080;
    root /srv/c64;
    default_type application/octet-stream;

    location / {
        autoindex on;
        autoindex_format json;
    }
}
```

In a directory with an `index.html` nginx gives that page, not the list.

## Fast loading

Directories and programs are read with the JiffyDOS protocol, both from the PRG
and from the CRT. Nothing has to be installed in the C64: the launcher has its
own receiver, and the drive tells if it knows the protocol. If it does not (or
if it was disabled with the command `EJ-`) the normal KERNAL routines are used.

While a program is loading a bar shows how much is done. On `http://` the size of
the file is asked to the server (HEAD request) before loading it. If the size is
not known or the file is over 63 KB the kilobytes are counted instead. There is no bar with the KERNAL routines, nor
while Meatloaf sends a CRT to a cartridge.

Only the program started by the launcher is loaded this way. What it loads later
goes at the speed of the KERNAL, or of its own fast loader.

## Limits

- Paths up to 250 characters, addresses of favorites up to 200, 60 favorites.
- Very long directories stop when the memory is full: use `/`.
- `http://` works only with the servers above: an ordinary web site gives no
  files, but a program or a disk image can be opened with its full address.
- For `dav://` Meatloaf uses the `displayname` property: servers that do not send
  it give an empty list.
- Directories with characters outside ASCII cannot be entered (except on web
  servers): Meatloaf shows them as `xn--...`.
- A program is loaded where the file says and started with RUN if it is at
  $0801. Otherwise it is left in memory at the READY prompt, for a SYS.
- Programs that load over $0334-$03FB, where the loader is, cannot be started.

## License

Copyright (c) 2026 Gennaro Tortone

MIT, see [LICENSE](LICENSE).
