/*
 * U2W v1.10 Switch 2 BLE hooks & CSA #2 channel selection.
 *
 * Placed in the 12 KiB zero cave at flash 0x0a040..0x0d000 (inside the
 * bootloader-covered Telink code region [0x5000, 0x1ca60)).
 */

#include <stdint.h>
#include "s2_state.h"

/*
 * Resolve an LL_PHY_UPDATE_IND for this single-PHY radio path.
 * Returns the new symmetric PHY (1 = 1M, 2 = 2M) when both directions
 * resolve to the same supported PHY and differ from cur_phy; otherwise 0.
 */
uint8_t s2_resolve_phy_update(uint8_t cur_phy, uint8_t central_to_pad, uint8_t pad_to_central) {
    uint8_t next_rx = central_to_pad ? central_to_pad : cur_phy;
    uint8_t next_tx = pad_to_central ? pad_to_central : cur_phy;
    if (next_rx != next_tx) return 0u;
    if (next_rx != 1u && next_rx != 2u) return 0u;
    if (next_rx == cur_phy) return 0u;
    return next_rx;
}

static inline uint16_t csa2_perm(uint16_t v) {
    v = (uint16_t)(((v & 0xAAAAu) >> 1) | ((v & 0x5555u) << 1));
    v = (uint16_t)(((v & 0xCCCCu) >> 2) | ((v & 0x3333u) << 2));
    v = (uint16_t)(((v & 0xF0F0u) >> 4) | ((v & 0x0F0Fu) << 4));
    return v;
}

static inline uint16_t csa2_mam(uint16_t a, uint16_t b) {
    return (uint16_t)((17u * (uint32_t)a + (uint32_t)b) & 0xFFFFu);
}

static inline uint8_t mod37_u16(uint16_t x) {
    uint32_t q = ((uint32_t)x * 28340u) >> 20;
    return (uint8_t)(x - q * 37u);
}

#ifdef HOST_TEST
extern const uint8_t *host_csa2_remap_table(void);
#define CSA2_REMAP_TABLE  (host_csa2_remap_table())
#else
#define CSA2_REMAP_TABLE  ((const volatile uint8_t *)0x00844b50u)
#endif

/*
 * Called from RAM 0x32b4 on every CSA #2 connection event:
 *   r0 = conn->chn_map (5-byte bitmap)
 *   r1 = conn->event_counter (uint16_t)
 *   r2 = conn->channel_identifier (uint16_t)
 */
#ifndef HOST_TEST
__attribute__((section(".cave.csa2")))
#endif
uint8_t csa2_select_channel(const uint8_t *chn_map, uint16_t counter, uint16_t chan_id) {
    uint16_t x = (uint16_t)(counter ^ chan_id);
    x = csa2_mam(csa2_perm(x), chan_id);
    x = csa2_mam(csa2_perm(x), chan_id);
    x = csa2_mam(csa2_perm(x), chan_id);
    uint16_t prn_e = (uint16_t)(x ^ chan_id);

    uint8_t unmapped = mod37_u16(prn_e);
    if (chn_map[unmapped >> 3] & (uint8_t)(1u << (unmapped & 7u))) {
        return unmapped;
    }

    uint8_t n = CSA2_REMAP_TABLE[37];
    if (n == 0u) {
        return 0u;
    }
    uint8_t idx = (uint8_t)(((uint32_t)n * (uint32_t)prn_e) >> 16);
    return CSA2_REMAP_TABLE[idx];
}

#ifndef HOST_TEST

/* Stock U2W v1.10 symbols resolved by link.ld */
extern void stock_ll_init_slave(void);
extern void stock_att_set_table(const void *tbl);
extern int  stock_smp_init(void);
extern void stock_ll_reg_ltk_cb(void *cb);
extern int  stock_ll_set_adv_data(const uint8_t *p, uint8_t len);
extern void stock_ll_set_scan_rsp(const uint8_t *p, uint8_t len);
extern int  stock_ll_set_adv_enable(int en);
extern int  stock_disconn_check(void);
extern void stock_gatt_init(void);
extern int  stock_bond_count(void);
extern int  stock_gatt_exchange_mtu(uint16_t conn_h, uint16_t mtu);
extern int  stock_conn_param_update(uint16_t min, uint16_t max, uint16_t latency, uint16_t timeout);
extern void stock_batt_notify(void);
extern uint8_t stock_get_battery_pct(void);
extern volatile uint8_t stock_battery_level;
extern void stock_start_pairing(void);
extern int  stock_input_report(void);
extern uint8_t stock_ll_tx_fifo_num(void);
extern void stock_ble_app_loop(void);
extern void stock_24g_init(void);
extern void stock_usb_init(void);
extern uint8_t stock_analog_read(uint8_t addr);
extern void stock_analog_write(uint8_t addr, uint8_t val);
extern void stock_usb_poll(void);
extern int  stock_usb_vbus_poll(int update);
extern void stock_usb_out(const uint8_t *buf, uint32_t len);
extern int  stock_usb_ep4_send(const uint8_t *buf, uint32_t len, uint8_t report_id);
extern void stock_set_rumble(uint8_t left, uint8_t right, uint8_t duration);
/* Fixed entry stubs at the start of .cave_elite (hooks.s). */
extern int  elite_entry_notify(uint32_t conn, uint32_t handle, const uint8_t *value, int len);
extern uint8_t stock_is_non_ble(void);
/* Peer MCU UART request: cmd, payload, payload length, reply callback (Thumb address), arg. */
extern int  stock_uart_request(uint8_t cmd, const uint8_t *payload, uint32_t len, const void *cb, uint32_t arg);
#ifdef S2_BOND_DIAGNOSTICS
extern uint8_t stock_profile_led_slot(void);
#endif

