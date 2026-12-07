/*
 * TC32 patch entry points for U2W v1.10 Switch 2 BLE and persistent mode memory.
 */

#ifdef S2_BOND_DIAGNOSTICS
    .section .hook_profile_leds, "ax"
    .global _hook_profile_leds
_hook_profile_leds:
    tjl     s2_profile_led_slot_hook
#endif

    .section .hook_bt_mac_init, "ax"
    .global _hook_bt_mac_init
_hook_bt_mac_init:
    tjl     s2_bt_mac_init_hook

    .section .hook_ble_init, "ax"
    .global _hook_ble_init
_hook_ble_init:
    tjl     ble_init_hook

    .section .hook_gatt_init, "ax"
    .global _hook_gatt_init
_hook_gatt_init:
    tjl     s2_gatt_init_hook

    .section .hook_smp_init, "ax"
    .global _hook_smp_init
_hook_smp_init:
    tjl     s2_smp_init_hook

    .section .hook_adv_data, "ax"
    .global _hook_adv_data
_hook_adv_data:
    tjl     s2_adv_data_hook

    .section .hook_scan_rsp, "ax"
    .global _hook_scan_rsp
_hook_scan_rsp:
    tjl     s2_scan_rsp_hook

    .section .hook_bond_count, "ax"
    .global _hook_bond_count
_hook_bond_count:
    tjl     s2_bond_count_hook

    .section .hook_adv_enable, "ax"
    .global _hook_adv_enable
_hook_adv_enable:
    tjl     s2_adv_enable_hook

    .section .hook_conn_mtu, "ax"
    .global _hook_conn_mtu
_hook_conn_mtu:
    tjl     s2_connect_mtu_hook

    .section .hook_conn_param, "ax"
    .global _hook_conn_param
_hook_conn_param:
    tjl     s2_conn_param_hook

    .section .hook_disconn, "ax"
    .global _hook_disconn
_hook_disconn:
    tjl     s2_disconnect_hook

    .section .hook_batt_notify, "ax"
    .global _hook_batt_notify
_hook_batt_notify:
    tjl     s2_batt_notify_hook

    .section .hook_batt_refresh, "ax"
    tjl     s2_refresh_stock_battery_level

    .section .hook_input_report, "ax"
    .global _hook_input_report
_hook_input_report:
    tjl     s2_input_report_hook

#ifdef S2_BOND_DIAGNOSTICS
    .section .hook_elite_notify, "ax"
    tjl     elite_entry_notify
#else
    .section .hook_elite_notify, "ax"
    tjl     s2_dinput_notify_hook

    .section .hook_usb_init, "ax"
    tjl     s2_usb_init_hook

    .section .hook_usb_poll, "ax"
    tjl     s2_usb_poll_hook

    .section .hook_usb_vbus, "ax"
    tjl     s2_usb_vbus_hook

    .section .hook_usb_out, "ax"
    tjl     s2_usb_out_hook

    /* Wired Switch persona GET_DESCRIPTOR getter call sites (switch1: Switch 1 Pro 057e:2009,
     * switch2: Pro Controller 2 057e:2069): each stub passes its index in r2 to the shared
     * wired_usb_desc_hook (sw1_proto.c / s2_proto.c). */
    .section .hook_usb_cfg_desc, "ax"
    tjl     wired_usb_cfg_stub

    .section .hook_usb_dev_desc, "ax"
    tjl     wired_usb_dev_stub

#ifdef SW1_MODE
    .section .hook_usb_str_mfr, "ax"
    tjl     wired_usb_mfr_stub
#endif

#ifdef SW1_MODE
    .section .hook_usb_str_product, "ax"
    tjl     wired_usb_product_stub
#endif

    .section .hook_usb_hid_desc, "ax"
    tjl     wired_usb_hid_stub

    .section .hook_usb_report_desc, "ax"
    tjl     wired_usb_report_stub

    .section .cave.usbdesc, "ax"
    /* Global labels: TC32 ld mis-encodes `tjl` to section+addend relocations. */
    .global wired_usb_cfg_stub
wired_usb_cfg_stub:
    tmovs   r2, #0
    tj      wired_usb_desc_hook
    .global wired_usb_dev_stub
wired_usb_dev_stub:
    tmovs   r2, #1
    tj      wired_usb_desc_hook
#ifdef SW1_MODE
    .global wired_usb_mfr_stub
