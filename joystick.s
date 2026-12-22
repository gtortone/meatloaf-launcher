; Copyright (c) 2026 Gennaro Tortone
; SPDX-License-Identifier: MIT

; Joysticks in both ports, turned into keys in the KERNAL keyboard buffer.
;
; They are read in the interrupt, so nothing is lost while the program waits
; for the serial bus. Port 1 shares its lines with the keyboard: while that
; joystick is in use the KERNAL must not scan the keys, or it would find some
; that nobody is pressing.
;
; Fire + left is a key of its own, so fire alone counts when it is released.

        .export         _joy_on, _joy_off

IRQVEC  = $0314
UDTIM   = $FFEA
IRQEND  = $EA7E                 ; end of the KERNAL interrupt
PORT2   = $DC00                 ; keyboard columns too
PORT1   = $DC01                 ; keyboard rows too
NDX     = $C6                   ; keys in the buffer
SFDX    = $CB                   ; key pressed now...
LSTX    = $C5                   ; ...and before
KEYD    = $0277                 ; keyboard buffer
KEYS    = 10                    ; its size

DELAY   = 20                    ; 1/60 s before up and down repeat
REPEAT  = 5                     ; 1/60 s between repeats

LEFT    = $04                   ; switches
FIRE    = $10
KEY_RETURN = $0D
KEY_DEL    = $14

        .bss

old_irq:        .res    2
active:         .res    1
last:           .res    1       ; switches closed at the last interrupt
timer:          .res    1
port1:          .res    1
pressed:        .res    1       ; closed since the last interrupt
combo:          .res    1       ; fire already used together with left

        .rodata

; Keys for up, down, left, right
keys:   .byte   $91, $11, $9D, $1D

        .code

; void joy_on (void);
_joy_on:
        lda     active
        bne     @done
        sei
        lda     IRQVEC
        ldx     IRQVEC+1
        sta     old_irq
        stx     old_irq+1
        lda     #<irq
        ldx     #>irq
        sta     IRQVEC
        stx     IRQVEC+1
        lda     #0
        sta     last
        sta     combo
        inc     active
        cli
@done:  rts

; void joy_off (void);
_joy_off:
        lda     active
        beq     @done
        sei
        lda     old_irq
        ldx     old_irq+1
        sta     IRQVEC
        stx     IRQVEC+1
        lda     #0
        sta     active
        cli
@done:  rts

irq:    lda     #$FF            ; no keyboard column: only the joysticks
        sta     PORT2
        lda     PORT1
        eor     #$FF
        and     #$1F
        sta     port1
        lda     PORT2
        eor     #$FF
        and     #$1F
        ora     port1
        tay                     ; Y = switches closed now
        lda     #$7F            ; as the KERNAL leaves it, for the STOP key
        sta     PORT2

        lda     last
        sty     last
        tax                     ; X = switches closed before
        eor     #$FF
        and     last
        sta     pressed

        tya
        and     #FIRE
        bne     @fire
        txa
        and     #FIRE
        beq     @move
        lda     combo           ; fire released
        ldx     #0
        stx     combo
        tax
        bne     @end
        lda     #KEY_RETURN
        bne     @put

@fire:  tya                     ; fire held: only left counts
        and     #LEFT
        beq     @end
        lda     pressed         ; whichever of the two came last
        and     #FIRE | LEFT
        beq     @end
        sta     combo
        lda     #KEY_DEL
        bne     @put

@move:  lda     pressed
        bne     @press
        tya                     ; held: repeat up and down
        and     #$03
        beq     @end
        dec     timer
        bne     @end
        ldx     #REPEAT
        stx     timer
        ldx     NDX             ; do not go on after the release
        bne     @end
        beq     @key

@press: ldx     #DELAY
        stx     timer

@key:   ldx     #$FF            ; A = one bit for each direction
@bit:   inx
        lsr
        bcc     @bit
        lda     keys,x
@put:   ldx     NDX
        cpx     #KEYS
        bcs     @end
        sta     KEYD,x
        inc     NDX

@end:   lda     port1
        bne     @skip
        jmp     (old_irq)

@skip:  lda     #$40            ; no key pressed
        sta     SFDX
        sta     LSTX
        jsr     UDTIM           ; what else the KERNAL does here
        jmp     IRQEND
