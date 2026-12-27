; Copyright (c) 2026 Gennaro Tortone
; SPDX-License-Identifier: MIT
;
; Encoding of file names, in assembly because it is done for every file of a
; directory.

        .export         _url_escape
        .import         popax
        .importzp       ptr1, tmp1, tmp3

NAME_MAX = 200                  ; as in launcher.h

        .bss
tmp:    .res    NAME_MAX + 1

        .code
; unsigned char __fastcall__ url_escape (char *s, unsigned char all);
; Convert the ASCII name in s to PETSCII, with the characters that cannot be in
; an URL or in an OPEN as %xx. With all also the ones that are special in an URL.
; 0 if it is too long
_url_escape:
        sta     tmp3
        jsr     popax
        sta     ptr1
        stx     ptr1+1
        ldy     #0              ; in s
        ldx     #0              ; in tmp
@next:  lda     (ptr1),y
        beq     @end
        cpx     #NAME_MAX - 2
        bcs     @long
        iny
        cmp     #$21
        bcc     @hex            ; space and control characters
        cmp     #$7F
        bcs     @hex
        cmp     #$61
        bcs     @lower          ; $61-$7E
        cmp     #$41
        bcs     @upper          ; $41-$60
        cmp     #$2C            ; ,
        beq     @hex
        cmp     #$22            ; "
        beq     @hex
        cmp     #$23            ; #, what follows would not be sent to the server
        beq     @hex
        pha
        lda     tmp3
        beq     @plain
        pla
        cmp     #$25            ; %
        beq     @hex
        cmp     #$3F            ; ?
        beq     @hex
@store: sta     tmp,x
        inx
        bne     @next
@plain: pla
        bne     @store
@lower: cmp     #$7B
        bcs     @store
        sbc     #$1F            ; C = 0: - $20
        bne     @store
@upper: cmp     #$5B
        bcs     @store
        ora     #$80
        bne     @store

@hex:   sta     tmp1
        lda     #$25
        sta     tmp,x
        inx
        lda     tmp1
        lsr
        lsr
        lsr
        lsr
        jsr     digit
        lda     tmp1
        and     #$0F
        jsr     digit
        bne     @next

@long:  lda     #0
        tax
        rts

@end:   sta     tmp,x           ; copy it back, with the 0
        txa
        tay
@copy:  lda     tmp,y
        sta     (ptr1),y
        dey
        cpy     #$FF
        bne     @copy
        ldx     #0
        lda     #1
        rts

; Hex digit in tmp, lowercase in PETSCII
digit:  cmp     #10
        bcc     @num
        adc     #$41 - $30 - 10 - 1
@num:   adc     #$30
        sta     tmp,x
        inx
        rts
