; Copyright (c) 2026 Gennaro Tortone
; SPDX-License-Identifier: MIT

; Reading from the serial bus with the JiffyDOS protocol.
;
; The drive tells by itself if it knows the protocol, at each TALK: if it does
; not, the bytes are read with the KERNAL routines. Only reading is done here.
;
; Two bits at a time are read from DATA and CLK at fixed times after the C64
; releases DATA, so interrupts are off and the lines where the VIC stops the
; CPU (one in eight) are avoided.

        .export         _io_talk, _io_get, _io_skip, _io_line, _io_untalk, _io_fast
        .export         io_base, io_low, io_fix
        .import         popa
        .import         _io_row
        .importzp       tmp1

        .include        "fastio.inc"

ACPTR   = $FFA5
TKSA    = $FF96
UNTLK   = $FFAB
WAIT1MS = $EEB3

        .bss

_io_fast:       .res    1       ; $80 if the last TALK found JiffyDOS
io_base:        .res    1       ; PORT with all the bus lines released
io_low:         .res    1       ; the same with DATA low
io_fix:         .res    1       ; see READ_BITS
talk:           .res    1
skip:           .res    1
len:            .res    1
sa:             .res    1

        .code

; void __fastcall__ io_talk (unsigned char dev, unsigned char sa);
_io_talk:
        ora     #$60
        sta     sa
        jsr     popa
        ora     #$40
        sta     talk
        lda     #0
        sta     STATUS
        sta     _io_fast

        lda     PORT
        and     #$07
        sta     io_base
        lsr
        lsr
        eor     io_base
        sta     io_fix
        lda     io_base
        ora     #DATA_LOW
        sta     io_low

        sei
        lda     io_base
        ora     #ATN_LOW | CLK_LOW
        sta     PORT
        jsr     WAIT1MS
        bit     PORT
        bmi     absent          ; nobody pulls DATA low

        lda     io_base         ; ready to send
        ora     #ATN_LOW
        sta     PORT
@ready: bit     PORT
        bpl     @ready

        ldy     #7
@bit:   jsr     clk_low
        jsr     send_bit
        dey
        bne     @bit

        ; Before the last bit, wait: a drive with JiffyDOS pulls DATA low for a
        ; moment after 200 us
        jsr     clk_low
        ldx     #80
@ask:   bit     PORT
        bpl     @found
        dex
        bne     @ask
        beq     @last
@found: lda     #$80
        sta     _io_fast
@done:  bit     PORT
        bpl     @done
@last:  jsr     send_bit
        jsr     clk_low

        ldx     #100            ; the drive has 1 ms to accept the byte
@ack:   bit     PORT
        bpl     taken
        dex
        bne     @ack
absent: lda     io_base
        sta     PORT
        lda     #$80
        sta     STATUS
        cli
        rts

taken:  cli
        lda     sa
        jmp     TKSA

; CLK low, DATA released
clk_low:
        lda     io_base
        ora     #ATN_LOW | CLK_LOW
        sta     PORT
        rts

; Next bit of talk: DATA first, then CLK high for some time
send_bit:
        lda     io_base
        ora     #ATN_LOW | CLK_LOW
        lsr     talk
        bcs     @one
        ora     #DATA_LOW
@one:   sta     PORT
        pha
        pla
        pha
        pla
        and     #<~CLK_LOW
        sta     PORT
        ldx     #5
@wait:  dex
        bne     @wait
        rts

; unsigned char io_get (void);
; As CHRIN: the status is in STATUS, and after the end it gives a RETURN
_io_get:
        ldx     #0
        lda     STATUS
        bne     @end
        bit     _io_fast
        bmi     @fast
        jsr     ACPTR
        ldx     #0
        rts
@end:   lda     #$0D
        rts

@fast:  sei
        WAIT_BYTE
        lda     io_base
        sta     PORT            ; time 0
        ldx     io_low          ; 4
        nop                     ; 12
        nop
        nop
        nop
        READ_BITS               ; 48
        eor     io_fix          ; 52
        sta     tmp1            ; 55
        lda     PORT            ; 59: CLK low = there is more
        stx     PORT            ; 63: got it
        cli
        asl                     ; C = DATA, N = CLK
        bpl     @more
        lda     #$40            ; end of file
        bcc     @stat
        lda     #$42            ; error
@stat:  sta     STATUS
@more:  lda     tmp1
        ldx     #0
        rts

; void __fastcall__ io_skip (unsigned char c);
; Read up to C, or to the end
_io_skip:
        sta     skip
@next:  jsr     _io_get
        ldy     STATUS
        bne     @done
        cmp     skip
        bne     @next
@done:  rts

; unsigned char io_line (void);
; Read a row of a listing of the network device in io_row, up to a CR or a LF or to
; the end, without the spaces at the end. Give its length
_io_line:
        lda     #0
        sta     len
@next:  jsr     _io_get
        ldy     STATUS
        beq     @char
        cpy     #$40            ; the last one is good
        bne     @end
@char:  cmp     #$0D
        beq     @end
        cmp     #$0A
        beq     @end
        cmp     #$9B            ; names over 30 characters are on two rows
        bne     @store
        lda     #$20
@store: ldy     len
        cpy     #254
        bcs     @full
        sta     _io_row,y
        inc     len
@full:  lda     STATUS
        beq     @next

@end:   ldy     len
        lda     #$20
@trim:  dey
        cpy     #$FF
        beq     @done
        cmp     _io_row,y
        beq     @trim
@done:  iny
        lda     #0
        sta     _io_row,y
        tya
        ldx     #0
        rts

; void io_untalk (void);
_io_untalk      = UNTLK