extern const uint8_t s2_scan_rsp[16];
extern const uint8_t elite_adv_data[28];
extern const uint8_t elite_scan_rsp[28];

#define REG_CSA2_EN       (*(volatile uint8_t  *)0x00844969u)
#define REG_USB_VBUS      (*(volatile uint8_t  *)0x00800598u)
#define REG_LL_FEAT_LO    (*(volatile uint32_t *)0x00844a04u)
#define BLTTCON           ((volatile uint8_t   *)0x00844af0u)
#define REG_CSA2_CB       (*(volatile uint32_t *)0x00844b78u)
#define BLT_CONN_PHY      ((volatile uint8_t   *)0x00844b7cu)
#define REG_PHY_HW        (*(volatile uint8_t  *)0x00844b86u)
#define REG_PHY_UPDATE_CB (*(volatile uint32_t *)0x00844b88u)
#define REG_PHY_SWITCH_CB (*(volatile uint32_t *)0x00844b8cu)
#define REG_ATT_RX_MTU    (*(volatile uint16_t *)0x00844d8cu)
#define REG_ATT_DISC_HOLD (*(volatile uint8_t  *)0x00844d94u)
#define REG_SMP_SEC_REQ0   (*(volatile uint8_t  *)0x00844f28u)
#define REG_SMP_SEC_REQ1   (*(volatile uint8_t  *)0x00844f29u)
#define REG_SMP_FLASH_ADDR (*(volatile uint32_t *)0x00844f68u)
#define REG_PAIR_MODE     (*(volatile uint8_t  *)0x00845fa0u)
#define REG_SYSTEM_TICK   (*(volatile uint32_t *)0x00800740u)
#define REG_LL_STATE     (*(volatile uint8_t  *)0x0084495fu)
#define REG_LL_ENC_STATE (*(volatile uint8_t  *)0x00844c3du)
#define REG_APP_CONNECTED (*(volatile uint32_t *)0x0084445cu)
#define REG_24G_MODE     (*(volatile uint8_t  *)0x0084615du)
#define USB_REGS         ((volatile uint8_t   *)0x00846518u)
/* USB_REGS[1] = 0x846519 (state), USB_REGS[3] = 0x84651b (dinput), USB_REGS[12] = 0x846524 (active) */

#define REG8(a)           (*(volatile uint8_t  *)(a))
#define REG16(a)          (*(volatile uint16_t *)(a))
#define REG32(a)          (*(volatile uint32_t *)(a))

#define LL_FEAT_CSA2_BIT  (1u << 14)
#define LL_FEAT_2M_PHY    (1u << 8)
#define LL_FEAT_CONN_PRM  (1u << 1)

/* Exact TLSR8258 BLE 1M / 2M PHY baseband & modem register switch (from Telink liblt_8258) */
static void rf_ble_switch_phy_1m_2m(uint8_t phy) {
    static const struct { uint16_t off; uint8_t v1m; uint8_t v2m; } kRegs[] = {
        { 0x1220u, 0x16u, 0x04u }, { 0x1221u, 0x0au, 0x2au },
        { 0x1222u, 0x20u, 0x43u }, { 0x1223u, 0x23u, 0x06u },
        { 0x124au, 0x0eu, 0x89u }, { 0x124bu, 0x09u, 0x06u },
        { 0x1254u, 0x89u, 0x0eu }, { 0x1255u, 0x06u, 0x09u },
        { 0x1256u, 0x8cu, 0x0cu }, { 0x1257u, 0x07u, 0x08u },
        { 0x1273u, 0x01u, 0x01u },
        { 0x1236u, 0xb7u, 0xb7u }, { 0x1237u, 0x8eu, 0x8eu },
        { 0x1238u, 0xc4u, 0xc4u }, { 0x1239u, 0x71u, 0x71u },
        { 0x0402u, 0x46u, 0x4cu }, { 0x0404u, 0xf5u, 0xe5u },
        { 0x0405u, 0x04u, 0x04u }, { 0x0420u, 0x1eu, 0x1eu },
    };
    uint8_t is2m = (phy == 2u);
    for (unsigned i = 0; i < sizeof(kRegs) / sizeof(kRegs[0]); i++) {
        REG8(0x00800000u + kRegs[i].off) = is2m ? kRegs[i].v2m : kRegs[i].v1m;
    }
    REG32(0x00800460u) = is2m ? 0x61514636u : 0x5f4f4434u;
    REG16(0x00800464u) = is2m ? 0x786du : 0x766bu;
}

void s2_phy_reset_1m(void) {
    BLT_CONN_PHY[1] = 1u; /* conn_cur_phy = 1M */
    BLT_CONN_PHY[2] = 1u; /* conn_next_phy = 1M */
    BLT_CONN_PHY[7] = 0u; /* phy_update_pending = 0 */
    if (REG_PHY_HW != 1u) {
        rf_ble_switch_phy_1m_2m(1u);
        REG_PHY_HW = 1u;
    }
}

static void s2_phy_schedule_update(uint8_t phy, uint16_t instant) {
    BLT_CONN_PHY[2] = phy;
    BLT_CONN_PHY[7] = 1u;
    /* Arm Telink's native connUpdate_mapUpdate_proc (0x169f0): blttcon[30..31]=instant, [1]=3 */
    BLTTCON[30] = (uint8_t)(instant & 0xffu);
    BLTTCON[31] = (uint8_t)((instant >> 8) & 0xffu);
    BLTTCON[1] = 3u;
}

/* Stock LL RX has already authenticated/decrypted the PDU and checked its length. */
void s2_handle_phy_update(const uint8_t *pdu) {
    uint8_t next = s2_resolve_phy_update(BLT_CONN_PHY[1], pdu[3], pdu[4]);
    if (next != 0u) {
        uint16_t instant = (uint16_t)pdu[5] | ((uint16_t)pdu[6] << 8);
        s2_phy_schedule_update(next, instant);
    }
}

