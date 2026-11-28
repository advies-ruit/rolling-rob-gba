@ Rolling Rob GBA: cartridge header, start-up and the interrupt handler.
@ The header's logo area is left empty: tools/romfix.py fills in the
@ checksum; emulators boot it as is (a flash cart's loader or gbafix adds
@ the logo for real hardware).

    .section .crt0, "ax"
    .global _start
    .arm
    .align 2
_start:
    b       rom_start
    .fill   156, 1, 0               @ logo
    .ascii  "ROLLING ROB "          @ title, 12 bytes
    .ascii  "BRRE"                  @ game code
    .ascii  "00"                    @ maker
    .byte   0x96                    @ fixed value
    .byte   0                       @ unit
    .byte   0                       @ device
    .fill   7, 1, 0
    .byte   0                       @ version
    .byte   0                       @ complement check (romfix.py)
    .hword  0

rom_start:
    mov     r0, #0x12               @ IRQ mode
    msr     cpsr_c, r0
    ldr     sp, =0x03007FA0
    mov     r0, #0x1F               @ system mode
    msr     cpsr_c, r0
    ldr     sp, =0x03007F00

    @ IWRAM code and data from the ROM, EWRAM data, zeroed bss
    ldr     r0, =__iwram_lma
    ldr     r1, =__iwram_start
    ldr     r2, =__iwram_end
    bl      copy
    ldr     r0, =__ewram_lma
    ldr     r1, =__ewram_start
    ldr     r2, =__ewram_end
    bl      copy
    ldr     r1, =__bss_start
    ldr     r2, =__bss_end
    bl      zero
    ldr     r1, =__sbss_start
    ldr     r2, =__sbss_end
    bl      zero

    ldr     r0, =irq_handler
    ldr     r1, =0x03007FFC
    str     r0, [r1]

    ldr     r0, =main
    mov     lr, pc
    bx      r0
    b       .

copy:
    cmp     r1, r2
    ldrlo   r3, [r0], #4
    strlo   r3, [r1], #4
    blo     copy
    bx      lr

zero:
    mov     r3, #0
zero_lp:
    cmp     r1, r2
    strlo   r3, [r1], #4
    blo     zero_lp
    bx      lr

    .pool

@ The BIOS calls this in IRQ mode (r0-r3, r12, lr saved). Acknowledges the
@ interrupts, marks them for IntrWait and runs Maxmod's vblank part.
    .section .iwram, "ax"
    .arm
    .align 2
    .global irq_handler
irq_handler:
    mov     r3, #0x04000000
    ldr     r2, [r3, #0x200]        @ IE | IF << 16
    and     r2, r2, r2, lsr #16
    add     r3, r3, #0x200
    strh    r2, [r3, #2]            @ IF: acknowledge
    ldr     r1, =0x03007FF8
    ldrh    r0, [r1]
    orr     r0, r0, r2
    strh    r0, [r1]                @ BIOS IntrWait flags
    tst     r2, #1
    bxeq    lr
    ldr     r1, =vblank_count
    ldr     r0, [r1]
    add     r0, r0, #1
    str     r0, [r1]
    stmfd   sp!, {lr}
    ldr     r0, =mmVBlank
    mov     lr, pc
    bx      r0
    ldmfd   sp!, {lr}
    bx      lr
    .pool
