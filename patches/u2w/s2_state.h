#ifndef S2_STATE_H
#define S2_STATE_H

#include <stddef.h>
#include <stdint.h>

/*
 * Switch 2 BLE runtime state placed in stock U2W GATT RAM [0x845f08, 0x845f78)
 * The final byte is reserved for the mode latch. The stock GATT values
 * occupy this area when stock Bluetooth is selected.
 */
#ifdef SW1_MODE
#define SW1_PENDING_Q_CAP  16u
#define SW1_PENDING_Q_MASK (SW1_PENDING_Q_CAP - 1u)

typedef struct {
    uint16_t addr;            /* SPI flash offset (0x0000..0xFFFF) for subcmd 0x10 */
    uint8_t  subcmd;
    uint8_t  param;           /* rlen for 0x10 SPI read; arg0 for 0x31 get lights */
} sw1_pending_rsp_t;

typedef struct {
    uint8_t cccd_in30[2];     /* Input 0x30 (Standard full + IMU) CCCD */
    uint8_t cccd_in21[2];     /* Input 0x21 (Subcommand reply) CCCD */
    uint8_t cccd_in3f[2];     /* Input 0x3F (Simple HID) CCCD */
    uint8_t cccd_bat[2];      /* Battery Level (0x2A19) CCCD */
    uint8_t cccd_svc[2];      /* GATT Service Changed (0x2A05) CCCD */
    uint8_t bat_level;        /* Battery Level attribute value (0..100%) */
    uint8_t proto_mode;       /* HID Protocol Mode attribute value (0x01 = Report) */
    uint8_t dummy_val[4];     /* Generic attribute value buffer */
    uint8_t input_mode;       /* Current Switch 1 report mode (0x3F or 0x30) */
    uint8_t imu_enabled;      /* 1 = include live IMU samples in 0x30 reports */
    uint8_t vib_enabled;      /* 1 = HD rumble active */
    uint8_t player_lights;    /* Stored player LED mask from subcmd 0x30 */
    uint8_t report_timer;     /* Wrapping 0..255 counter for 0x30 / 0x21 reports */
    uint8_t vib_cnt;          /* Vibrator report nibble state */
    uint8_t flags;            /* SW1_FLAG_* runtime state bits */
    uint8_t last_bat_pct;     /* Last battery % notified over Battery Service */
    uint8_t q_head;           /* Pending 0x21 response ring head */
    uint8_t q_tail;           /* Pending 0x21 response ring tail */
    uint8_t q_count;          /* Pending 0x21 response ring count */
    uint8_t has_last_simple;  /* 1 = last_simple holds previous 0x3F payload */
    uint8_t simple_idle_div;  /* Periodic keepalive counter for 0x3F mode */
    uint8_t last_simple[11];  /* Previous 0x3F report body for change detection */
    uint8_t usb_stream;       /* Wired USB: 1 = stream 0x30 reports (after 0x80 0x04) */
    uint8_t usb_pend81;       /* Wired USB: 0x80 command whose 0x81 reply is awaiting EP4 */
    uint16_t usb_last_tick;   /* Wired USB: (REG_SYSTEM_TICK >> 10) of the last 0x30 report */
    sw1_pending_rsp_t pending_q[SW1_PENDING_Q_CAP]; /* Back-to-back subcommand reply FIFO */
} s2_state_t;

#define S2_STATE_BYTES sizeof(s2_state_t)
#else
typedef struct {
    uint8_t valid;      /* 0=empty, 2=flash read [rlen, addr(4)], 3=const payload id */
    uint8_t cmd;
    uint8_t transport;
    uint8_t sub;
    uint8_t via_vib;
    uint8_t data[5];    /* flash: [rlen, addr0..3]; const: [const_id] */
} __attribute__((packed)) s2_pending_q_t; /* 10 B, not padded to 12 by TC32 */

