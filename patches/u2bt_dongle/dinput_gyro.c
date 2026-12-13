/*
 * 8BitDo Ultimate 2 Bluetooth 2.4G Receiver (JieLi BR22, stock public v1.03)
 * D-Input 34-byte 6-axis gyro + battery report packer & runtime mode-switch hotkeys.
 *
 * Placed in verified-zero flash cave at 0x1e32000 (540 bytes compiled with pi32v2 clang -Os).
 */

#include <stdint.h>

#ifdef HOST_TEST
#include "host_test_env.h"
#else
#define BASE       0x69b0u
#define USB_MODE   (*(volatile uint32_t *)(BASE + 0x0ccu))
#define ACT_MODE   (*(volatile uint32_t *)(BASE + 0x0c8u))
#define USB_READY  (*(volatile uint8_t  *)(BASE + 0x0e0u))
#define RAD_MODE   (*(volatile uint32_t *)(BASE + 0x108u))
#define SAV_MODE   (*(volatile uint32_t *)(BASE + 0x114u))
#define TX_FLAGS   (*(volatile uint8_t  *)(BASE + 0x01au))
#define RUMBLE_L   (*(volatile uint8_t  *)(BASE + 0x017u))
#define RUMBLE_R   (*(volatile uint8_t  *)(BASE + 0x018u))
#define MODE_ACT   (*(volatile uint8_t  *)(BASE + 0x003u))
#define BATT_BYTE  (*(volatile uint8_t  *)(BASE + 0x3bau))
#define IMU_PTR    ((const volatile uint8_t *)(BASE + 0x3c4u))
#define RX_BTN     (*(volatile uint32_t *)(BASE + 0x3d8u))
#define NVM_MODE   (*(volatile uint16_t *)(BASE + 0xd72u))

/* Unused zeroed BSS gap inside 0x69b0 struct (+0x514..+0x52b) */
#define HK_COMBO   (*(volatile uint32_t *)(BASE + 0x514u))
#define HK_COUNT   (*(volatile uint32_t *)(BASE + 0x518u))
#define RMB_TICKS  (*(volatile uint32_t *)(BASE + 0x51cu))

typedef void (*orig_pack_fn)(uint32_t btn, uint32_t sticks, uint32_t trig, uint8_t *dst);
typedef void (*usb_send_fn)(uint32_t usb_id, uint8_t *buf, uint32_t len);
typedef void (*post_key_fn)(uint32_t ev);
typedef void (*nvm_save_fn)(uint32_t mode);
typedef void (*set_rumble_fn)(uint32_t left, uint32_t right);
typedef void (*orig_vendor_out_fn)(uint8_t *payload, uint32_t len);

#define USB_RX_BUF      ((const volatile uint8_t *)0x14f44u)
#define orig_pack       ((orig_pack_fn)0x1e05842u)
#define usb_send        ((usb_send_fn)0x1e02446u)
#define post_key        ((post_key_fn)0x1e0076au)
#define nvm_save        ((nvm_save_fn)0x1e0b13cu)
#define set_rumble      ((set_rumble_fn)0x1e007aau)
#define orig_vendor_out ((orig_vendor_out_fn)0x1e0199au)
#define orig_boot_led   ((post_key_fn)0x1e00b68u)
#define SEC_PACK        __attribute__((section(".text.pack"), noinline))
#define SEC_SEND        __attribute__((section(".text.send"), noinline))
#define SEC_HOTKEY      __attribute__((section(".text.hotkey"), noinline))
#define SEC_OUT         __attribute__((section(".text.out"), noinline))
#define SEC_LINK        __attribute__((section(".text.link"), noinline))
#define SEC_BOOT        __attribute__((section(".text.boot"), noinline))
#endif

