SECTIONS {
    .hook_dinput_out 0x1e02354 : { *(.hook_dinput_out) }
    .hook_usb_tx     0x1e02384 : { *(.hook_usb_tx) }
    .hook_pack       0x1e06ae6 : { *(.hook_pack) }
    .hook_send       0x1e06af0 : { *(.hook_send) }
    .hook_link_ev    0x1e0a3ec : { *(.hook_link_ev) }
    .hook_hk_a1      0x1e0a652 : { *(.hook_hk_a1) }
    .hook_hk_a2      0x1e0a794 : { *(.hook_hk_a2) }
    .hook_boot_mode  0x1e0aca4 : { *(.hook_boot_mode) }

    .cave_dinput 0x1e32000 : {
        *(.text.pack)
        . = ALIGN(4);
        *(.text.send)
        . = ALIGN(4);
        *(.text.hotkey)
        . = ALIGN(4);
        *(.text.out)
        . = ALIGN(4);
        *(.text.link)
        . = ALIGN(4);
        *(.text.boot)
    }

    .cave_tx_fix 0x1e32400 : {
        *usb_tx_fix.o(.text .text.* .rodata*)
    }

    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