typedef struct {
    /* Pairing scratch is only live during 0x15 handshake; IMU state only when streaming. */
    union {
        struct {
            uint8_t pending_ltk[16];
            uint8_t pending_host_addr[6];
        } pair;
        struct {
            int32_t q[4];          /* Q20 unit quaternion [w, x, y, z] */
            uint16_t last_tick16;  /* (REG_SYSTEM_TICK >> 10), 15625 Hz */
            uint16_t sample_time12;/* 12-bit ~960 Hz accumulated motion timestamp */
            uint16_t sample_frac;  /* Q16 fractional accumulator for 960 Hz */
            uint8_t valid;
        } imu;
    } scratch;
    uint16_t window_start_tick;    /* wake or pairing window start (tick >> 16) */
    uint8_t ltk[16];               /* active bonded LTK = A1 ^ B1 */
    uint8_t host_addr[6];          /* bonded console identity addr (LE) */
    uint8_t cccd_common[2];        /* handle 0x000b */
    uint8_t cccd_pro2[2];          /* handle 0x000f */
    uint8_t cccd_resp1[2];         /* handle 0x001b */
    uint8_t cccd_resp2[2];         /* handle 0x001f */
    uint8_t cccd_unk1[2];          /* handle 0x0023 */
    uint8_t cccd_unk2[2];          /* handle 0x0027 */
    uint8_t cccd_aud[2];           /* handle 0x002f */
    uint8_t cccd_svc[2];           /* handle 0x003b */
    uint32_t clock_ms;             /* common input report clock: ms of the 16 MHz system tick */
    uint8_t have_ltk;              /* S2_BOND_* flags */
    uint8_t flags;                 /* S2_FLAG_* runtime state bits */
    uint8_t pairing_stage;         /* 0->1(addr)->2(key)->3(confirm) */
    uint8_t feature_mask;          /* from 0x0c/02 */
    uint8_t enabled_features;      /* from 0x0c/02,04,05 */
    uint8_t report_seq;            /* 0..255 input report counter */
    uint8_t dummy_val[4];          /* dummy read/write buffer */
    /* 2-entry pending response FIFO (slot 0 supports inline <=17B, flash, or const; slot 1 supports flash or const). */
    uint8_t pending_rsp_valid;     /* 1 = inline, 2 = flash read, 3 = const id */
    uint8_t pending_cmd;
    uint8_t pending_transport;
    uint8_t pending_sub;
    uint8_t pending_len;
    uint8_t pending_data[17];      /* inline (max 17B), flash [rlen, addr(4)], or [const_id] */
    s2_pending_q_t pending_q;      /* second FIFO entry for back-to-back init commands */
#ifdef S2_BOND_DIAGNOSTICS
    uint8_t bond_diagnostics;
#endif
} s2_state_t;

/* Exclude trailing alignment padding so clearing state leaves the latch alone. */
#ifdef S2_BOND_DIAGNOSTICS
#define S2_STATE_BYTES (offsetof(s2_state_t, bond_diagnostics) + 1u)
#else
#define S2_STATE_BYTES (offsetof(s2_state_t, pending_q) + sizeof(s2_pending_q_t))
#endif
#endif
typedef char s2_state_fits_in_ram[S2_STATE_BYTES <= 111u ? 1 : -1];

#ifdef HOST_TEST
extern s2_state_t g_s2_test_state;
#define S2_STATE (&g_s2_test_state)
#else
#define S2_STATE ((s2_state_t *)0x00845f08u)
#endif

/* Switch 1 BLE HOGP ATT value handles (used when compiled with -DSW1_MODE) */
#define SW1_H_BAT_LVL       0x0011u
#define SW1_H_IN30          0x001du
#define SW1_H_IN21          0x0021u
#define SW1_H_IN3F          0x0025u
#define SW1_H_OUT01         0x0029u
#define SW1_H_OUT10         0x002cu
#define SW1_BODY_LEN        48u
#define SW1_USB_BODY_LEN    63u   /* Wired USB reports: Report ID + 63 bytes */
#define SW1_SIMPLE_BODY_LEN 11u

/* Stock USB persona latch at 0x84651b: 0 = XInput, 1 = wired D-Input (Hold B),
 * 2 = wired Switch 1 Pro Controller (Hold Y, switch1 builds only). */
#define USB_MODE_DINPUT     1u
#define USB_MODE_SWITCH     2u
#ifdef HOST_TEST
extern uint8_t g_sw1_test_usb;
#define SW1_USB_ACTIVE()    (g_sw1_test_usb != 0u)
#else
#define SW1_USB_ACTIVE()    (*(volatile uint8_t *)0x0084651bu == USB_MODE_SWITCH && \
                             *(volatile uint8_t *)0x00846524u != 0u)
#endif
/* Wired Pro Controller 2 (057e:2069, switch2 builds, Hold Y) transport state. It lives in
 * 32 B reserved below the Elite GAP/HID RAM (stack top lowered by 32 in switch2 links). */
typedef struct {
    uint8_t  stream;     /* 1 after command 03/0D: send Report 0x09 on EP4 every 4 ms */
    uint8_t  rem_len;    /* bulk IN remainder bytes (0x80 = zero-length packet pending) */
    uint16_t last_tick;  /* (REG_SYSTEM_TICK >> 10) of the last input report */
    uint8_t  rem[16];    /* bulk IN remainder (80 B flash-read reply = 64 + 16), or c0 02 data */
} s2_usb_state_t;
#ifdef HOST_TEST
extern s2_usb_state_t g_s2_usb_test_state;
#define S2_USB (&g_s2_usb_test_state)
#else
#define S2_USB ((s2_usb_state_t *)0x00847f40u)
#endif
/* Wired mode memory / console probe (8 B at the top of the wired reserve: the tail of the
 * switch2 S2_USB block, an 8 B reserve in switch1 links). */
