; Copyright (c) 2026 Gennaro Tortone
; SPDX-License-Identifier: MIT

; A LOAD with JiffyDOS that stays in memory for the programs that load other
; files: they call the LOAD of the KERNAL, that goes through a vector.
;
; Only in the memory that the KERNAL does not use without a cassette: $02A7 and
; the cassette buffer. A program that writes there cannot be used with it.
;
; It does what the KERNAL does (error codes, status, end address, secondary
; address) but for the STOP key and the messages. A verify, a directory and the
; other devices are left to the KERNAL. Sprites are off while it loads, because
; they stop the CPU; the screen stays on.

        .export         _resident_copy, resident_vector

        .include        "fastio.inc"

ILOAD   = $0330                 ; vector
VERCK   = $93                   ; 0 for a load: then it is free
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

        .code

; void __fastcall__ resident_copy (unsigned char dev);
; Only for this drive, that must have JiffyDOS. It is not in use yet: that is
; for resident_vector, when it is sure that the program does not load over it
_resident_copy:
        sta     r_dev+1 - r_run + part1
        ora     #$40
        sta     r_talk+1 - t_run + part2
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
        rts

resident_vector:
        lda     #<r_run
        sta     ILOAD
        lda     #>r_run
        sta     ILOAD+1
        rts

        .data

part1:
        .org    PART1
r_run:  tax                     ; verify?
        bne     r_rom
        ldy     FA
r_dev:  cpy     #8
        bne     r_rom
        ldy     FNLEN
        beq     r_rom
        lda     (FNADR,x)
        cmp     #'$'
        beq     r_rom
        stx     STATUS
        lda     SA
        sta     r_sa+1
        lda     #$60
        sta     SA
        jsr     OPENI
        jsr     t_run
        sec                     ; the lines to avoid move with the vertical
        sbc     #2              ; scroll. The other bits do not count
        sta     r_line+1
        lda     SPENA
        pha
        lda     #0
        sta     SPENA

        jsr     r_get           ; the load address
        sta     EAL
        ldx     STATUS
        bne     r_end           ; no file
        jsr     r_get
        sta     EAL+1
r_sa:   lda     #0
        bne     r_loop
        lda     MEMUSS
        sta     EAL
        lda     MEMUSS+1
        sta     EAL+1

r_loop: ldx     STATUS          ; $40 after the last byte, $42 for an error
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
        and     #$02
        bne     r_error
        jsr     CLOSEI
        jmp     LOADEND
r_error:
        jmp     NOTFND

r_rom:  txa
        jmp     NLOAD

; Next byte in A. As the loader in launch.s, but the interrupts are on between
; the bytes as with the KERNAL
r_get:  sei
@clk:   bit     PORT
        bvc     @clk
r_wait: lda     RASTER
        sec
r_line: sbc     #1              ; the first of the lines to avoid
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
        lda     #$40
        bcc     @stat
        lda     #$42
@stat:  sta     STATUS
@more:  lda     VERCK
        rts
r_stop:
        .reloc
part1_size = r_stop - r_run
        .assert part1_size <= PART1_MAX, error, "resident part 1 too big"

; TALK, with the pause before the last bit that asks for JiffyDOS: the drive
; is known to have it. Then the constants to receive, and CTRL1 in A
part2:
        .org    PART2
t_run:  sei
r_talk: lda     #$48
        sta     BSOUR
        jsr     DATAHI
        lda     PORT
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
        lda     CTRL1
t_rts:  rts
t_stop:
        .reloc
part2_size = t_stop - t_run
        .assert part2_size <= PART2_MAX, error, "resident part 2 too big"