/* Called by Telink's connUpdate_mapUpdate_proc (0x16aa4) at exact event_counter == instant */
int s2_phy_update_cb(void) {
    BLT_CONN_PHY[1] = BLT_CONN_PHY[2];
    BLT_CONN_PHY[7] = 0u;
    return 0;
}

/* Called from SRAM brx (0x3246) on every connection event right after rf_set_channel */
int s2_phy_switch_cb(void) {
    uint8_t target = BLT_CONN_PHY[1];
    if (target != REG_PHY_HW && (target == 1u || target == 2u)) {
        rf_ble_switch_phy_1m_2m(target);
        REG_PHY_HW = target;
    }
    return 0;
}

/* Hooked at 0xd58e (replaces `tjl 0x161bc`) */
extern void stock_matrix_set_all_columns(uint8_t high);
extern void stock_matrix_set_column(uint8_t column, uint8_t high);
extern uint8_t stock_matrix_read_rows(void);
extern void stock_delay_us(uint32_t us);

static uint8_t s2_sample_matrix(uint8_t col, uint8_t row_mask) {
    /* Row bit 0 (0x01) on cols 1..4 = D-pad Up, Left, Down, Right.
     * Row bit 1 (0x02) on cols 1..4 = Face X, Y, A, B. */
    stock_matrix_set_all_columns(1u);
    stock_matrix_set_column(col, 0u);
    stock_delay_us(6u);
    uint8_t pressed = (stock_matrix_read_rows() & row_mask) != 0u;
    stock_matrix_set_all_columns(0u);
    stock_delay_us(6u);
    return pressed;
}

/* 8 KiB ping-pong Telink SMP regions for universal D-pad slots 0..3 (Up/Down/Left/Right). */
static const uint32_t kSmpSlotAddr[4] = {
    0x00074000u,
    0x0006e000u,
    0x00070000u,
    0x00072000u,
};

static uint8_t s2_scan_cols(const uint8_t *cols, uint8_t count, uint8_t row_mask) {
    for (uint8_t i = 0; i < count; i++) {
        if (s2_sample_matrix(cols[i], row_mask)) return i;
    }
    return 0xffu;
}

/* Hooked at 0xd570 (replaces no-op `tjl 0xfce0(mac, 6)` before LL MAC init).
 * Resolves universal D-pad slot + BLE mode, persists selection, clears/bumps
 * pairing identity on mode change or Pair, and derives mac[6]. */
void s2_bt_mac_init_hook(uint8_t mac[6], uint8_t len) {
    (void)len;
    static const uint8_t kDpadCols[4] = { 1u, 3u, 2u, 4u }; /* Up, Down, Left, Right */
    static const uint8_t kFaceCols[3] = { 2u, 4u, 1u };     /* Y=S2(0), B=Stock(1), X=Elite(2) */
    uint8_t dpad = 0xffu;
    uint8_t face = 0xffu;
#ifndef S2_BOND_DIAGNOSTICS
    /* Ignore face/D-pad holds when booting on USB VBUS (e.g. Hold B + USB for wired D-Input)
     * so wired boot triggers never alter saved BLE mode or erase Bluetooth bonds. */
    if ((*(volatile uint8_t *)0x00800598u & 0x02u) == 0u)
#endif
    {
        dpad = s2_scan_cols(kDpadCols, 4u, 0x01u);
        face = s2_scan_cols(kFaceCols, 3u, 0x02u);
    }

    s2_bt_boot_t prev, boot;
    s2_cfg_load_bt(&prev);
    boot = prev;
    uint8_t mode_changed = s2_resolve_bt_boot(&boot, dpad, face);
    if (mode_changed) {
        boot.s2_bond_mask &= (uint8_t)~(1u << boot.slot);
    }
    if (!s2_cfg_save_bt(&boot, (REG_PAIR_MODE == 1u) || mode_changed)) {
        boot = prev;
#ifdef SW1_MODE
    } else if (mode_changed) {
        s2_erase_smp_slot(kSmpSlotAddr[boot.slot]);
    }
#else
    } else if (mode_changed && boot.mode != S2_SLOT_MODE_S2) {
        s2_erase_smp_slot(kSmpSlotAddr[boot.slot]);
    }
#endif
    s2_derive_slot_mac(mac, boot.slot, boot.mac_gen);
#ifdef SW1_MODE
    /* Distinct BLE address bit for Switch 1 HOGP slots so reflashing between
     * switch1 and switch2 never reuses stale GATT caches, while Stock/Elite keep theirs. */
    if (boot.mode == S2_SLOT_MODE_S2) {
        mac[1] ^= 0x08u;
    }
#endif
    S2_STOCK_BT = boot.mode == S2_SLOT_MODE_ELITE ? (uint8_t)(S2_BT_ELITE_LATCH + boot.slot)
                : (boot.mode == S2_SLOT_MODE_STOCK ? (uint8_t)(1u + boot.slot) : 0u);
}

__attribute__((section(".cave.init")))
void ble_init_hook(void) {
    stock_ll_init_slave();
    if (S2_STOCK_BT) return;

    uint8_t *p = (uint8_t *)S2_STATE;
    for (unsigned i = 0; i < S2_STATE_BYTES; i++) {
        p[i] = 0u;
    }
#ifdef SW1_MODE
    S2_STATE->input_mode = 0x3fu;
    S2_STATE->vib_enabled = 1u;
    S2_STATE->proto_mode = 0x01u;
    S2_STATE->last_bat_pct = 0xffu;
#else
    s2_bond_load();
#endif
    REG_CSA2_EN = 1u;
    REG_LL_FEAT_LO |= LL_FEAT_CSA2_BIT | LL_FEAT_2M_PHY | LL_FEAT_CONN_PRM;
    REG_CSA2_CB = (uint32_t)&csa2_select_channel;
    REG_PHY_HW = 1u;
    BLT_CONN_PHY[1] = 1u;
    BLT_CONN_PHY[2] = 1u;
    BLT_CONN_PHY[7] = 0u;
    REG_PHY_UPDATE_CB = (uint32_t)&s2_phy_update_cb;
    REG_PHY_SWITCH_CB = (uint32_t)&s2_phy_switch_cb;
}