typedef struct {
    uint8_t  state;      /* 0 undecided (no VBUS), 1 fixed, 2 probing, 3 probe: detached */
    uint8_t  tries;      /* probe re-enumerations so far */
    uint8_t  confirmed;  /* host traffic seen for the current persona */
    uint8_t  save;       /* 0x80 | mode: wired mode to store in the record */
    uint16_t t0;         /* (REG_SYSTEM_TICK >> 10) at attach / last probe step */
} s2_wm_t;
#ifdef HOST_TEST
extern s2_wm_t g_s2_wm_test_state;
#define S2_WM (&g_s2_wm_test_state)
#else
#define S2_WM ((s2_wm_t *)0x00847f58u)
#endif
#define S2_USB_REPORT_TICKS 62u  /* 4 ms in (tick >> 10) units at 16 MHz */
#define S2_USB_DESC_CFG_LEN 80u
#define S2_USB_DESC_REPORT_LEN 97u
extern const uint8_t s2_usb_dev_desc[18];
extern const uint8_t s2_usb_cfg_desc[S2_USB_DESC_CFG_LEN];
extern const uint8_t s2_usb_report_desc[S2_USB_DESC_REPORT_LEN];
extern const uint8_t s2_usb_info_013000[64];
void s2_usb_begin(void);
void s2_usb_poll(void);
void s2_usb_rumble(const uint8_t *buf, uint16_t len);
void s2_usb_info_c002(uint8_t out[16]);
int  s2_usb_bulk_send(const uint8_t *p, uint8_t len);
void s2_usb_bulk_pump(void);
void s2_handle_command_bytes(uint8_t via_vib_cmd, const uint8_t *data, uint16_t len);
#define SW1_FLAG_RUMBLE_ACTIVE 0x01u
#define PROP_INDICATE       0x20u
#define S2_SLOT_MODE_SW1    S2_SLOT_MODE_S2

/* Exact Switch 2 Pro Controller GATT handles */
#define S2_H_COMMON_INPUT   0x000au
#define S2_H_PRO2_INPUT     0x000eu
#define S2_H_COMMAND        0x0014u
#define S2_H_VIB_COMMAND    0x0016u
#define S2_H_CMD_RESP1      0x001au
#define S2_H_CMD_RESP2      0x001eu

#define BLS_CONN_HANDLE     0x0040u

/* Telink attribute_t (24 bytes, matches stock U2W v1.10 table at 0x1b5c8) */
typedef struct {
    uint16_t attNum;
    uint8_t  perm;
    uint8_t  uuidLen;
    uint32_t attrLen;
    const uint8_t *uuid;
    uint8_t *pAttrValue;
    int (*w)(void *p);
    int (*r)(void *p);
} telink_attr_t;

/* Telink ATT permissions */
#define ATT_PERM_READ       0x01u
#define ATT_PERM_WRITE      0x02u
#define ATT_PERM_RW         0x03u

/* BLE GATT characteristic properties */
#define PROP_READ           0x02u
#define PROP_WRITE_NR       0x04u
#define PROP_WRITE          0x08u
#define PROP_NOTIFY         0x10u

/* Latched at BLE startup. hooks.s reads the same byte for CONNECT_IND validation.
 * 0 = Switch 2 BLE; 1..4 = Stock 8BitDo BLE slots 0..3; 5..8 = Elite BLE slots 0..3. */
#define S2_STOCK_BT (*(volatile uint8_t *)0x00845f77u)
#define S2_BT_ELITE_LATCH     5u   /* >= 5: Stock BLE stack with Elite identity */

#define S2_SLOT_MODE_S2       0u
#define S2_SLOT_MODE_STOCK    1u
#define S2_SLOT_MODE_ELITE    2u
/* Default slot modes: Up=Stock(1), Down=Stock(1), Left=Elite(2), Right=Switch 2(0). */
#define S2_DEFAULT_SLOT_MODES      0x25u
/* Default last-used slot per mode: S2=Right(3), Stock=Up(0), Elite=Left(2). */
#define S2_DEFAULT_LAST_MODE_SLOTS 0x23u

static inline uint8_t s2_slot_mode_get(uint8_t slot_modes, uint8_t slot) {
    uint8_t m = (uint8_t)((slot_modes >> ((slot & 3u) * 2u)) & 3u);
    return m > S2_SLOT_MODE_ELITE ? S2_SLOT_MODE_STOCK : m;
}

static inline uint8_t s2_slot_mode_set(uint8_t slot_modes, uint8_t slot, uint8_t mode) {
    uint8_t shift = (uint8_t)((slot & 3u) * 2u);
    return (uint8_t)((slot_modes & (uint8_t)~(3u << shift)) | ((mode & 3u) << shift));
}