wired_usb_mfr_stub:
    tmovs   r2, #2
    tj      wired_usb_desc_hook
#endif
#ifdef SW1_MODE
    .global wired_usb_product_stub
wired_usb_product_stub:
    tmovs   r2, #3
    tj      wired_usb_desc_hook
#endif
    .global wired_usb_hid_stub
wired_usb_hid_stub:
#ifdef SW1_MODE
    tmovs   r2, #4
#else
    tmovs   r2, #2
#endif
    tj      wired_usb_desc_hook
    .global wired_usb_report_stub
wired_usb_report_stub:
#ifdef SW1_MODE
    tmovs   r2, #5
#else
    tmovs   r2, #3
#endif
    tj      wired_usb_desc_hook

#ifndef SW1_MODE
    /* Wired Pro Controller 2: EP0 setup dispatcher (setup + data stage) and EP6 OUT data. */
    .section .hook_usb_setup, "ax"
    tjl     s2_usb_setup_hook

    .section .hook_usb_setup_data, "ax"
    tjl     s2_usb_setup_hook

    .section .hook_usb_ep6_rx, "ax"
    tjl     s2_usb_ep6_hook

    .section .hook_usb_ep6_vendor, "ax"
    tjl     s2_usb_ep6_vendor_hook
#endif
#endif

    .section .hook_conn_interval, "ax"
    .global _hook_conn_interval
_hook_conn_interval:
    tjl     s2_conn_interval

    .section .cave.interval, "ax"
    .global s2_conn_interval
s2_conn_interval:
    tloadr  r3, .Lstock_bt
    tloadrb r3, [r3, #0]
    tcmp    r3, #0
    tjne    .Lstock_interval
    tsub    r2, r1, #4       /* Switch 2 uses a 5 ms interval */
    tj      .Linterval_done
.Lstock_interval:
    tsub    r2, r1, #6       /* Original 7.5 ms minimum */
.Linterval_done:
    tshftl  r2, r2, #16     /* Displaced instruction at 0x15b5e */
    tjex    lr
    .align  2
.Lstock_bt:
    .word   0x00845f77

    .section .hook_start_pairing, "ax"
    .global _hook_start_pairing
_hook_start_pairing:
    tjl     s2_start_pairing_hook

    .section .hook_pair_mac_inc, "ax"
    .global _hook_pair_mac_inc
_hook_pair_mac_inc:
    tjl     stock_noop /* Per-slot Pair MAC bump is handled in s2_bt_mac_init_hook */

    .section .hook_ble_app_loop, "ax"
    .global _hook_ble_app_loop
_hook_ble_app_loop:
    tjl     s2_ble_app_loop_hook

    .section .hook_24g_init, "ax"
    .global _hook_24g_init
_hook_24g_init:
    tjl     s2_24g_init_hook

    .section .hook_phy_update, "ax"
    .global _hook_phy_update
_hook_phy_update:
    tjl     s2_phy_update_dispatch

    .section .cave.phy_update, "ax"
    .global s2_phy_update_dispatch
s2_phy_update_dispatch:
    /* r1 = opcode, r6 = validated, optionally decrypted LL header. */
    tcmp    r1, #0x18
    tjne    .Lstock_phy
    tloadr  r3, .Lphy_stock_bt
    tloadrb r3, [r3, #0]
    tcmp    r3, #0
    tjne    .Lstock_phy
    tmov    r0, r6
    tjl     s2_handle_phy_update
    tloadr  r3, .Lphy_rx_done
    tjex    r3
.Lstock_phy:
    tloadr  r0, .Lll_features
    tloadr  r0, [r0, #0]
    tjex    lr
    .align  2
.Lphy_stock_bt:
    .word   0x00845f77
.Lphy_rx_done:
    .word   0x00016deb
.Lll_features:
    .word   0x00844a04

/* Fixed Elite entry points at the start of .cave_elite. The main cave and the
 * fixed hooks call these, so the Apple (default) and --xbox-series variants of
 * .cave_elite can be swapped without touching any other section. */
    .section .elite_entry, "ax"
    .global elite_entry_gatt_init
elite_entry_gatt_init:
    tj      elite_gatt_init
    .global elite_entry_notify
elite_entry_notify:
    tj      elite_notify_hook
    .global elite_entry_rumble
elite_entry_rumble:
    tj      elite_rumble_hook
