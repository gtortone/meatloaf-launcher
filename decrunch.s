; Copyright (c) 2026 Gennaro Tortone
; SPDX-License-Identifier: MIT

; The start of the compressed PRG: move the packed data to the end of the memory
; below $8000, unpack it to $0801 and start the launcher. crunch.py puts the two
; parts below and the packed data together, and describes the format.
;
; Nothing is used above $8000: a cartridge can be there.

        .setcpu "6502"

BASIC   = $0801
START   = $080D                 ; of the launcher: SYS 2061
UNPACK  = $7E00

dst     = $FB
from    = $FD
src     = $57                   ; temporary memory of BASIC
bits    = $59
high    = $5A
offset  = $5B
save    = $5D

; Next bit in the carry. A 1 bit marks the end of the byte
.macro  get_bit
        .local  done
        asl     bits
        bne     done
        jsr     more_bits
done:
.endmacro

; A number from 1 up, in high and X: a 1 bit ends it, after a 0 there is one more
; binary digit. The first bit is already in the carry
.macro  get_number
        .local  digit, done
        lda     #0
        sta     high
        lda     #1
        bcs     done
digit:  get_bit
        rol
        rol     high
        get_bit
        bcc     digit
done:   tax
.endmacro

.macro  next_byte
        .local  done
        inc     src
        bne     done
        inc     src+1
done:
.endmacro

; Header for crunch.py, not in the PRG
        .word   stub_end - stub
        .word   src_page + 1 - stub     ; to patch: last page of the packed data
        .word   pages + 1 - stub        ; to patch: how many pages to move
        .word   start - unpack          ; to patch: start of the packed data
        .word   unpack_end

        .org    BASIC
stub:
        .word   @next, 2026
        .byte   $9E, "2061", 0
@next:  .word   0

        ; the last page first: the bytes before the data are moved too, but
        ; where they go is free
pages:  ldx     #0
        ldy     #0
src_page:
        lda     $FFFF,y
dst_page:
        sta     unpack_end - $100,y
        iny
        bne     src_page
        dec     src_page+2
        dec     dst_page+2
        dex
        bne     src_page
        jmp     unpack
stub_end:

        .org    UNPACK
unpack:
        lda     #<BASIC
        sta     dst
        lda     #>BASIC
        sta     dst+1
        lda     start
        sta     src
        lda     start+1
        sta     src+1
        lda     #$80
        sta     bits
        ldy     #0              ; always 0 except in the copies

literals:
        get_bit
        get_number
        txa
        bne     @copy
        dec     high            ; X = 0 is a page
@copy:  lda     (src),y
        sta     (dst),y
        iny
        dex
        bne     @copy
        tya
        beq     @page
        clc
        adc     dst
        sta     dst
        bcc     @src
        inc     dst+1
        clc
@src:   tya
        ldy     #0
        adc     src
        sta     src
        bcc     @more
        inc     src+1
        bne     @more
@page:  inc     src+1
        inc     dst+1
@more:  lda     high
        beq     @end
        dec     high
        jmp     @copy           ; X is 0

@end:   get_bit
        bcs     new_offset
        get_bit                 ; same offset as before
        get_number
        jmp     match

new_offset:
        get_bit
        get_number              ; high part + 1, 256 is the end
        lda     high
        bne     done
        dex
        txa
        lsr
        sta     offset+1
        lda     (src),y
        next_byte
        ror                     ; carry: first bit of the length
        sta     offset
        get_number
        inx                     ; at least 2
        bne     match
        inc     high

match:  txa
        bne     @from
        dec     high            ; X = 0 is a page
@from:  clc                     ; offset is one less than the distance
        lda     dst
        sbc     offset
        sta     from
        lda     dst+1
        sbc     offset+1
        sta     from+1
@copy:  lda     (from),y
        sta     (dst),y
        iny
        dex
        bne     @copy
        tya
        beq     @page
        ldy     #0
        clc
        adc     dst
        sta     dst
        bcc     @more
@page:  inc     dst+1
@more:  lda     high
        beq     @end
        dec     high
        jmp     @from           ; X is 0

@end:   get_bit
        bcs     @new
        jmp     literals
@new:   jmp     new_offset

done:   jmp     START

more_bits:
        sta     save
        lda     (src),y         ; the carry is 1: it marks the end of the byte
        rol
        sta     bits
        next_byte
        lda     save
        rts

start:  .word   0               ; of the packed data, from crunch.py
unpack_end:

        .assert * <= $8000, error
