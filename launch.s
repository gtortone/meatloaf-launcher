; Copyright (c) 2026 Gennaro Tortone
; SPDX-License-Identifier: MIT

; LOAD a program and RUN it as BASIC would do.
;
; The LOAD overwrites the launcher, so it is done from the cassette buffer, or
; from the stack with JiffyDOS: some programs load over the cassette buffer.
; If nothing was loaded yet (file not found...) the launcher is still there and
; gets control back.

        .export         _launch_load, _launch_fast, _launch_low
        .export         _bar_step, _bar_pages, _bar_chars
        .import         popa
        .import         io_base, io_low, io_fix
        .import         _resident, resident_vector
        .importzp       ptr1

        .include        "fastio.inc"

SETMSG  = $FF90
UNTLK   = $FFAB
SETLFS  = $FFBA
SETNAM  = $FFBD
CLOSE   = $FFC3
LOAD    = $FFD5
CINT    = $FF81
INITBA  = $E3BF                 ; BASIC zero page and pointers
ILOAD   = $0330                 ; LOAD vector
NLOAD   = $F4A5                 ; the LOAD of the KERNAL, after the vector
OP_JSR  = $20
OP_BIT  = $2C                   ; BIT abs: skips a JSR abs
VICINIT = $E5A0                 ; default registers

VARTAB  = $2D                   ; end of the BASIC program
BASIC   = $0801
EAL     = $AE                   ; load address
TEMP    = $A5                   ; free when the cassette is not used
LFN     = 2                     ; LFN_DATA
ALL_RAM = $33                   ; for $01. Only to write: some is still ROM

BAR     = $07C0 + 8             ; progress bar in the last row, 25 characters
DIGITS  = $07C0 + 34            ; three digits after it
DIGCOL  = DIGITS + $D400        ; their colors

BARCODE = $0200                 ; what draws the bar, in the line buffer of
BARCODE_MAX = $0259 - BARCODE   ; BASIC: resident.s needs the free memory
STUB    = $0334
STUB_MAX = $03FC - STUB
FAST    = $0100                 ; the stack needs the rest of the page
FAST_MAX = $D8
CIA_IRQ = $DC0D

        .code

; void __fastcall__ launch_fast (unsigned addr);
; The file is open, the drive is talking JiffyDOS and the load address was read
_launch_fast:
        sta     EAL
        stx     EAL+1
        lda     #0
        jsr     SETMSG

        ; Without a resident fast LOAD of ours, not even the one left by what
        ; started the launcher (GOCart.64 with fastload): the program may load
        ; over it. A vector to a cartridge stays
        lda     ILOAD+1
        cmp     #>$0400
        bcs     @vector
        lda     #<NLOAD
        sta     ILOAD
        lda     #>NLOAD
        sta     ILOAD+1
@vector:
        ldx     EAL+1
        lda     io_base
        sta     f_base+1 - f_run + fast_stub
        lda     io_low
        sta     f_low+1 - f_run + fast_stub
        lda     io_fix
        sta     f_fix+1 - f_run + fast_stub
        cpx     #>BASIC
        bcs     @bar
        lda     #<f_auto        ; it could load on the screen, too: do not clear
        sta     f_cint+1 - f_run + fast_stub    ; it at the end. Only the video
        lda     #>f_auto        ; chip now, the drive does not wait long
        sta     f_cint+2 - f_run + fast_stub
        jsr     VICINIT
        lda     #$A0            ; loaded so low that it could be over the code
        sta     f_page - f_run + fast_stub      ; of the bar: LDY #0, NOP
        lda     #0
        sta     f_page+1 - f_run + fast_stub
        lda     #$EA
        sta     f_page+2 - f_run + fast_stub
        bne     @load
@bar:   lda     _resident
        beq     @nores
        jsr     resident_vector
@nores: ldx     #bar_size
@copyb: lda     bar_stub-1,x
        sta     BARCODE-1,x
        dex
        bne     @copyb