SEC_PACK
void dinput_pack_hook(uint32_t btn, uint32_t sticks, uint32_t trig, uint8_t *dst) {
    if (USB_MODE != 1u) {
        orig_pack(btn, sticks, trig, dst);
        return;
    }

    if (USB_READY != 0u && ACT_MODE == 1u && RAD_MODE == 1u) {
        RAD_MODE = 0u;
        TX_FLAGS |= 0x04u;
        post_key(0x0fu);
    }

    /* In Switch radio mode (RAD_MODE == 0), the controller times out a single rumble
     * packet after ~100 ms. Periodically re-arm TX_FLAGS bit 0 (every 4 reports, ~32-50 ms)
     * while rumble is active (capped at 500 reports without a fresh host packet) so
     * single-shot D-Input 0x05 rumble stays continuous and matches XInput strength. */
    if ((RUMBLE_L | RUMBLE_R) != 0u) {
        uint32_t t = RMB_TICKS + 1u;
        RMB_TICKS = t;
        if (t <= 500u && (t & 0x03u) == 0u) {
            TX_FLAGS |= 0x01u;
        }
    }

    uint8_t hat = 8u;
    uint32_t d = btn & 0x3c0u;
    if      (d == 0x200u) hat = 0u;
    else if (d == 0x240u) hat = 1u;
    else if (d == 0x040u) hat = 2u;
    else if (d == 0x140u) hat = 3u;
    else if (d == 0x100u) hat = 4u;
    else if (d == 0x180u) hat = 5u;
    else if (d == 0x080u) hat = 6u;
    else if (d == 0x280u) hat = 7u;

    dst[0] = hat;
    dst[1] = (uint8_t)(sticks);
    dst[2] = (uint8_t)(sticks >> 8);
    dst[3] = (uint8_t)(sticks >> 16);
    dst[4] = (uint8_t)(sticks >> 24);
    dst[5] = (uint8_t)(trig);       /* wire data[6] = RT */
    dst[6] = (uint8_t)(trig >> 8);  /* wire data[7] = LT */

    uint8_t b0 = 0u, b1 = 0u, b2 = 0u;
    if (btn & 0x00002000u) b0 |= 0x01u; /* A */
    if (btn & 0x00001000u) b0 |= 0x02u; /* B */
    if (btn & 0x04000000u) b0 |= 0x04u; /* PR (wire data[8] bit 2) */
    if (btn & 0x00000010u) b0 |= 0x08u; /* X */
    if (btn & 0x00000020u) b0 |= 0x10u; /* Y */
    if (btn & 0x02000000u) b0 |= 0x20u; /* PL (wire data[8] bit 5) */
    if (btn & 0x00000400u) b0 |= 0x40u; /* LB */
    if (btn & 0x00000800u) b0 |= 0x80u; /* RB */

    if (btn & 0x00004000u) b1 |= 0x01u; /* LT */
    if (btn & 0x00008000u) b1 |= 0x02u; /* RT */
    if (btn & 0x00000008u) b1 |= 0x04u; /* SELECT */
    if (btn & 0x00000001u) b1 |= 0x08u; /* START */
    if (btn & 0x00020000u) b1 |= 0x10u; /* HOME */
    if (btn & 0x00000002u) b1 |= 0x20u; /* L3 */
    if (btn & 0x00000004u) b1 |= 0x40u; /* R3 */

    if (btn & 0x00200000u) b2 |= 0x01u; /* L4 (wire data[10] bit 0) */
    if (btn & 0x40000000u) b2 |= 0x02u; /* R4 (wire data[10] bit 1) */

    dst[7]  = b0;
    dst[8]  = b1;
    dst[9]  = b2;
    dst[10] = 0u;
    dst[11] = 0u;
    dst[12] = 0u;
    dst[13] = BATT_BYTE;

    const volatile uint8_t *imu = IMU_PTR;
    for (uint32_t i = 0; i < 12u; i++) {
        dst[14u + i] = imu[i];
    }
    for (uint32_t i = 26u; i < 33u; i++) {
        dst[i] = 0u;
    }
}

SEC_SEND
void dinput_send_hook(uint32_t usb_id, uint8_t *buf, uint32_t len) {
    if (USB_MODE == 1u) {
        len = 34u;
    }
    usb_send(usb_id, buf, len);
}

SEC_HOTKEY
void hotkey_hook(uint32_t ev) {
    uint32_t combo = RX_BTN & 0x3039u;
    if (combo == 0x1008u || combo == 0x0018u || combo == 0x0028u || combo == 0x0009u) {
        if (HK_COMBO == combo) {
            uint32_t cnt = HK_COUNT;
            if (cnt != 0xFFFFFFFFu) {
                cnt += 1u;
                HK_COUNT = cnt;
                if (cnt >= 220u) {
                    HK_COUNT = 0xFFFFFFFFu;
                    uint32_t mode = 0u;           /* SELECT+Y -> Switch */
                    if      (combo == 0x1008u) mode = 1u; /* SELECT+B -> D-Input */
                    else if (combo == 0x0018u) mode = 3u; /* SELECT+X -> XInput */
                    else if (combo == 0x0009u) mode = 6u; /* SELECT+START -> Default */
                    nvm_save(mode);
                    SAV_MODE = mode;
                    uint32_t m = (mode == 6u) ? 0u : mode;
                    ACT_MODE = m;
                    RAD_MODE = m;
                    TX_FLAGS |= 0x04u;
                    MODE_ACT = 1u;
                    post_key(0x0fu);
                    post_key(0x19u);
                    return;
                }
            }
        } else {
            HK_COMBO = combo;
            HK_COUNT = 0u;
        }
    } else {
        HK_COUNT = 0u;
    }
    post_key(ev);
}

