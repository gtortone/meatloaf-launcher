; Copyright (c) 2026 Gennaro Tortone
; SPDX-License-Identifier: MIT

; A LOAD with JiffyDOS that stays in memory for the programs that load other
; files: they call the LOAD of the KERNAL, that goes through a vector.
;
; Only in the memory that the KERNAL does not use without a cassette and RS-232:
; $0293, $02A7 and the cassette buffer. Many compressed programs keep their
; tables in the cassette buffer, so the vector goes to a short routine that looks
; if the fast LOAD is still there: if it is not, the KERNAL does the LOAD. Only
; that routine, $0293-$02B1, must not be overwritten.
;
; It does what the KERNAL does (error codes, status, end address, secondary
; address) but for the STOP key and the messages. A verify, a directory and the
; other devices are left to the KERNAL. Sprites are off while it loads, because
; they stop the CPU; the screen stays on.

        .export         _resident_copy, resident_vector

        .include        "fastio.inc"

ILOAD   = $0330                 ; vector
VERCK   = $93                   ; 0 for a load: then it is free
R2D2    = $A3                   ; free while receiving, but bit 7 must be 0
BSOUR   = $95                   ; byte to send, free while receiving
TSFCNT  = $A5                   ; the same for these
TBTCNT  = $A4
EAL     = $AE                   ; load address
FNLEN   = $B7
SA      = $B9
FA      = $BA
FNADR   = $BB
MEMUSS  = $C3                   ; address given to LOAD

CTRL1   = $D011
SPENA   = $D015

TKSA    = $EDC7                 ; secondary address after a TALK
UNTALK  = $EDEF
CLKHI   = $EE85                 ; serial lines, one at a time
CLKLO   = $EE8E
DATAHI  = $EE97
DATALO  = $EEA0
WAIT1MS = $EEB3                 ; X does not change
OPENI   = $F3D5                 ; send the name with OPEN
NLOAD   = $F4A5                 ; the LOAD of the KERNAL, after the vector
LOADEND = $F5A9                 ; C = 0, X, Y = end address
CLOSEI  = $F642                 ; send CLOSE
NOTFND  = $F704                 ; error 4, file not found

PART1   = $0334
PART1_MAX = $0400 - PART1
PART2   = $02A7
PART2_MAX = $0300 - PART2
SAMPLE  = $02C8                 ; in a sprite, if there is one: $02C0-$02FE
GUARD   = $0293                 ; up to $02A0: $02A1 is used by the KERNAL
GUARD_MAX = $02A1 - GUARD

        .code

; void __fastcall__ resident_copy (unsigned char dev);
; Only for this drive, that must have JiffyDOS. It is not in use yet: that is
; for resident_vector, when it is sure that the program does not load over it
_resident_copy:
        sta     r_dev+1 - r_run + part1
        ora     #$40
        sta     r_talk+1 - r_run + part1
        ldx     #part1_size
@copy1: lda     part1-1,x
        sta     PART1-1,x
        dex
        bne     @copy1
        ldx     #part2_size
@copy2: lda     part2-1,x
        sta     PART2-1,x
        dex
        bne     @copy2
        ldx     #guard_size
@copy3: lda     guard-1,x
        sta     GUARD-1,x
        dex
        bne     @copy3
        lda     SAMPLE
        sta     r_same+1
        txa                     ; the sum that g_run expects to find
        ldx     #part1_size
@sum:   eor     PART1-1,x
        dex
        bne     @sum
        sta     g_sum+1
        rts

resident_vector:
        lda     #<g_run
        sta     ILOAD
        lda     #>g_run
        sta     ILOAD+1
        rts

        .data

; Is part 1 as it was copied? Nothing in it changes when it is used. A is 0 for
; a LOAD, X and Y are free
guard:
        .org    GUARD
g_run:  tax                     ; verify?
        bne     g_rom
        ldy     #part1_size
g_loop: eor     PART1-1,y
        dey
        bne     g_loop
        beq     g_sum           ; over the variables of the KERNAL
g_stop:
        .reloc
guard_size = g_stop - g_run
        .assert guard_size <= GUARD_MAX, error, "resident guard too big"

part1:
        .org    PART1
