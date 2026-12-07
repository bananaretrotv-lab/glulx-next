SECTION code_driver
SECTION code_driver_terminal_input

PUBLIC next_keyboard_delay
EXTERN asm_z80_delay_ms

next_keyboard_delay:
    ; HL is one millisecond. The stock delay assumes a 3.5 MHz CPU.
    ; Read the actual speed from NextReg $07 bits 5-4.
    ld bc,$243b
    ld a,$07
    out (c),a
    inc b
    in a,(c)
    and $30
    jr z,delay
    add hl,hl
    sub $10
    jr z,delay
    add hl,hl
    sub $10
    jr z,delay
    add hl,hl
delay:
    jp asm_z80_delay_ms