@load:  sei                     ; the stack is not used from here
        ldx     #fast_size
@copy:  lda     fast_stub-1,x
        sta     a:FAST-1,x      ; not in the zero page
        dex
        bne     @copy
        lda     #$7F            ; the KERNAL enables the interrupts to close the
        sta     CIA_IRQ         ; file: too early if the program has a vector
        dex
        txs
        jmp     FAST

; unsigned char __fastcall__ launch_load (unsigned char d, const char *name);
; With the LOAD of the KERNAL, or of a cartridge that replaces it
_launch_load:
        sta     s_name+1 - s_run + slow_stub
        stx     s_name+3 - s_run + slow_stub
        sta     ptr1
        stx     ptr1+1
        ldy     #$FF
@len:   iny
        lda     (ptr1),y
        bne     @len
        sty     s_len+1 - s_run + slow_stub
        jsr     popa
        sta     s_dev+1 - s_run + slow_stub
        ldx     #OP_BIT         ; CINT after the LOAD...
        ldy     #OP_JSR
        lda     _launch_low
        beq     @mode
        ldx     #OP_JSR         ; ...or the screen and BASIC before it
        ldy     #OP_BIT
@mode:  stx     s_pre1 - s_run + slow_stub
        stx     s_pre2 - s_run + slow_stub
        sty     s_cint - s_run + slow_stub

        ; The LOAD of the KERNAL itself. A resident fast LOAD left by what
        ; started the launcher (GOCart.64 with fastload) is in the cassette
        ; buffer, where the stub goes: the vector would point into the stub.
        lda     #<NLOAD
        sta     ILOAD
        lda     #>NLOAD
        sta     ILOAD+1

        ldx     #slow_size
@copy:  lda     slow_stub-1,x
        sta     STUB-1,x
        dex
        bne     @copy
        jsr     STUB
        ldx     #0
        rts

; Start the program: X, Y = end address
.macro  START   cint
        .local  end_lo, end_hi, ready
        stx     end_lo+1
        sty     end_hi+1
cint:   jsr     CINT            ; default screen and colors
        jsr     $E3BF           ; init the BASIC zero page
end_lo: lda     #0
        sta     VARTAB
end_hi: lda     #0
        sta     VARTAB+1
        lda     BASIC
        ora     BASIC+1
        beq     ready
        jsr     $A533           ; relink the lines
        jsr     $A659           ; CLR, start of the program
        jmp     $A7AE           ; RUN
ready:  jsr     $A644           ; not a BASIC program: NEW and READY.
        jmp     $E386
.endmacro

        .data

fast_stub:
        .org    FAST
f_run:  sei
        ldy     #0
        sty     BASIC           ; to see if something is loaded here
        sty     BASIC+1
f_loop: WAIT_BYTE
f_base: lda     #0
        sta     PORT            ; time 0
f_low:  ldx     #0              ; 2
        nop                     ; 12
        nop
        nop
        nop
        nop
        READ_BITS               ; 48
f_fix:  eor     #0              ; 50
        sta     TEMP            ; 53
        nop                     ; 55
        lda     PORT            ; 59
        stx     PORT            ; 63
        asl                     ; C = DATA, N = CLK
        bmi     f_last
        lda     TEMP
        ldx     #ALL_RAM        ; write below the hardware registers, too
        stx     $01
        sta     (EAL),y
        ldx     #$36
        stx     $01
        inc     EAL
        bne     f_loop
        inc     EAL+1
        sec
        beq     f_last          ; end of the memory, but not of the file: error
f_page: jsr     BARCODE         ; gives Y = 0 and Z = 1
        beq     f_loop

f_last: ldx     #ALL_RAM
        stx     $01
        bcs     f_rom
        lda     TEMP
        sta     (EAL),y
f_rom:  lda     #$37
        sta     $01
        bcs     f_error
        jsr     f_close
        ldx     EAL
        ldy     EAL+1
        inx
        bne     f_go
        iny
