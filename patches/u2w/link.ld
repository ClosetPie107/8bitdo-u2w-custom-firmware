/* Linker script for U2W v1.10 Switch 2 BLE TC32 patches */

SECTIONS
{
    /* Reserve 160 bytes above the initial supervisor stack for the GAP/HID
     * values that the shared stock ATT table reads in either HID mode. */
    elite_map_ram = 0x00847f60;
    elite_pnp_ram = elite_map_ram + 116;
    elite_name_ram = elite_map_ram + 124;
    /* switch2 builds (--defsym wired_usb_ram_reserve=32; switch1: 8) also keep RAM below that for the
     * wired Pro Controller 2 state (S2_USB @ 0x847f40). */
    /* --xbox-series: the 198-byte HID map needs its own buffer (elite_hidmap_reserve=200). */
    elite_hidmap_ram = elite_map_ram - wired_usb_ram_reserve - elite_hidmap_reserve;
    .elite_stack_top 0x000000d4 : { LONG(elite_hidmap_ram) }

    .cave_elite 0x0001c75c : {
        KEEP(*(.elite_entry))
        . = ALIGN(4);
        KEEP(*elite.o(.elite_fixed))
        *elite.o(.text .text.*)
        . = ALIGN(4);
        *elite.o(.rodata .rodata.*)
    }

    /* In relocated code: replace the profile LED index lookup for UART command 4. */
    . = 0x000007d4;
    .hook_profile_leds : { *(.hook_profile_leds) }

    /* 12 KiB zero cave inside bootloader-covered Telink flash [0x5000, 0x1ca60) */
    . = 0x0000a040;
    .cave : {
        *(.cave.init)
        *(.cave.csa2)
        *(.cave.interval)
        *(.cave.phy_update)
        *(.cave.usbdesc)
        *(.text .text.*)
        . = ALIGN(4);
        *(.rodata .rodata.*)
    }

    /* Connect callback hooks (0xd448) */
    . = 0x0000d48a;
    .hook_conn_mtu : { *(.hook_conn_mtu) }
    . = 0x0000d496;
    .hook_conn_param : { *(.hook_conn_param) }

    /* Disconnect callback hook (0xd4e0) */
    . = 0x0000d4ea;
    .hook_disconn : { *(.hook_disconn) }

    /* Cold BLE startup hooks (0xd558) */
    . = 0x0000d570;
    .hook_bt_mac_init : { *(.hook_bt_mac_init) }
    . = 0x0000d58e;
    .hook_ble_init : { *(.hook_ble_init) }
    . = 0x0000d59a;
    .hook_gatt_init : { *(.hook_gatt_init) }
    . = 0x0000d5aa;
    .hook_smp_init : { *(.hook_smp_init) }
    . = 0x0000d5b2;
    .hook_adv_data : { *(.hook_adv_data) }
    . = 0x0000d5ba;
    .hook_scan_rsp : { *(.hook_scan_rsp) }
    . = 0x0000d5be;
    .hook_bond_count : { *(.hook_bond_count) }
    . = 0x0000d632;
    .hook_adv_enable : { *(.hook_adv_enable) }

    /* BLE main loop hooks (0xd6a0) */
    . = 0x0000d6d4;
    .hook_batt_notify : { *(.hook_batt_notify) }
    . = 0x0000d6da;
    .hook_input_report : { *(.hook_input_report) }
    . = 0x0000d74c;
    .hook_ble_app_loop : { *(.hook_ble_app_loop) }

    /* USB init, polling & VBUS hooks (0xd94a, 0xd9a8, 0xd9c2) and USB OUT hook (0x13b0e). */
    . = 0x0000d94a;
    .hook_usb_init : { *(.hook_usb_init) }
    . = 0x0000d9a8;
    .hook_usb_poll : { *(.hook_usb_poll) }
    . = 0x0000d9c2;
    .hook_usb_vbus : { *(.hook_usb_vbus) }

    /* Non-BLE (2.4G / USB) startup hook (replaces tjl 0xff94 at 0xd9ec). */
    . = 0x0000d9ec;
    .hook_24g_init : { *(.hook_24g_init) }

    /* Pair button advertising hook (stock pairing entry at 0xe168). */
    . = 0x0000e174;
    .hook_start_pairing : { *(.hook_start_pairing) }

    /* Battery percentage call inside the stock BLE notifier (0xe1cc). */
    .hook_batt_refresh 0x0000e1d0 : { *(.hook_batt_refresh) }

    .hook_elite_notify 0x0000e460 : { *(.hook_elite_notify) }

    /* Suppress global Pair MAC increment at 0xfab0 (replaced by per-slot mac_gen). */
    . = 0x0000fab0;
    .hook_pair_mac_inc : { *(.hook_pair_mac_inc) }

    .hook_usb_out 0x00013b0e : { *(.hook_usb_out) }

    /* Wired Switch 1 Pro GET_DESCRIPTOR getter call sites (switch1 builds only). */
    .hook_usb_cfg_desc 0x00013700 : { *(.hook_usb_cfg_desc) }
    .hook_usb_dev_desc 0x00013714 : { *(.hook_usb_dev_desc) }
    .hook_usb_str_mfr 0x0001372c : { *(.hook_usb_str_mfr) }
    .hook_usb_str_product 0x00013738 : { *(.hook_usb_str_product) }
    .hook_usb_hid_desc 0x00013786 : { *(.hook_usb_hid_desc) }
    .hook_usb_report_desc 0x00013796 : { *(.hook_usb_report_desc) }
    .hook_usb_setup 0x000139f8 : { *(.hook_usb_setup) }
    .hook_usb_setup_data 0x00013a32 : { *(.hook_usb_setup_data) }
    .hook_usb_ep6_rx 0x00013b52 : { *(.hook_usb_ep6_rx) }
    .hook_usb_ep6_vendor 0x00013b58 : { *(.hook_usb_ep6_vendor) }

    /* CONNECT_IND interval guard (replaces two instructions at 0x15b5c). */
    . = 0x00015b5c;
    .hook_conn_interval : { *(.hook_conn_interval) }

    /* Validated LL PHY control dispatch, after optional RX decryption. */
    . = 0x00016d0c;
    .hook_phy_update : { *(.hook_phy_update) }

    .elite_name_ptr 0x0001b61c : { LONG(elite_name_ram) }
    .elite_pnp_ptr 0x0001b724 : { LONG(elite_pnp_ram) }
    .elite_rumble_ptr 0x0001b8f0 : { LONG(elite_entry_rumble + 1) }
    .elite_map_len 0x0001b92c : { KEEP(*(.elite_map_len)) }
    .elite_map_ptr 0x0001b934 : { LONG(elite_hidmap_reserve ? elite_hidmap_ram : elite_map_ram) }
    .wired_dinput_desc 0x0001bc8c : { *(.wired_dinput_desc) }

    /* In-payload zero padding after the peer image and its checksum (0x286b0..0x28800). */
    .cave_tail 0x000286b0 : { *(.cave.tail.data) }

    /* Erased flash after the app image, in the same last app sector (0x28800..0x29000):
     * overflow code/rodata beyond the zero caves, carried as .cave_ext in the JSON patch. */
    .cave_ext 0x00028800 : {
        *(.cave.ext.text)
        . = ALIGN(4);
        *(.cave.ext.rodata)
    }
    /DISCARD/ : {
        *(.comment)
        *(.ARM.*)
        *(.note.*)
    }
}