/* Hooked at 0xd59a (replaces `tjl 0xd75c`) */
void s2_gatt_init_hook(void) {
    if (S2_STOCK_BT) {
        elite_entry_gatt_init();
        stock_gatt_init();
        return;
    }
#ifdef SW1_MODE
    stock_att_set_table(sw1_gatt_table);
    REG_ATT_RX_MTU = 158u;
#else
    stock_att_set_table(s2_gatt_table);
    REG_ATT_RX_MTU = 512u;       /* Switch 2 requires ATT_EXCHANGE_MTU_RSP == 512 (effective MTU clamped to 158 in l2cap_rx_tap) */
#endif
    REG_ATT_DISC_HOLD = 0u;      /* Disable 300 ms post-discovery notify hold-off */
}

/* Hooked at 0xd5aa (replaces `tjl 0x19fc8`) */
int s2_smp_init_hook(void) {
#ifdef SW1_MODE
    if (S2_STOCK_BT) {
        REG_SMP_FLASH_ADDR = kSmpSlotAddr[(S2_STOCK_BT - 1u) & 3u];
        return stock_smp_init();
    }
    s2_bt_boot_t boot;
    s2_cfg_load_bt(&boot);
    REG_SMP_FLASH_ADDR = kSmpSlotAddr[boot.slot & 3u];
    int r = stock_smp_init();
    *(volatile uint32_t *)0x00844a30u = (uint32_t)&s2_l2cap_rx_tap;
    return r;
#else
    if (S2_STOCK_BT) {
        REG_SMP_FLASH_ADDR = kSmpSlotAddr[(S2_STOCK_BT - 1u) & 3u];
    }
    int r = stock_smp_init();
    if (S2_STOCK_BT) return r;
    REG_SMP_SEC_REQ0 = 0u;       /* Suppress SMP Security Request (0x0b) on connect */
    REG_SMP_SEC_REQ1 = 0u;
    stock_ll_reg_ltk_cb((void *)&s2_ltk_req_cb);
    /* Bound Telink's negotiated ATT MTU after processing the request. */
    *(volatile uint32_t *)0x00844a30u = (uint32_t)&s2_l2cap_rx_tap;
    return r;
#endif
}

/* Hooked at 0xd5b2 (replaces `tjl 0x158b4`) */
void s2_adv_data_hook(const uint8_t *orig_p, uint8_t orig_len) {
    if (S2_STOCK_BT >= S2_BT_ELITE_LATCH) {
        stock_ll_set_adv_data(elite_adv_data, sizeof(elite_adv_data));
        return;
    }
    if (S2_STOCK_BT) {
        stock_ll_set_adv_data(orig_p, orig_len);
        return;
    }
#ifdef SW1_MODE
    stock_ll_set_adv_data(sw1_adv_data, sizeof(sw1_adv_data));
#else
    s2_startup_advertising((uint16_t)(REG_SYSTEM_TICK >> 16), REG_PAIR_MODE == 1u);
#endif
}

/* Hooked at 0xd5ba (replaces `tjl 0x15938`) */
void s2_scan_rsp_hook(const uint8_t *orig_p, uint8_t orig_len) {
    if (S2_STOCK_BT >= S2_BT_ELITE_LATCH) {
        stock_ll_set_scan_rsp(elite_scan_rsp, (uint8_t)(elite_scan_rsp[0] + 1u));
        return;
    }
    if (S2_STOCK_BT) {
        stock_ll_set_scan_rsp(orig_p, orig_len);
        return;
    }
#ifdef SW1_MODE
    stock_ll_set_scan_rsp(sw1_scan_rsp, sizeof(sw1_scan_rsp));
#else
    stock_ll_set_scan_rsp(s2_scan_rsp, 16u);
#endif
}

/* Hooked at 0xd5be (replaces `tjl 0x1a018`): return 0 -> always use ADV_IND */
int s2_bond_count_hook(void) {
#ifdef SW1_MODE
    return stock_bond_count();
#else
    return S2_STOCK_BT ? stock_bond_count() : 0;
#endif
}

/* Hooked at 0xd632 (replaces `tjl 0x15768` at end of cold BLE startup):
 * when cold-booting on USB VBUS, keep BLE advertising off so plugging into a PC
 * does not broadcast Switch 2 wake-up / BLE reconnect beacons for 100 ms before
 * stock_usb_vbus_poll shuts BLE down. Unplugging USB later re-enables adv at 0x10e6e. */
int s2_adv_enable_hook(int en) {
    if (en && (REG_USB_VBUS & 0x02u)) en = 0;
    return stock_ll_set_adv_enable(en);
}

/* Hooked at 0xd48a (replaces `tjl 0x187f0` in connect cb) */
int s2_connect_mtu_hook(uint16_t conn_h, uint16_t mtu) {
    if (S2_STOCK_BT) return stock_gatt_exchange_mtu(conn_h, mtu);
#ifdef SW1_MODE
    sw1_on_ble_connect();
    return stock_gatt_exchange_mtu(conn_h, 158u);
#else
    s2_on_ble_connect();
    /* Let Switch 2 initiate ATT_EXCHANGE_MTU_REQ */
    return 0;
#endif
}