/* Hooked at 0x1e02354 (EP3 OUT tail-jump to 0x1e0199a in 0x1e02336): forward 8BitDo
 * D-Input Report ID 0x05 rumble packets ([0x05, left, right, ...]) to set_rumble(). */
SEC_OUT
void dinput_out_hook(uint8_t *payload, uint32_t len) {
    if (USB_MODE == 1u && len >= 3u && payload[-1] == 0x05u) {
        if (!(payload[0] == 0x66u && payload[1] == 0xaau)) {
            RMB_TICKS = 0u;
            set_rumble(payload[0], payload[1]);
            return;
        }
    }
    orig_vendor_out(payload, len);
}

/* Hooked at 0x1e0a3ec (disconnect & reconnect post_key in 0x1e0a31e):
 *  - on disconnect (ev 19/21) with SAV_MODE != 6: keep ACT_MODE/RAD_MODE = SAV_MODE
 *    and post_key(21) to drop cleanly to idle 2dc8:3109 (avoiding ev 19's full
 *    cpu_reset, ghost gamepads while off, and stale XInput state across sleep);
 *  - on connect (ev 15) with SAV_MODE != 6 and USB_MODE != SAV_MODE (e.g. cold
 *    boot or after idle 2dc8:3109, USB_MODE == 7): stock skips post_key(20)
 *    whenever SAV_MODE != 6, so re-arm ACT_MODE/RAD_MODE/MODE_ACT and post_key(20)
 *    here to switch USB straight into the persisted mode. */
SEC_LINK
void link_event_hook(uint32_t ev) {
    if (ev == 19u || ev == 21u) {
        RUMBLE_L = 0u;
        RUMBLE_R = 0u;
        RMB_TICKS = 0u;
        if (SAV_MODE != 6u) {
            uint32_t mode = SAV_MODE;
            ACT_MODE = mode;
            RAD_MODE = mode;
            post_key(21u);
            return;
        }
    } else if (ev == 15u && SAV_MODE != 6u && USB_MODE != SAV_MODE) {
        uint32_t mode = SAV_MODE;
        ACT_MODE = mode;
        /* ev 20 (0x1e06e9e) re-enumerates USB to RAD_MODE; for D-Input (1),
         * dinput_pack_hook then flips RAD_MODE 1 -> 0 once USB_READY to start IMU. */
        RAD_MODE = mode;
        TX_FLAGS |= 0x04u;
        MODE_ACT = 1u;
        post_key(20u);
    }
    post_key(ev);
}

/* Hooked at 0x1e0aca4 (boot set_led_raw(0) after NVM load & paired-MAC init):
 * restore the last hotkey-saved 2.4G mode (0=Switch, 1=D-Input, 3=XInput) from
 * flash-backed NVM_MODE (BASE + 0xd72 = mode + 0xa5) into SAV_MODE and RAD_MODE,
 * and boot cleanly in idle 2dc8:3109 (USB_MODE = 7) while keeping stock ACT_MODE
 * for radio init. Keeping RAD_MODE != 7 ensures 0x1e0a3dc does not skip
 * link_event_hook(15) on controller connect, which then switches USB straight
 * into SAV_MODE. Unpaired dongles (USB_MODE == 7) and Default/blank NVM (mode 6
 * or invalid) keep stock boot defaults untouched. */
SEC_BOOT
void boot_mode_hook(uint32_t arg) {
    orig_boot_led(arg);
    if (USB_MODE == 7u) {
        return;
    }
    uint32_t mode = (uint16_t)(NVM_MODE - 0xa5u);
    if (mode == 0u || mode == 1u || mode == 3u) {
        SAV_MODE = mode;
        RAD_MODE = mode;
        USB_MODE = 7u;
    }
}