r_run:  ldy     SAMPLE          ; part 2: only one byte
r_same: cpy     #0              ; from _resident_copy
        bne     r_rom
        ldy     FA              ; X is 0
r_dev:  cpy     #8
        bne     r_rom
        ldy     FNLEN
        beq     r_rom
        lda     (FNADR,x)
        cmp     #'$'
        beq     r_rom
        stx     STATUS
        lda     SA
        sta     EAL+1           ; free until the load address comes
        lda     #$60
        sta     SA
        jsr     OPENI
        sei
r_talk: lda     #$48
        sta     BSOUR
        jsr     t_run           ; gives X = 0
        lda     CTRL1
        sec                     ; the lines to avoid move with the vertical
        sbc     #2              ; scroll. The other bits do not count
        and     #7
        sta     R2D2
        lda     SPENA
        pha
        stx     SPENA

        jsr     r_get           ; the load address
        sta     EAL
        ldx     STATUS
        bne     r_end           ; no file
        jsr     r_get
        ldx     EAL+1           ; the secondary address
        bne     r_addr
        ldx     MEMUSS
        stx     EAL
        lda     MEMUSS+1
r_addr: sta     EAL+1

r_loop: ldx     STATUS          ; $40 after the last byte, $41 for an error
        bne     r_end
        jsr     r_get
        ldy     #0
        sta     (EAL),y
        inc     EAL
        bne     r_loop
        inc     EAL+1
        bne     r_loop

r_end:  pla
        sta     SPENA
        jsr     UNTALK
        lda     STATUS
        lsr
        bcs     r_error
        jsr     CLOSEI
        jmp     LOADEND
r_error:
        jmp     NOTFND

r_rom:  jmp     g_rom

; Next byte in A. As the loader in launch.s, but the interrupts are on between
; the bytes as with the KERNAL
r_get:  sei
@clk:   bit     PORT
        bvc     @clk
r_wait: lda     RASTER
        sec
        sbc     R2D2            ; the first of the lines to avoid
        and     #7
        cmp     #3
        bcc     r_wait
        lda     TBTCNT
        sta     PORT            ; time 0
        ldx     TSFCNT          ; 3
        bit     $00             ; 6
        nop                     ; 12
        nop
        nop
        READ_BITS               ; 48
        eor     BSOUR           ; 51
        sta     a:VERCK         ; 55
        lda     PORT            ; 59
        stx     PORT            ; 63
        cli
        asl                     ; C = DATA, N = CLK
        bpl     @more
        lda     #$20            ; $40 for the end, $41 for an error
        rol
        sta     STATUS
@more:  lda     VERCK
        rts
r_stop:
        .reloc
part1_size = r_stop - r_run
        .assert part1_size <= PART1_MAX, error, "resident part 1 too big"

; The end of the guard, then TALK, with the pause before the last bit that asks
; for JiffyDOS: the drive is known to have it. DATA was released by OPENI. Then
; the constants to receive
part2:
        .org    PART2
g_sum:  cmp     #0              ; from _resident_copy
        bne     g_rom
        jmp     r_run
g_rom:  txa
        jmp     NLOAD

t_run:  lda     PORT
        ora     #ATN_LOW
        sta     PORT
        jsr     CLKLO
        jsr     WAIT1MS
        jsr     CLKHI
@ready: bit     PORT
        bpl     @ready
        ldx     #8
@bit:   jsr     CLKLO
        cpx     #1
        bne     @send
        jsr     WAIT1MS
@send:  jsr     DATAHI
        lsr     BSOUR
        bcs     @one
        jsr     DATALO
@one:   jsr     CLKHI
        jsr     t_rts           ; time for the drive to read it
        dex
        bne     @bit
        lda     #$60
        jsr     TKSA

        lda     PORT            ; see _io_talk in fastio.s
        and     #$07
        sta     TBTCNT
        lsr
        lsr
        eor     TBTCNT
        sta     BSOUR
        lda     TBTCNT
        ora     #DATA_LOW
        sta     TSFCNT
t_rts:  rts
t_stop:
        .reloc
part2_size = t_stop - PART2
        .assert part2_size <= PART2_MAX, error, "resident part 2 too big"