/* Hooked at 0xd4ea (replaces `tjl 0x10e94` in disconnect cb) */
int s2_disconnect_hook(void) {
    if (!S2_STOCK_BT) {
#ifdef SW1_MODE
        sw1_on_ble_disconnect();
#else
        s2_on_ble_disconnect((uint16_t)(REG_SYSTEM_TICK >> 16), REG_PAIR_MODE == 1u);
#endif
    }
    return stock_disconn_check();
}

/* Hooked at 0xd496 (connection parameter update). */
int s2_conn_param_hook(uint16_t min, uint16_t max, uint16_t latency, uint16_t timeout) {
#ifdef SW1_MODE
    return stock_conn_param_update(min, max, latency, timeout);
#else
    return S2_STOCK_BT ? stock_conn_param_update(min, max, latency, timeout) : 0;
#endif
}

void s2_batt_notify_hook(void) {
    if (S2_STOCK_BT) stock_batt_notify();
#ifdef SW1_MODE
    else sw1_notify_battery();
#endif
}

/* Stock and Xbox BLE share the readable Battery Level characteristic (0x2A19).
 * The stock notifier sends a fresh sample without updating that value. */
uint8_t s2_refresh_stock_battery_level(void) {
    uint8_t pct = stock_get_battery_pct();
    stock_battery_level = pct;
    return pct;
}

int s2_input_report_hook(void) {
#if !defined(SW1_MODE) && !defined(S2_BOND_DIAGNOSTICS)
    if (SW1_USB_ACTIVE()) return 0; /* wired Pro 2: Report 0x09 is paced by s2_usb_poll */
#endif
    if (S2_STOCK_BT) {
        /* Cap LL TX FIFO backlog (> 1 pending) without blocking the 1 unACKed
         * in-flight packet awaiting host NESN ACK on the next BLE event. */
#ifndef S2_BOND_DIAGNOSTICS
        if (USB_REGS[12] == 0u && stock_ll_tx_fifo_num() > 1u) return 1;
#else
        if (stock_ll_tx_fifo_num() > 1u) return 1;
#endif
        return stock_input_report();
    }
#ifdef SW1_MODE
    return sw1_send_input_report();
#else
    return s2_send_input_report();
#endif
}

/* Stock pairing can start while already advertising, without redoing BLE init. */
void s2_start_pairing_hook(void) {
#ifndef SW1_MODE
    if (!S2_STOCK_BT) s2_pairing_advertising((uint16_t)(REG_SYSTEM_TICK >> 16));
#endif
    stock_start_pairing();
}

/* Called after the Telink BLE stack has run for this iteration. */
void s2_ble_app_loop_hook(void) {
    stock_ble_app_loop();
#ifdef SW1_MODE
    if (!S2_STOCK_BT && S2_STATE->q_count > 0u) {
        sw1_flush_pending_replies();
    }
#else
    if (S2_STOCK_BT) return;
    uint8_t connected = (REG_LL_STATE & 2u) || REG_APP_CONNECTED;
#ifndef S2_BOND_DIAGNOSTICS
    if ((S2_STATE->flags & (S2_FLAG_WAKE_ACTIVE | S2_FLAG_ADV_PENDING | S2_FLAG_PAIRING_OPEN)) ||
        (S2_STATE->have_ltk & S2_BOND_READY))
#endif
    {
        /* The stock LL_START_ENC_RSP handler sets encryption state to 5. */
        s2_service_ble((uint16_t)(REG_SYSTEM_TICK >> 16), connected,
                       connected && REG_LL_ENC_STATE == 5u, REG_PAIR_MODE == 1u);
    }
#ifdef S2_BOND_DIAGNOSTICS
    if (connected) s2_save_bond_diagnostics();
#endif
#endif
}

/* Hooked at 0xd9ec (replaces `tjl 0xff94` for 2.4G / USB startup). */
void s2_24g_init_hook(void) {
    stock_24g_init();
    /* Home + B = DInput (1), Home + X = XInput (0), Home + Y = Switch (2), Home = last used. */
    static const uint8_t k24gCols[3] = { 4u, 1u, 2u }; /* B > X > Y precedence */
#ifndef S2_BOND_DIAGNOSTICS
    uint8_t sel = (*(volatile uint8_t *)0x00800598u & 0x02u) == 0u
                ? s2_scan_cols(k24gCols, 3u, 0x02u) : 0xffu;
#else
    uint8_t sel = s2_scan_cols(k24gCols, 3u, 0x02u);
#endif
    uint8_t cfg = s2_cfg_load();
    uint8_t mode = sel < 3u ? (uint8_t)(sel ^ (sel < 2u))
                            : (uint8_t)((cfg & S2_CFG_24G_MASK) >> S2_CFG_24G_SHIFT);
    if (mode > 2u) mode = 0u;
    uint8_t new_cfg = (uint8_t)((cfg & (uint8_t)~S2_CFG_24G_MASK)
                                | ((uint8_t)(mode << S2_CFG_24G_SHIFT) & S2_CFG_24G_MASK));
    if (new_cfg != cfg) {
        s2_cfg_save_flags(new_cfg);
    }
    REG_24G_MODE = mode;
}

#ifndef S2_BOND_DIAGNOSTICS
/* Wired USB D-Input (2dc8:6012) hooks.
 * Hold B while plugging in USB (cold boot or hot-plug) to enumerate as 34-byte
 * D-Input + 6-axis gyro + rumble; latch clears automatically on USB detach. */

#ifdef SW1_MODE
#define S2_WIRED_BEGIN() sw1_usb_begin()
#else
#define S2_WIRED_BEGIN() s2_usb_begin()
#endif
#define S2_WM_TICK()     ((uint16_t)(REG_SYSTEM_TICK >> 10))   /* 15625 Hz, wraps after 4.19 s */