#define S2_BOND_VALID          0x01u
#define S2_BOND_DIRTY          0x02u
#define S2_BOND_READY          0x04u

/* Runtime flags in s2_state_t.flags. */
#define S2_FLAG_WAKE_ACTIVE    0x01u
#define S2_FLAG_ADV_PENDING    0x02u
#define S2_FLAG_BOND_ATTEMPTED 0x04u
#define S2_FLAG_RUMBLE_ACTIVE  0x08u
#define S2_FLAG_PAIRING_OPEN   0x10u
#define S2_FLAG_PENDING_VIB    0x20u

/* Persisted mode flags in flash record byte 30 (version 3 onward). */
#define S2_CFG_BT_STOCK        0x01u /* 0 = Switch 2 BLE, 1 = 8BitDo BLE */
#define S2_CFG_24G_SHIFT       1u
#define S2_CFG_24G_MASK        0x06u /* 0 = XInput, 1 = DInput, 2 = Switch */
#define S2_CFG_BT_SLOT_SHIFT   3u
#define S2_CFG_BT_SLOT_MASK    0x18u /* 0..3 = 8BitDo BLE slots Up/Down/Left/Right */
#define S2_CFG_BT_ELITE        0x20u
#define S2_CFG_MODE_MASK       0x3fu
#define S2_CFG_HAS_BOND        0x80u /* 1 = ltk + host_addr in record are valid */

#define S2_ADV_FORCE_DISCOVERY  0xffu
#define S2_ADV_WAKE_FLAG        0x81u

#ifdef SW1_MODE
extern const telink_attr_t sw1_gatt_table[];
extern const uint8_t sw1_adv_data[29];
extern const uint8_t sw1_scan_rsp[16];
int  sw1_out01_write_cb(void *p);
int  sw1_out10_write_cb(void *p);
int  sw1_send_input_report(void);
void sw1_notify_battery(void);
void sw1_flush_pending_replies(void);
void sw1_on_ble_connect(void);
void sw1_on_ble_disconnect(void);
/* Wired USB Switch 1 Pro Controller (057e:2009) */
extern const uint8_t sw1_usb_dev_desc[18];
extern const uint8_t sw1_usb_cfg_desc[41];
extern const uint8_t sw1_usb_report_desc[203];
void sw1_usb_begin(void);
void sw1_usb_out(const uint8_t *buf, uint32_t len);
void sw1_usb_poll(void);
#endif

/* Shared functions across patch units */
extern const telink_attr_t s2_gatt_table[];
void s2_build_adv_data(uint8_t out[31], uint8_t wake_flag);
int  s2_cmd_write_cb(void *p);
int  s2_vib_cmd_write_cb(void *p);
int  s2_vib_write_cb(void *p);
int  s2_ltk_req_cb(uint16_t conn_handle, uint8_t *rand, uint16_t ediv);
int  s2_send_input_report(void);
void s2_on_ble_connect(void);
void s2_on_ble_disconnect(uint16_t tick, uint8_t pairing);
void s2_startup_advertising(uint16_t tick, uint8_t pairing);
void s2_pairing_advertising(uint16_t tick);
void s2_service_ble(uint16_t tick, uint8_t connected, uint8_t encrypted, uint8_t pairing);
typedef struct {
    uint8_t cfg;
    uint8_t slot_modes;
    uint8_t s2_bond_mask;
    uint8_t last_mode_slots;
    uint8_t slot;
    uint8_t mode;
    uint8_t mac_gen;
    uint8_t wired;           /* record byte 41: saved wired USB mode (USB_MODE_*) */
} s2_bt_boot_t;

void s2_bond_load(void);
uint8_t s2_cfg_load(void);
void s2_cfg_load_bt(s2_bt_boot_t *b);
void s2_cfg_save_flags(uint8_t flags);
int  s2_cfg_save_bt(s2_bt_boot_t *b, uint8_t bump_mac);
uint8_t s2_resolve_bt_boot(s2_bt_boot_t *b, uint8_t dpad, uint8_t face);
void s2_erase_smp_slot(uint32_t addr);
void s2_derive_slot_mac(uint8_t mac[6], uint8_t bt_slot, uint8_t mac_gen);
void elite_gatt_init(void);
void elite_entry_gatt_init(void); /* fixed stub at the start of .cave_elite */
#ifdef S2_BOND_DIAGNOSTICS
void s2_save_bond_diagnostics(void);
#endif
int  s2_l2cap_rx_tap(uint16_t conn_h, uint8_t *raw);
void s2_phy_reset_1m(void);
uint8_t s2_resolve_phy_update(uint8_t cur_phy, uint8_t central_to_pad, uint8_t pad_to_central);
uint8_t csa2_select_channel(const uint8_t *chn_map, uint16_t counter, uint16_t chan_id);

#endif /* S2_STATE_H */
