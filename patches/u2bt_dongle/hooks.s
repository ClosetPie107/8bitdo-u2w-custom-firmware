/*
 * 8BitDo Ultimate 2 Bluetooth 2.4G Receiver (stock public v1.03)
 * pi32v2 hook trampolines placed at exact stock call/entry addresses via link.ld.
 */

.section .hook_pack, "ax"
    call dinput_pack_hook

.section .hook_send, "ax"
    call dinput_send_hook

.section .hook_hk_a1, "ax"
    call hotkey_hook

.section .hook_hk_a2, "ax"
    call hotkey_hook

.section .hook_usb_tx, "ax"
    goto fix_usb_g_intr_write

.section .hook_dinput_out, "ax"
    goto dinput_out_hook

.section .hook_link_ev, "ax"
    call link_event_hook

.section .hook_boot_mode, "ax"
    call boot_mode_hook