static void s2_wired_set_mode(uint8_t mode) {
    if (mode == USB_MODE_SWITCH) S2_WIRED_BEGIN();
    USB_REGS[3] = mode;
}

/* Wired mode choice, once per USB attach (issue #8):
 *   Hold B = D-Input, Hold Y = Switch (Switch 1 Pro / Pro Controller 2), Hold X = XInput;
 *   a held choice is saved (record byte 41) and used for later plain plug-ins.
 * With XInput saved, probe like the U2BT: XInput for 1 s, then re-enumerate as Switch for
 * 3 s, until the host talks back (any EP5 OUT / Pro 2 vendor request), up to 10 switches. */
static void s2_usb_check_vbus(void) {
    s2_wm_t *w = S2_WM;
    if (!(REG_USB_VBUS & 0x02u)) {
        USB_REGS[3] = 0u;
        w->state = 0u;
        return;
    }
    if (w->state || USB_REGS[1] || USB_REGS[3]) return;
    static const uint8_t kWiredCols[3] = { 4u, 2u, 1u }; /* B > Y > X */
    uint8_t sel = s2_scan_cols(kWiredCols, 3u, 0x02u);
    uint8_t mode;
    w->state = 1u;
    w->tries = 0u;
    w->confirmed = 0u;
    w->t0 = S2_WM_TICK();
    if (sel < 3u) {
        mode = sel == 2u ? 0u : (uint8_t)(sel + 1u);  /* B 1, Y 2, X 0 */
        w->save = (uint8_t)(0x80u | mode);
    } else {
        s2_bt_boot_t b;
        s2_cfg_load_bt(&b);
        mode = b.wired > USB_MODE_SWITCH ? 0u : b.wired;
        if (mode == 0u) w->state = 2u;                  /* probe XInput <-> Switch */
    }
    s2_wired_set_mode(mode);
}

#ifdef SW1_MODE
static void s2_usb_ep_bufs(void) {
    /* Stock USB init packs EP4 @0x50 and EP5 @0x70 (32 B each), so 64 B Switch IN reports
     * overrun into EP5. Give EP4 IN and EP5 OUT 64 B each at the bottom of USB RAM. */
    if (USB_REGS[3] == USB_MODE_SWITCH) {
        REG8(0x0080012cu) = 0x00u;
        REG8(0x0080012du) = 0x40u;
    }
}
#endif

static void s2_usb_reinit(void) {
    stock_usb_init();
#ifdef SW1_MODE
    s2_usb_ep_bufs();
#endif
}

/* From the VBUS hook (every 100 ms): deferred record save (a sector erase stalls the CPU, so wait
 * until enumeration is over) and the probe's disconnect / re-enumerate steps. */
static void s2_wired_service(void) {
    s2_wm_t *w = S2_WM;
    uint16_t dt = (uint16_t)(S2_WM_TICK() - w->t0);
    if (w->save && dt > 31250u) {                       /* 2 s */
        s2_bt_boot_t b;
        s2_cfg_load_bt(&b);
        b.wired = w->save & 3u;
        w->save = 0u;
        (void)s2_cfg_save_bt(&b, 0u);
    }
    if (w->state == 2u && !w->confirmed &&
        dt > (USB_REGS[3] ? 46875u : 15625u)) {        /* Switch 3 s, XInput 1 s */
        stock_analog_write(0x0bu, (uint8_t)(stock_analog_read(0x0bu) & 0x7fu)); /* D+ pull-up off */
        w->state = 3u;
        w->t0 = S2_WM_TICK();
    } else if (w->state == 3u && dt > 1563u) {          /* 100 ms detached */
        uint8_t next = USB_REGS[3] ? 0u : USB_MODE_SWITCH;
        w->state = 2u;
        if (++w->tries >= 10u) {
            next = 0u;
            w->state = 1u;                              /* give up: stay XInput */
        }
        s2_wired_set_mode(next);
        s2_usb_reinit();                                /* EP setup, pull-up on, state reset */
        w->t0 = S2_WM_TICK();
    }
}

/* Hooked at 0xd94a (replaces `tjl 0x11260`). */
void s2_usb_init_hook(void) {
    /* Runs once per boot (both rear-switch positions, stock main init 0xd94a). S2_WM sits
     * above the RAM stock clears at reset, so drop any stale attach state first. */
    S2_WM->state = 0u;
    S2_WM->save = 0u;
    s2_usb_check_vbus();
    s2_usb_reinit();
}

/* Hooked at 0xd9c2 (replaces `tjl 0x10e14`): sample B on raw VBUS attach before
 * host GET_DESCRIPTOR arrives, and clear the D-Input latch immediately on detach. */
int s2_usb_vbus_hook(int update) {
    s2_usb_check_vbus();
    /* Every 100 ms whatever the USB state: the poll hook only runs once stock sees an active
     * host (0x846519 = 2/3, e.g. after an XInput LED command), which a Switch never sends. */
    s2_wired_service();
    return stock_usb_vbus_poll(update);
}

/* Stock IMU poller 0xe528 (RAM task 0x408) asks the peer MCU for IMU data (UART cmd 0x17,
 * reply stored at 0x846d04 by callback 0xe4b5) every 7.5 ms in the BT switch position, but
 * skips it entirely in the 2.4G position while USB is active. Fill exactly that gap for the
 * wired D-Input / Switch latches, reusing stock's poll timestamp (0x845fa4) and peer-ready
 * flag (0x845f84). 0x846040 != 0 is stock's own 50 ms poller (0xe4dc), so leave it alone. */
static void s2_usb_imu_poll(void) {
    if (USB_REGS[12] && REG8(0x00846040u) == 0u && stock_is_non_ble() && REG8(0x00845f84u) == 1u &&
        (uint32_t)(REG_SYSTEM_TICK - REG32(0x00845fa4u)) > 120000u) {
        REG32(0x00845fa4u) = REG_SYSTEM_TICK;
        stock_uart_request(0x17u, 0, 0u, (const void *)0x0000e4b5u, 0u);
    }
}

