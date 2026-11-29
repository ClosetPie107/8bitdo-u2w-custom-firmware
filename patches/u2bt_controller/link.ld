/* U2BT controller v2.01 Elite patch: code cave right after the stock image
 * (stock section ends at 0x01038c00; the update guard allows up to 0x0103c000). */
SECTIONS
{
    . = 0x01038c00;
    .cave : {
        *(.text .text.*)
        . = ALIGN(4);
        *(.rodata .rodata.*)
    }
    /DISCARD/ : { *(.data .data.* .bss .bss.* COMMON .ARM.* .comment) }
}
