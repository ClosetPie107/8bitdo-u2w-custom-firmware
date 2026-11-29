    .syntax unified
    .cpu cortex-m0
    .thumb
    .text
/* Called by a BL placed over `movs r4, #0; b.n 0x0101f25e` at 0x0101f250
 * in the stock selector (the "slider at Bluetooth" branch). Sets r4 to 3
 * while the Elite flag holds its magic, else 0, and resumes at 0x0101f25e.
 * r0/r1 are dead there (0x0101f25e reloads r0). */
    .global elite_bt_mode
    .thumb_func
elite_bt_mode:
    ldr  r4, =0x00029400
    ldr  r4, [r4]
    ldr  r0, =0xE117E002
    cmp  r4, r0
    bne  1f
    movs r4, #3
    b    2f
1:  movs r4, #0
2:  mov  r0, lr
    adds r0, #10            /* lr = 0x0101f255 -> 0x0101f25f */
    bx   r0
    .ltorg