f_go:   START   f_cint

f_close:
        jsr     UNTLK
        lda     #LFN
        jmp     CLOSE

; Instead of CINT when the load address is low. The program may start from the
; vectors it has just loaded, IRQ for example: give it the time to do it before
; touching anything
f_auto: lda     #$81
        sta     CIA_IRQ
        cli
@wait:  dex
        bne     @wait
        dey
        bne     @wait
        rts

f_error:                        ; the launcher is not there anymore
        jsr     f_close
        jsr     CINT
        jsr     $E3BF
        jsr     $A644           ; NEW
        ldx     #$FF            ; no line number in the message
        stx     $3A
        ldx     #$1D            ; ?LOAD ERROR
        jmp     ($0300)
f_end:
        .reloc
fast_size = f_end - f_run
        .assert fast_size <= FAST_MAX, error, "stub too big"

; Every page the bar goes on by bar_step / bar_pages: 100 / pages of the file
; for a percentage, 1 / 4 for the kilobytes when the size is not known
bar_stub:
        .org    BARCODE
b_run:
b_acc:  lda     #0
        clc
b_step: adc     #100
        bcs     b_sub
b_more: cmp     b_pages
        bcc     b_save
b_sub:  sbc     b_pages         ; C = 1
        pha

b_left: lda     #100            ; the size is rounded: never over 100
        beq     b_next
        dec     b_left+1
        ldy     #2              ; add 1 to the number
b_dig:  lda     #7              ; COL_DIR: leading zeros are hidden in black
        sta     DIGCOL,y
        ldx     DIGITS,y
        inx
        txa
        cpx     #'9'+1
        bcc     b_put
        lda     #'0'
b_put:  sta     DIGITS,y
        dey
        bcs     b_dig

b_phase:
        ldx     #0              ; and two pixels to the bar
        lda     b_chars,x
b_cell: sta     BAR
        inx
        cpx     #4
        bcc     b_same
        ldx     #0
        inc     b_cell+1
b_same: stx     b_phase+1
b_next: pla
        jmp     b_more

b_save: sta     b_acc+1
        ldy     #0
        rts
b_pages: .byte  1
b_chars: .byte  $74, $61, $EA, $A0
b_end:
        .reloc
bar_size = b_end - b_run
        .assert bar_size <= BARCODE_MAX, error, "bar code too big"

; Set by the C code before launch_load
_launch_low:    .byte   0

; Set by the C code before launch_fast
_bar_step  = b_step+1 - b_run + bar_stub
_bar_pages = b_pages - b_run + bar_stub
_bar_chars = b_chars - b_run + bar_stub

slow_stub:
        .org    STUB
s_run:  lda     #$37            ; BASIC ROM on: fast loaders may expect it
        sta     $01
s_pre1: jsr     CINT            ; for a low program, as it may never return:
        lda     $01FC           ; the screen as after a RESET, BASIC usable.
        sta     s_sv1+1         ; INITBA writes in the stack too: the launcher
        lda     $01FD           ; may need it, if the LOAD fails
        sta     s_sv2+1
s_pre2: jsr     INITBA
s_sv1:  lda     #0
        sta     $01FC
s_sv2:  lda     #0
        sta     $01FD
        lda     #0
        sta     BASIC
        sta     BASIC+1
        jsr     SETMSG
s_dev:  ldx     #8
        lda     #1
        tay                     ; load to the address in the file
        jsr     SETLFS
s_len:  lda     #0
s_name: ldx     #0
        ldy     #0
        jsr     SETNAM
        lda     #0
        jsr     LOAD
        bcs     s_fail
        lda     #0
        jsr     SETMSG
        START   s_cint
s_fail: ldx     #$36            ; the launcher runs with BASIC ROM off
        stx     $01
        rts
s_end:
        .reloc
slow_size = s_end - s_run
        .assert slow_size <= STUB_MAX, error, "stub too big"
