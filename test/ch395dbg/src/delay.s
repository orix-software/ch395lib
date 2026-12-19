; Software delay for a 1 MHz 6502 : does not depend on the IRQ of the kernel

.export _wait_100ms

.proc _wait_100ms
    ldy     #78
    ldx     #$00

@loop:
    dex
    bne     @loop ; 256 * 5 cycles
    dey
    bne     @loop
    rts
.endproc