/* Hooked at 0xd9a8 (replaces `tjl 0x112c0`). */
void s2_usb_poll_hook(void) {
    if (USB_REGS[3]) {
        s2_usb_imu_poll();
    }
    if (!USB_REGS[3]) {
        stock_usb_poll();
#ifdef SW1_MODE
    } else if (USB_REGS[3] == USB_MODE_SWITCH) {
        s2_usb_ep_bufs();
        sw1_usb_poll();
#else
    } else if (USB_REGS[3] == USB_MODE_SWITCH) {
        /* Pro 2 uses four 64 B endpoints = all 256 B of USB RAM (stock packs them 32 B apart):
         * EP4 IN (HID) 0x00, EP5 OUT (rumble) 0x40, EP6 OUT (bulk cmd) 0x80, EP3 IN (bulk rsp) 0xc0. */
        REG8(0x0080012bu) = 0xc0u;
        REG8(0x0080012cu) = 0x00u;
        REG8(0x0080012du) = 0x40u;
        REG8(0x0080012eu) = 0x80u;
        s2_usb_bulk_pump();
        s2_usb_poll();
#endif
    } else if (USB_REGS[1] == 2u) {
        stock_input_report();
    }
}

/* Hooked at 0xe460 (replaces `tjl 0x188d0` at end of stock_input_report). */
int s2_dinput_notify_hook(uint32_t conn, uint32_t handle, const uint8_t *value, int len) {
    /* Only the D-Input latch sends stock 34-byte reports; Switch mode (2) has its own path. */
    if (USB_REGS[3] == USB_MODE_DINPUT && USB_REGS[12]) {
        return stock_usb_ep4_send(value, 33u, 1u);
    }
    return elite_entry_notify(conn, handle, value, len);
}

/* Hooked at 0x13b0e (replaces `tjl 0x10ea0`). */
void s2_usb_out_hook(const uint8_t *buf, uint32_t len) {
    if (len >= 2u) S2_WM->confirmed = 1u; /* host data: XInput LED/rumble, Switch 0x80/0x01 */
#ifdef SW1_MODE
    if (USB_REGS[3] == USB_MODE_SWITCH) {
        sw1_usb_out(buf, len);
        return;
    }
    stock_usb_out(buf, len);
#else
    /* Pro 2: keep the console's rumble reports away from stock_usb_out, which also feeds
     * every EP5 packet to the 8BitDo vendor-command parser (0x11fd8). */
    if (USB_REGS[3] == USB_MODE_SWITCH) {
#ifndef S2_USB_TRACE
        if (len >= 2u && buf[0] == 0x02u) s2_usb_rumble(buf, (uint16_t)len);
#endif
        return;
    }
    stock_usb_out(buf, len);
#endif
    if (USB_REGS[3] && len >= 3u && buf[0] == 5u) {
        stock_set_rumble(buf[1], buf[2], 0u);
    }
}

#ifndef SW1_MODE
/* ---- Wired Pro Controller 2: bulk IN (EP3), EP0 vendor requests, bulk OUT (EP6) ---- */
#define USB_EP_PTR(ep)  REG8(0x00800110u + (ep))
#define USB_EP_DAT(ep)  REG8(0x00800118u + (ep))
#define USB_EP_CTRL(ep) REG8(0x00800120u + (ep))   /* bit0: busy (write 1 = data ready / ACK) */
#define USB_BULK_IN_EP  3u

static void s2_usb_ep3_write(const uint8_t *p, uint32_t n) {
    USB_EP_PTR(USB_BULK_IN_EP) = 0u;
    for (uint32_t i = 0; i < n; i++) USB_EP_DAT(USB_BULK_IN_EP) = p[i];
    USB_EP_CTRL(USB_BULK_IN_EP) = 1u;
}

/* One command response per bulk transfer: <=64 B now; a reply of >=64 B leaves 0x80|(len-64)
 * (<=16 B, 0 = the zero-length packet ending an exact 64 B transfer) for s2_usb_bulk_pump.
 * Busy -> -1 so s2_proto keeps the reply pending and retries it. */
int s2_usb_bulk_send(const uint8_t *p, uint8_t len) {
    s2_usb_state_t *u = S2_USB;
    if (u->rem_len || (USB_EP_CTRL(USB_BULK_IN_EP) & 1u)) return -1;
    if (len >= 64u) {
        uint8_t r = (uint8_t)(len - 64u);
        for (uint8_t i = 0; i < r; i++) u->rem[i] = p[64u + i];
        u->rem_len = (uint8_t)(0x80u | r);
        len = 64u;
    }
    s2_usb_ep3_write(p, len);
    return 0;
}

void s2_usb_bulk_pump(void) {
    s2_usb_state_t *u = S2_USB;
    if (u->rem_len && !(USB_EP_CTRL(USB_BULK_IN_EP) & 1u)) {
        s2_usb_ep3_write(u->rem, u->rem_len & 0x7fu);
        u->rem_len = 0u;
    }
}

/* Stock control dispatcher 0x1386c(data_stage): setup packet @0x84654c, reply pointer
 * @0x846548 / remaining length @0x846542, streamed 8 B per IN stage by 0x13640.
 * Stock STALLs vendor requests while latched; the Pro 2 console needs three of them. */
extern void stock_usb_setup(uint32_t data_stage);
extern void stock_usb_ctrl_send(void);
#define USB_SETUP ((const volatile uint8_t *)0x0084654cu)

#ifdef S2_USB_TRACE
/* Diagnostic trace in RAM right below S2_USB (survives unplug on battery): magic, bulk command
 * count, then up to 63 (cmd, sub) pairs in arrival order. c0 7f reads it plus S2_USB (148 B)
 * and clears it. */
