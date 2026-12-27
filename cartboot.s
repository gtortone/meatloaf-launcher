; Copyright (c) 2026 Gennaro Tortone
; SPDX-License-Identifier: MIT

; Bank 0 of the CRT version (Magic Desk): copy the PRG from the next banks to
; RAM, switch the cartridge off and RUN it. mkcrt.py appends the PRG.
;
; With the cartridge off the launcher works as if it was loaded from a drive,
; and can start other programs.

        .setcpu "6502"

BANK    = $DE00                 ; bit 7: cartridge off
ROML    = $8000
BASIC   = $0801
src     = $FB
dst     = $FD

        .org    $8000

        .word   cold
        .word   cold
        .byte   $C3, $C2, $CD, "80"

; Patched by mkcrt.py
pages:  .byte   0               ; length of the PRG in pages, rounded up
end:    .word   0               ; first address after the PRG

cold:   sei
        cld
        ldx     #$FF
        txs
        ldx     #0
@copy:  lda     loader_rom,x
        sta     $C000,x
        inx
        bne     @copy
        lda     pages
        sta     r_pages
        lda     end
        sta     r_end
        lda     end+1
        sta     r_end+1
        jmp     $C000

loader_rom:
        .org    $C000
        lda     #$37            ; default memory map
        sta     $01
        lda     #$2F
        sta     $00
        lda     #<BASIC
        sta     dst
        lda     #>BASIC
        sta     dst+1
        ldx     #1              ; first bank
@bank:  stx     BANK
        ldy     #0
        sty     src
        lda     #>ROML
        sta     src+1
@page:  lda     (src),y
        sta     (dst),y
        iny
        bne     @page
        inc     dst+1
        inc     src+1
        dec     r_pages
        beq     @done
        lda     src+1
        cmp     #>ROML + $20
        bne     @page
        inx
        bne     @bank
@done:
        lda     #$80
        sta     BANK            ; cartridge off
        ldx     #0
        stx     $D016
        jsr     $FDA3           ; what a RESET does without a cartridge
        lda     #0              ; as $FD50, that takes 2 seconds because it also
        tay                     ; tests all the memory
@clear: sta     $0002,y
        sta     $0200,y
        sta     $0300,y
        iny
        bne     @clear
        lda     #<$033C         ; tape buffer
        sta     $B2
        lda     #>$033C
        sta     $B3
        lda     #>$0800         ; memory for BASIC: $0800-$9FFF
        sta     $0282
        lda     #>$A000         ; the low byte is 0
        sta     $0284
        lda     #>$0400         ; screen
        sta     $0288
        jsr     $FD15
        jsr     $FF5B
        cli
        jsr     $E453           ; BASIC vectors
        jsr     $E3BF           ; BASIC zero page
        lda     r_end
        sta     $2D
        lda     r_end+1
        sta     $2E
        jsr     $A533           ; relink
        jsr     $A659           ; CLR
        jmp     $A7AE           ; RUN

r_pages: .byte  0
r_end:   .word  0

        .assert * <= $C100, error
