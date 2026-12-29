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

needs [cc65](https://cc65.github.io) and python3. The version shown in the title
and in the help (F1) is the git tag; without git use `make VERSION=v1.1`. It gives:

- `mll64.prg`: copy it to the Meatloaf flash or SD, then `LOAD"MLL64.PRG",8` and `RUN`.
  It is compressed, to load in less time
- `mll64.crt`: Magic Desk cartridge (type 19). It copies the launcher to RAM and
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
| F6 (SHIFT + F5) | [fast LOAD](#games-with-more-files) on or off | fast LOAD on or off |
| F7 | | back to the favorites |
| F8 (SHIFT + F7) | exit to BASIC | exit to BASIC |
| / | | show only names with a text |
| RUN/STOP | | stop loading the directory |

A directory can have more files than the memory can hold (500-900, it depends on
the names): `812 of 1300+` means that there are others after the 1300 read so far.
They are read while the cursor goes down, in place of the first ones. Going back
to those, or into the directory again, takes longer because Meatloaf can only
send the list from the beginning: HOME or RUN/STOP give up and show the first
files. CLR goes to the last file read so far, letters look only in the files in
memory and `/` in the whole directory.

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

**JSON of nginx** (`autoindex_format json`), with names as they are and the size of
the files: see the [example](#nginx-http-and-https).

## Sharing your files

Some ways to put a directory with PRG and CRT files on the network from a Linux
machine. In the examples the files are in `/srv/c64`, the address of the machine
is `192.168.1.10` and its public name, where a certificate is needed, is
`c64.example.com`.

| Server | Address in the launcher |
|---|---|
| nginx | `http://192.168.1.10:8080` `https://c64.example.com` |
| rclone | `dav://192.168.1.10:8081` `davs://c64.example.com:8443` |
| rclone | `ftp://192.168.1.10:2121` `sftp://c64:secret@192.168.1.10:2022` |
| tnfsd | `tnfs://192.168.1.10` |

With `https://` and `davs://` use a certificate from a known authority,
like the one of [Let's Encrypt](#certificate): Meatloaf refuses self-signed ones.
With `https://` the name in the address must also be the one in the certificate, so
an IP address does not work.

The examples without a password are for the home network only.

### nginx: HTTP and HTTPS

In `/etc/nginx/conf.d/c64.conf`:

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

For HTTPS, once there is a [certificate](#certificate), add:

```nginx
server {
    listen 443 ssl;
    server_name c64.example.com;
    ssl_certificate     /etc/ssl/c64/cert.pem;
    ssl_certificate_key /etc/ssl/c64/key.pem;

    root /srv/c64;
    default_type application/octet-stream;

    location / {
        autoindex on;
        autoindex_format json;
    }
}
```

Then check and reload:

    sudo nginx -t && sudo systemctl reload nginx

### rclone: WebDAV, FTP and SFTP

[rclone](https://rclone.org) serves a local directory, or any cloud storage it is
configured for (`remote:path` in place of `/srv/c64`), without other setup.

WebDAV:

    rclone serve webdav /srv/c64 --addr :8081 --read-only

WebDAV over HTTPS, with a password:

    rclone serve webdav /srv/c64 --addr :8443 --read-only \
        --user c64 --pass secret \
        --cert /etc/ssl/c64/cert.pem --key /etc/ssl/c64/key.pem

The address is then `davs://c64:secret@c64.example.com:8443`.

FTP:

    rclone serve ftp /srv/c64 --addr :2121 --passive-port 30000-30100 --read-only

If there is a firewall open the passive ports too.

SFTP, that is encrypted and needs no certificate:

    rclone serve sftp /srv/c64 --addr :2022 --read-only --user c64 --pass secret

The address is `sftp://c64:secret@192.168.1.10:2022`.

### tnfsd: TNFS

Get [tnfsd](https://github.com/FujiNetWIFI/tnfsd) from its
[releases](https://github.com/FujiNetWIFI/tnfsd/releases), or build it (on Debian and
Ubuntu it needs `build-essential` and `xa65`):

    git clone https://github.com/FujiNetWIFI/tnfsd
    cd tnfsd/src
    make OS=LINUX

Then, `-r` is for read-only:

    ../bin/tnfsd -r /srv/c64

It uses port 16384, TCP and UDP. TNFS has no encryption: keep it in the home
network, or share only what can be public.

### Certificate

[acme.sh](https://github.com/acmesh-official/acme.sh) gets a free certificate from
[Let's Encrypt](https://letsencrypt.org) and renews it. A domain name is needed.
As root:

    curl https://get.acme.sh | sh -s email=me@example.com
    . ~/.acme.sh/acme.sh.env
    acme.sh --set-default-ca --server letsencrypt

Then ask for the certificate, in one of these two ways:

- the machine can be reached from the Internet on port 80, where nginx has a
  `server` with `server_name c64.example.com`:

      acme.sh --issue --nginx -d c64.example.com --keylength ec-256

- the machine is only in the home network: the proof is a DNS record, that acme.sh
  writes with the API of the [DNS provider](https://github.com/acmesh-official/acme.sh/wiki/dnsapi).
  With Cloudflare:

      export CF_Token="..." CF_Account_ID="..."
      acme.sh --issue --dns dns_cf -d c64.example.com --keylength ec-256

  The name can point to the local address, `192.168.1.10`.

Last, copy it where the servers read it. acme.sh does it again, with the reload,
at each renewal:

    mkdir -p /etc/ssl/c64
    acme.sh --install-cert -d c64.example.com --ecc \
        --key-file /etc/ssl/c64/key.pem \
        --fullchain-file /etc/ssl/c64/cert.pem \
        --reloadcmd "systemctl reload nginx"

rclone has to be started again to use a new certificate, and the user that runs it
must be able to read `key.pem`.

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
goes at the speed of the KERNAL, or of its own fast loader, unless F6 is used.

### Games with more files

F6 switches on the fast LOAD for all the files, until F6 again or a reset: `fast`
is shown in the title. A small routine stays in the memory of the C64 and takes
the place of the LOAD of the KERNAL, so a game that starts with a short program
loads the rest with JiffyDOS too.

The routine is in $0293-$02A0, $02A7-$02FF and in the cassette buffer
($0334-$03FF), the only memory that is free on most programs. Many compressed
games use the cassette buffer while they unpack: the routine checks itself at
each LOAD and, if it was overwritten, leaves the LOAD to the KERNAL, slower. Only
if a game uses $0293-$02B1 it stops: switch it off and start it again. It changes nothing for programs that have
their own fast loader, that do not use the LOAD of the KERNAL, or that load below
$0801 when started. During a LOAD the sprites are not shown and RUN/STOP does not
work.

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
- With JiffyDOS programs can use the memory from $02A7 to $FFFF, and start by
  themselves from the vectors they load (see F6 for the exception). Without it they cannot load over
  $0334-$03FB, where the loader is, nor go over $CFFF (about 200 blocks from
  $0801): the LOAD of the KERNAL would write to the registers of the hardware,
  serial bus included. The launcher tells when a program is too big.
- A `.tap` shows one program at a time: F3 for the next one. Meatloaf gives the
  programs but nothing on the cassette port, so games with their own tape loader
  cannot work: the launcher tells when a program looks like one (it loads below
  $0400 or it is very short) or like one of the other parts (not a BASIC
  program). RETURN again loads it anyway.

## License

Copyright (c) 2026 Gennaro Tortone

MIT, see [LICENSE](LICENSE).