#define S2_TRACE ((uint8_t *)0x00847ec0u)
#endif

void s2_usb_setup_hook(uint32_t data_stage) {
    if (USB_REGS[3] != USB_MODE_SWITCH || (USB_SETUP[0] & 0x60u) != 0x40u) {
        stock_usb_setup(data_stage);
        return;
    }
    S2_WM->confirmed = 1u; /* Switch 2 console: vendor c0 03 right after SET_CONFIGURATION */
    if (USB_SETUP[0] != 0xc0u) return; /* vendor OUT (40 04 0276): ACK the status stage */
    if (!data_stage) {
        const uint8_t *d = s2_usb_info_013000;   /* c0 03: 64 B device info */
        uint16_t n = 64u;
#ifdef S2_USB_TRACE
        if (USB_SETUP[1] == 0x7fu) { d = S2_TRACE; n = 148u; } else
#endif
        if (USB_SETUP[1] == 0x02u) {             /* c0 02: 16 B type info + BD_ADDR */
            s2_usb_info_c002(S2_USB->rem);
            d = S2_USB->rem;
            n = 16u;
        }
        uint16_t want = (uint16_t)(USB_SETUP[6] | (USB_SETUP[7] << 8));
        *(volatile uint32_t *)0x00846548u = (uint32_t)d;
        *(volatile uint16_t *)0x00846542u = want < n ? want : n;
    }
    stock_usb_ctrl_send(); /* resets the EP0 FIFO pointer and queues the next <=8 B */
#ifdef S2_USB_TRACE
    if (USB_SETUP[1] == 0x7fu) S2_TRACE[0] = 0u; /* the first 8 B are queued: clear for next run */
#endif
}

/* EP6 OUT data (0x13b52 / 0x13b58): the bulk command channel while latched, else stock. */
extern void stock_usb_ep6_rx(uint8_t *buf);
extern void stock_usb_ep6_vendor(uint8_t *buf);

void s2_usb_ep6_hook(uint8_t *buf) {
    if (USB_REGS[3] != USB_MODE_SWITCH) {
        stock_usb_ep6_rx(buf);
        return;
    }
    uint16_t len = (uint16_t)(8u + buf[5]);
#ifdef S2_USB_TRACE
    uint8_t *t = S2_TRACE;
    if (t[0] != 0xa5u) {
        t[0] = 0xa5u;
        t[1] = 0u;
    }
    uint8_t n = t[1];
    if (n < 63u) {
        t[2u + 2u * n] = buf[0];
        t[3u + 2u * n] = buf[3];
        t[1] = (uint8_t)(n + 1u);
    }
#endif
    s2_handle_command_bytes(0u, buf, len > 64u ? 64u : len);
}

void s2_usb_ep6_vendor_hook(uint8_t *buf) {
    if (USB_REGS[3] != USB_MODE_SWITCH) stock_usb_ep6_vendor(buf);
}
#endif /* !SW1_MODE */

/* 145-byte wired D-Input HID report descriptor placed in-place at 0x1bc8c (0 bytes of .cave):
 * matches stock BLE 2dc8:6012 Report ID 0x01 (33B + ID = 34B with gyro & paddles) and
 * Report ID 0x05 (4B rumble), plus vendor Report IDs 0x02/0x81 (63B IN/OUT). */
__attribute__((section(".wired_dinput_desc"), used, aligned(1)))
const uint8_t wired_dinput_desc[145] = {
    0x05,0x01, 0x09,0x05, 0xa1,0x01,
    0x85,0x01,
    0x05,0x01, 0x15,0x00, 0x25,0x07, 0x46,0x3b,0x01, 0x95,0x01, 0x75,0x04, 0x65,0x14, 0x09,0x39, 0x81,0x42,
    0x75,0x01, 0x95,0x04, 0x81,0x01,
    0x15,0x00, 0x26,0xff,0x00, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35, 0x95,0x04, 0x75,0x08, 0x81,0x02,
    0x05,0x02, 0x15,0x00, 0x26,0xff,0x00, 0x09,0xc4, 0x09,0xc5, 0x95,0x02, 0x75,0x08, 0x81,0x02,
    0x05,0x09, 0x19,0x01, 0x29,0x18, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x18, 0x81,0x02,
    0x06,0x00,0xff, 0x09,0x20, 0x75,0x08, 0x95,0x17, 0x81,0x02,
    0x05,0x0f, 0x09,0x70, 0x85,0x05, 0x15,0x00, 0x25,0x64, 0x75,0x08, 0x95,0x04, 0x91,0x02,
    0x06,0x00,0xff, 0x15,0x00, 0x26,0xff,0x00,
    0x85,0x02, 0x09,0x02, 0x75,0x08, 0x95,0x3f, 0x81,0x03,
    0x85,0x81, 0x09,0x03, 0x75,0x08, 0x95,0x3f, 0x91,0x83,
    0xa4,0xb4, 0xa4,0xb4,
    0xc0,
};
#endif /* !S2_BOND_DIAGNOSTICS */

#ifdef S2_BOND_DIAGNOSTICS
/* This return value goes only to the peer's LED display field, not the profile logic. */
uint8_t s2_profile_led_slot_hook(void) {
    uint8_t slot = stock_profile_led_slot();
    if (S2_STOCK_BT || !REG_APP_CONNECTED || stock_is_non_ble()) return slot;

    uint8_t flags = S2_STATE->bond_diagnostics;
    if ((flags & 0x40u) && (REG_SYSTEM_TICK & (1u << 23))) return 6u;
    if (flags & 0x20u) return 2u;
    return (flags & 0x02u) ? 1u : 0u;
}
#endif

#endif /* !HOST_TEST */
