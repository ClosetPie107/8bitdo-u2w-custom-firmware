/*
 * Host unit test for Switch 2 Pro Controller GATT table, AES-128-ECB golden
 * pairing vector, command framing, flash reads, pending-response retry (H5),
 * LTK callback, and 63-byte input report packing (H2/H3/H4/M3/L2).
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef HOST_TEST
#define HOST_TEST
#endif
#include "s2_state.h"

s2_state_t g_s2_test_state;

static uint16_t last_noti_handle;
static uint8_t  last_noti_buf[128];
static int      last_noti_len;
static int      noti_fail_count;
static uint8_t  mock_csa2_remap[38];
static int      ltk_reply_called;
static uint8_t  ltk_replied[16];
static int      ltk_neg_called;
static uint8_t  last_adv_buf[31];
static unsigned adv_busy_once;
static uint32_t mock_btn;
static uint32_t mock_raw_btn;
static uint32_t mock_ls;
static uint32_t mock_rs;
static uint16_t mock_trig;
static uint8_t  mock_bat = 100;
static int16_t  mock_imu[6];
static uint32_t mock_sys_tick;
static uint8_t mock_rumble[2];
static unsigned mock_rumble_calls;
static uint8_t mock_bond_flash[2][108];
#ifdef S2_BOND_DIAGNOSTICS
static uint8_t mock_diag_flash[32];
#endif
static int mock_flash_erases;
static int mock_flash_writes;
static int mock_interrupt_write;

static uint8_t *mock_flash_record(uint32_t addr) {
#ifdef S2_BOND_DIAGNOSTICS
    if (addr >= 0x2b100u && addr < 0x2b100u + sizeof(mock_diag_flash)) {
        return &mock_diag_flash[addr - 0x2b100u];
    }
#endif
    assert(addr == 0x0002b000u || addr == 0x0002c000u);
    return mock_bond_flash[addr == 0x0002c000u];
}

void host_flash_read(uint32_t addr, uint32_t len, uint8_t *buf) {
    assert(len <= sizeof(mock_bond_flash[0]));
    memcpy(buf, mock_flash_record(addr), len);
}

void host_flash_write(uint32_t addr, uint32_t len, const uint8_t *buf) {
    assert(len <= sizeof(mock_bond_flash[0]));
    uint8_t *dest = mock_flash_record(addr);
    if (mock_interrupt_write) len /= 2u;
    for (uint32_t i = 0; i < len; i++) dest[i] &= buf[i];
    mock_flash_writes++;
}

void host_flash_erase(uint32_t addr) {
    memset(mock_flash_record(addr), 0xff, sizeof(mock_bond_flash[0]));
    mock_flash_erases++;
}

const uint8_t *host_csa2_remap_table(void) {
    return mock_csa2_remap;
}

int host_gatt_notify(uint16_t conn_h, uint16_t att_h, const uint8_t *p, int len) {
    assert(conn_h == BLS_CONN_HANDLE);
    assert(len <= (int)sizeof(last_noti_buf));
    if (noti_fail_count > 0) {
        noti_fail_count--;
        return 0x81; /* TX FIFO full */
    }
    last_noti_handle = att_h;
    last_noti_len = len;
    memcpy(last_noti_buf, p, (size_t)len);
    return 0;
}

int host_ll_ltk_reply(uint16_t conn_h, const uint8_t *ltk) {
    assert(conn_h == BLS_CONN_HANDLE);
    ltk_reply_called++;
    memcpy(ltk_replied, ltk, 16);
    return 0;
}

int host_ll_ltk_neg_reply(uint16_t conn_h) {
    assert(conn_h == BLS_CONN_HANDLE);
    ltk_neg_called++;
    return 0;
}

int host_set_adv_data(const uint8_t *p, uint8_t len) {
    assert(len == 31);
    if (adv_busy_once) {
        adv_busy_once = 0;
        return 12;
    }
    memcpy(last_adv_buf, p, 31);
    return 0;
}

void host_get_local_bdaddr(uint8_t out[6]) {
    const uint8_t mac[6] = { 0x09, 0xb6, 0xbc, 0xd8, 0x17, 0xe4 };
    memcpy(out, mac, 6);
}

uint32_t host_get_buttons(void) { return mock_btn; }
uint32_t host_get_raw_buttons(void) { return mock_raw_btn; }
uint32_t host_get_lstick_raw(void) { return mock_ls; }
uint32_t host_get_rstick_raw(void) { return mock_rs; }
uint16_t host_get_triggers_raw(void) { return mock_trig; }
uint8_t  host_get_battery_pct(void) { return mock_bat; }
void host_get_imu(int16_t *ax, int16_t *ay, int16_t *az,
                  int16_t *gx, int16_t *gy, int16_t *gz) {
    *ax = mock_imu[0]; *ay = mock_imu[1]; *az = mock_imu[2];
    *gx = mock_imu[3]; *gy = mock_imu[4]; *gz = mock_imu[5];
}
uint32_t host_get_system_tick(void) { return mock_sys_tick; }

/* Wired Pro Controller 2 transport mocks */
s2_usb_state_t g_s2_usb_test_state;
uint8_t g_sw1_test_usb;
static uint8_t last_bulk[128];
static int last_bulk_len, bulk_calls, bulk_busy;
int host_usb_bulk_send(const uint8_t *p, uint8_t len) {
    if (bulk_busy) return -1;
    bulk_calls++;
    last_bulk_len = len;
    memcpy(last_bulk, p, len);
    return 0;
}
static uint8_t last_usb[64];
static int usb_calls, last_usb_id, last_usb_len;
int host_usb_send(const uint8_t *p, uint32_t len, uint8_t report_id) {
    usb_calls++;
    last_usb_id = report_id;
    last_usb_len = (int)len;
    memcpy(last_usb, p, len);
    return 1; /* stock_usb_ep4_send: 1 = queued */
}

static uint32_t test_get_bits(const uint8_t *buf, unsigned start, unsigned width) {
    uint32_t w = (uint32_t)buf[start >> 3]
               | ((uint32_t)buf[(start >> 3) + 1] << 8)
               | ((uint32_t)buf[(start >> 3) + 2] << 16)
               | ((uint32_t)buf[(start >> 3) + 3] << 24);
    return (w >> (start & 7u)) & ((1u << width) - 1u);
}

static int32_t test_sext(uint32_t v, unsigned width) {
    uint32_t sign = 1u << (width - 1u);
    return (v & sign) ? (int32_t)(v | ~(sign - 1u)) : (int32_t)v;
}

static uint32_t test_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t test_s16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }

void host_set_rumble(uint8_t left, uint8_t right, uint8_t duration) {
    assert(duration > 0u && duration <= 100u);
    mock_rumble[0] = left;
    mock_rumble[1] = right;
    mock_rumble_calls++;
}

static void send_vib_cmd(uint8_t cmd, uint8_t sub, const uint8_t *payload, uint16_t plen) {
    uint8_t pkt[128];
    memset(pkt, 0, sizeof(pkt));
    pkt[33 + 0] = cmd;
    pkt[33 + 1] = 0x91;
    pkt[33 + 2] = 0x01;
    pkt[33 + 3] = sub;
    if (plen > 0) {
        memcpy(&pkt[33 + 8], payload, plen);
    }
    uint8_t att[160];
    memset(att, 0, sizeof(att));
    uint16_t val_len = (uint16_t)(33 + 8 + plen);
    uint16_t l2cap_len = (uint16_t)(3 + val_len);
    att[2] = (uint8_t)(l2cap_len & 0xff);
    att[3] = (uint8_t)(l2cap_len >> 8);
    memcpy(&att[9], pkt, val_len);
    last_noti_len = -1;
    s2_vib_cmd_write_cb(att);
}

static void test_characteristic_declarations(void) {
    static const uint8_t pro2_decl[] = {
        0x12, 0x0e, 0x00, 0xf8, 0xc0, 0xfc, 0x5f, 0x75, 0x32, 0x58,
        0x82, 0x19, 0x46, 0x3e, 0xec, 0x6c, 0x86, 0x92, 0x74,
    };
    static const uint8_t name_decl[] = { 0x02, 0x35, 0x00, 0x00, 0x2a };
    assert(s2_gatt_table[0x0d].attrLen == sizeof(pro2_decl));
    assert(memcmp(s2_gatt_table[0x0d].pAttrValue, pro2_decl, sizeof(pro2_decl)) == 0);
    assert(s2_gatt_table[0x34].attrLen == sizeof(name_decl));
    assert(memcmp(s2_gatt_table[0x34].pAttrValue, name_decl, sizeof(name_decl)) == 0);

    unsigned count = 0;
    for (unsigned h = 1; h <= 0x3b; h++) {
        const telink_attr_t *decl = &s2_gatt_table[h];
        if (decl->uuidLen != 2 || memcmp(decl->uuid, "\x03\x28", 2) != 0) continue;
        assert(decl->attrLen == 5 || decl->attrLen == 19);
        const uint8_t *bytes = decl->pAttrValue;
        unsigned value_handle = bytes[1] | ((unsigned)bytes[2] << 8);
        assert(value_handle == h + 1 && value_handle <= 0x3b);
        const telink_attr_t *value = &s2_gatt_table[value_handle];
        assert(value->uuidLen == decl->attrLen - 3);
        assert((uintptr_t)value->uuid % 4u == 0);
        assert(memcmp(value->uuid, bytes + 3, value->uuidLen) == 0);
        count++;
    }
    assert(count == 20);
}

int main(void) {
    memset(mock_bond_flash, 0xff, sizeof(mock_bond_flash));

    /* 1. The last byte of GATT RAM is reserved for the stock BT latch. */
    assert(S2_STATE_BYTES <= 111);
    printf("PASS: S2_STATE_BYTES = %zu bytes (<= 111)\n", (size_t)S2_STATE_BYTES);

    /* 2. Verify GATT handle map & independent CCCDs */
    assert(s2_gatt_table[0].attNum == 0x3b);
    assert(s2_gatt_table[0x01].attNum == 7);
    assert(s2_gatt_table[0x08].attNum == 43);
    assert(s2_gatt_table[0x33].attNum == 5);
    assert(s2_gatt_table[0x38].attNum == 4);
    assert(s2_gatt_table[S2_H_COMMAND].w == s2_cmd_write_cb);
    assert(s2_gatt_table[S2_H_VIB_COMMAND].w == s2_vib_cmd_write_cb);
    assert(s2_gatt_table[0x23].pAttrValue != s2_gatt_table[0x27].pAttrValue);
    assert(s2_gatt_table[0x27].pAttrValue != s2_gatt_table[0x2f].pAttrValue);
    assert(s2_gatt_table[0x2f].pAttrValue != s2_gatt_table[0x3b].pAttrValue);
    test_characteristic_declarations();
    printf("PASS: GATT handle table verified (0x0001..0x003b)\n");

    /* 2b. Verify C CSA #2 channel selector (BLE 5.0 Vol 6 Part C §3.1) & PHY resolver */
    {
        const uint8_t all37[5] = { 0xff, 0xff, 0xff, 0xff, 0x1f };
        const uint8_t exp1[4] = { 25, 20, 6, 21 };
        for (uint16_t c = 0; c < 4; c++) {
            assert(csa2_select_channel(all37, c, 0x305fu) == exp1[c]);
        }
        const uint8_t ch9[5] = { 0x00, 0x06, 0xe0, 0x00, 0x1e };
        const uint8_t remap9[9] = { 9, 10, 21, 22, 23, 33, 34, 35, 36 };
        memset(mock_csa2_remap, 0, sizeof(mock_csa2_remap));
        memcpy(mock_csa2_remap, remap9, sizeof(remap9));
        mock_csa2_remap[37] = sizeof(remap9);
        const uint8_t exp2[4] = { 35, 9, 33, 21 };
        for (uint16_t c = 0; c < 4; c++) {
            assert(csa2_select_channel(ch9, c, 0x305fu) == exp2[c]);
        }
        assert(s2_resolve_phy_update(1u, 2u, 2u) == 2u);
        assert(s2_resolve_phy_update(2u, 1u, 1u) == 1u);
        assert(s2_resolve_phy_update(1u, 0u, 0u) == 0u);
        assert(s2_resolve_phy_update(1u, 1u, 1u) == 0u);
        assert(s2_resolve_phy_update(1u, 2u, 1u) == 0u);
        assert(s2_resolve_phy_update(1u, 1u, 2u) == 0u);
        assert(s2_resolve_phy_update(1u, 2u, 0u) == 0u);
        assert(s2_resolve_phy_update(1u, 0u, 2u) == 0u);
        printf("PASS: C CSA #2 selector and symmetric PHY resolver verified!\n");
    }

    /* 3. Verify Switch 2 golden pairing vector (A1, B1, A2 -> LTK, B2) + H5 retry */
    memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));

    const uint8_t addr_req[8] = { 0x00, 0x01, 0x5f, 0x11, 0x85, 0xeb, 0xf1, 0x48 };
    send_vib_cmd(0x15, 0x01, addr_req, sizeof(addr_req));
    assert(last_noti_handle == S2_H_CMD_RESP2 && last_noti_len == 14 + 8 + 9);

    const uint8_t a1_req[17] = {
        0x00,
        0x35, 0x03, 0xe9, 0x29, 0x82, 0x87, 0x71, 0x24,
        0xbe, 0xa8, 0x0c, 0x66, 0x46, 0x15, 0x83, 0x4b
    };
    const uint8_t expected_ltk[16] = {
        0x69, 0xf5, 0x07, 0x50, 0xae, 0x58, 0x74, 0xc5,
        0x04, 0x83, 0x6f, 0x43, 0x82, 0x0f, 0xdc, 0x5b
    };
    send_vib_cmd(0x15, 0x04, a1_req, sizeof(a1_req));
    assert(memcmp(g_s2_test_state.scratch.pair.pending_ltk, expected_ltk, 16) == 0);

    const uint8_t a2_req[17] = {
        0x00,
        0x6f, 0xc6, 0xdf, 0x8a, 0xd8, 0xfe, 0xdf, 0x15,
        0xbb, 0x8c, 0x15, 0xe9, 0x1f, 0x32, 0x05, 0x44
    };
    const uint8_t expected_b2[16] = {
        0x13, 0x4c, 0x97, 0xf5, 0x11, 0xb9, 0xb6, 0xdd,
        0x4d, 0x86, 0xfd, 0x40, 0xf5, 0x36, 0xe9, 0xed
    };
    /* Simulate TX FIFO busy on 0x15/02 -> must queue and flush in main loop */
    noti_fail_count = 1;
    send_vib_cmd(0x15, 0x02, a2_req, sizeof(a2_req));
    assert(last_noti_len == -1 && g_s2_test_state.pending_rsp_valid == 1);
    s2_send_input_report();
    assert(g_s2_test_state.pending_rsp_valid == 0);
    assert(last_noti_len == 14 + 8 + 17 && last_noti_buf[22] == 0x01);
    assert(memcmp(&last_noti_buf[23], expected_b2, 16) == 0);
    printf("PASS: Golden pairing vector + pending-response retry verified!\n");

    noti_fail_count = 1;
    send_vib_cmd(0x15, 0x03, NULL, 0);
    assert(last_noti_len == -1 && g_s2_test_state.have_ltk == (S2_BOND_VALID | S2_BOND_DIRTY));
    s2_service_ble(0u, 1u, 0u, 0u);
    assert(mock_flash_writes == 0);
    s2_send_input_report();
    assert(last_noti_len == 14 + 8 + 1 && (g_s2_test_state.have_ltk & S2_BOND_READY));
    s2_ltk_req_cb(BLS_CONN_HANDLE, NULL, 0);
    assert(ltk_reply_called == 1 && memcmp(ltk_replied, expected_ltk, 16) == 0);

    /* 4. Verify 0x02 flash read (64B @ 0x13000) WITH retry & preserve-first on consecutive busy */
    const uint8_t fl_req[8] = { 0x40, 0x7e, 0x00, 0x00, 0x00, 0x30, 0x01, 0x00 };
    noti_fail_count = 1;
    send_vib_cmd(0x02, 0x04, fl_req, sizeof(fl_req));
    assert(last_noti_len == -1 && g_s2_test_state.pending_rsp_valid == 2);
    s2_send_input_report();
    assert(g_s2_test_state.pending_rsp_valid == 0);
    assert(last_noti_len == 14 + 8 + 8 + 64);
    assert(last_noti_buf[22] == 0x40 && last_noti_buf[30] == 0x01 && last_noti_buf[32] == 'H');
    /* Consecutive busy burst: both 0x11/03 and 0x02 flash read are delivered in FIFO order. */
    noti_fail_count = 2;
    send_vib_cmd(0x11, 0x03, NULL, 0);
    assert(last_noti_len == -1 && g_s2_test_state.pending_rsp_valid == 3);
    send_vib_cmd(0x02, 0x04, fl_req, sizeof(fl_req));
    assert(last_noti_len == -1 && g_s2_test_state.pending_rsp_valid == 3 && g_s2_test_state.pending_q.valid == 2);
    s2_send_input_report();
    assert(last_noti_len == 14 + 8 + 29 && last_noti_buf[14] == 0x11u && last_noti_buf[17] == 0x03u);
    assert(g_s2_test_state.pending_rsp_valid == 2 && g_s2_test_state.pending_q.valid == 0);
    s2_send_input_report();
    assert(g_s2_test_state.pending_rsp_valid == 0 && last_noti_len == 14 + 8 + 8 + 64);
    assert(last_noti_buf[14] == 0x02u && last_noti_buf[32] == 'H');
    printf("PASS: 0x02 flash read + 2-slot FIFO retry verified!\n");

    /* 5. Verify L2 incoming length bound (l2cap_len > 162 ignored) */
    uint8_t bad_att[16] = { 0, 0, 200, 0 };
    last_noti_len = -1;
    s2_vib_cmd_write_cb(bad_att);
    assert(last_noti_len == -1);
    printf("PASS: L2 oversized l2cap_len guard verified!\n");

    /* 6. Verify H2 (D-pad), H3 (stick X=byte1 inv, Y=byte3 inv), H4 (triggers), M3 (Capture/GL/GR) */
    g_s2_test_state.cccd_pro2[0] = 0x01;
    g_s2_test_state.enabled_features = 0x2f;
    mock_btn = (1u << 12) | (1u << 9) | (1u << 6) | (1u << 16);
    /* LS: X=0x00 (byte 1 -> inverted to 0xff -> 0xfff), Y=0xff (byte 3 -> inverted to 0x00 -> 0x000) */
    mock_ls = (0x00u << 8) | (0xffu << 24);
    mock_rs = (0x80u << 8) | (0x80u << 24);
    mock_trig = (0x80u << 8) | 0x00u; /* High byte > 0x4d -> ZR only, not ZL */
    s2_send_input_report();
    assert(last_noti_handle == S2_H_PRO2_INPUT && last_noti_len == 63);
    assert(last_noti_buf[2] == (0x02u | 0x20u)); /* A + ZR */
    assert(last_noti_buf[3] == (0x08u | 0x02u)); /* Up (bit 9) + Right (bit 6), no ZL */
    assert(last_noti_buf[4] == 0x02u); /* Capture */
    /* LS packed 12-bit: xv=0xfff, yv=0x000 -> [0xff, 0x0f, 0x00] */
    assert(last_noti_buf[5] == 0xff && last_noti_buf[6] == 0x0f && last_noti_buf[7] == 0x00);
    mock_btn = 1u << 26;
    s2_send_input_report();
    assert(last_noti_buf[4] == 0x08u); /* Left paddle sends GL alone. */
    mock_btn = 1u << 25;
    s2_send_input_report();
    assert(last_noti_buf[4] == 0x04u); /* Right paddle sends GR alone. */
    mock_btn = 0u;
    mock_raw_btn = 1u << 27;
    s2_send_input_report();
    assert(last_noti_buf[4] == 0x02u); /* Square (Map, raw bit 27) sends Capture. */
    mock_raw_btn = 0u;
    s2_send_input_report();
    assert(last_noti_buf[4] == 0x00u);
    printf("PASS: H2/H3/H4/M3 input report mapping verified!\n");

    /* 6b. Verify 40-byte (0x28, hdr=0xf0) motion encoding and quaternion integration */
    mock_imu[0] = -526; mock_imu[1] = -100; mock_imu[2] = 4120; /* u2w accel */
    mock_imu[3] = 200;  mock_imu[4] = -300; mock_imu[5] = 400;  /* u2w gyro */
    mock_sys_tick = 160000u; /* 10 ms */
    g_s2_test_state.scratch.imu.valid = 0u;
    s2_send_input_report();
    assert(last_noti_buf[0x0e] == 0x28u);
    assert(test_get_bits(last_noti_buf, 140u, 8u) == 0xf0u);
    assert(test_sext(test_get_bits(last_noti_buf, 220u, 14u), 14u) == 100);  /* s2_ax = -u_ay */
    assert(test_sext(test_get_bits(last_noti_buf, 234u, 14u), 14u) == -526); /* s2_ay = +u_ax */
    assert(test_sext(test_get_bits(last_noti_buf, 248u, 14u), 14u) == 4120); /* s2_az = +u_az */
    assert(test_sext(test_get_bits(last_noti_buf, 263u, 15u), 15u) == 600);  /* s2_gx = -2*u_gy */
    assert(test_sext(test_get_bits(last_noti_buf, 279u, 15u), 15u) == 400);  /* s2_gy = +2*u_gx */
    assert(test_sext(test_get_bits(last_noti_buf, 295u, 15u), 15u) == 800);  /* s2_gz = +2*u_gz */
    assert(test_sext(test_get_bits(last_noti_buf, 310u, 13u), 13u) * 2 == 100);
    assert(test_sext(test_get_bits(last_noti_buf, 397u, 14u), 14u) == 100);
    assert(test_get_bits(last_noti_buf, 154u, 2u) == 0u); /* identity omits w (q3) */
    /* Advance 5 ms (80000 ticks @ 16 MHz) with pure +Z yaw rotation */
    mock_imu[3] = 0; mock_imu[4] = 0; mock_imu[5] = 1638; /* ~100 deg/s yaw */
    mock_sys_tick += 80000u;
    s2_send_input_report();
    assert(test_get_bits(last_noti_buf, 132u, 8u) >= 4u && test_get_bits(last_noti_buf, 132u, 8u) <= 6u);
    assert(g_s2_test_state.scratch.imu.q[3] > 3000 && g_s2_test_state.scratch.imu.q[3] < 6000);
    /* Verify 32-bit system timer rollover produces a normal 4..5 tick delta, not 255. */
    mock_sys_tick = 0xffff0000u;
    g_s2_test_state.scratch.imu.valid = 0u;
    s2_send_input_report();
    mock_sys_tick = (uint32_t)(0xffff0000u + 80000u); /* wraps past 2^32 */
    s2_send_input_report();
    {
        uint32_t dt_wrap = test_get_bits(last_noti_buf, 132u, 8u);
        assert(dt_wrap >= 4u && dt_wrap <= 5u);
    }
    printf("PASS: 40-byte Switch 2 motion packing, quaternion, and timer rollover verified!\n");

    /* 6c. Common input report 0x05 on 0x000a when only its CCCD is enabled */
    g_s2_test_state.cccd_pro2[0] = 0u;
    g_s2_test_state.cccd_common[0] = 0x01u;
    g_s2_test_state.clock_ms = 0u;
    mock_btn = (1u << 12) | (1u << 9) | (1u << 6) | (1u << 16) | (1u << 26); /* A Up Right Capture GL */
    mock_trig = 0x8000u;                                                      /* ZR */
    mock_bat = 50u;
    mock_imu[0] = -526; mock_imu[1] = -100; mock_imu[2] = 4120;
    mock_imu[3] = 200;  mock_imu[4] = -300; mock_imu[5] = 400;
    mock_sys_tick = 16000u * 1234u + 4000u; /* 1234.25 ms */
    s2_send_input_report();
    assert(last_noti_handle == S2_H_COMMON_INPUT && last_noti_len == 63);
    assert(test_u32(last_noti_buf) == 1234u);
    assert(test_u32(&last_noti_buf[4]) == 0x02062088u); /* A ZR | Capture | Up Right | GL */
    assert(last_noti_buf[0x0a] == 0xff && last_noti_buf[0x0b] == 0x0f && last_noti_buf[0x0c] == 0x00);
    assert(last_noti_buf[0x1f] == 0xa6 && last_noti_buf[0x20] == 0x0e); /* 3750 mV */
    assert(last_noti_buf[0x29] == 0x01);
    assert(test_u32(&last_noti_buf[0x2a]) == 1234250u);
    assert(test_s16(&last_noti_buf[0x30]) == 100 && test_s16(&last_noti_buf[0x32]) == -526 &&
           test_s16(&last_noti_buf[0x34]) == 4120);
    assert(test_s16(&last_noti_buf[0x36]) == 300 && test_s16(&last_noti_buf[0x38]) == 200 &&
           test_s16(&last_noti_buf[0x3a]) == 400);
    for (unsigned i = 0x08u; i < 0x0au; i++) assert(last_noti_buf[i] == 0u);
    for (unsigned i = 0x10u; i < 0x1fu; i++) assert(last_noti_buf[i] == 0u);
    for (unsigned i = 0x21u; i < 0x29u; i++) assert(last_noti_buf[i] == 0u);
    for (unsigned i = 0x3cu; i < 63u; i++) assert(last_noti_buf[i] == 0u);
    /* The clock follows the tick: +22.5 ms, then across the 32-bit tick wrap. */
    mock_sys_tick += 360000u;
    s2_send_input_report();
    assert(test_u32(last_noti_buf) == 1256u && test_u32(&last_noti_buf[0x2a]) == 1256750u);
    g_s2_test_state.clock_ms = 0u;
    mock_sys_tick = 16000u * 268435u;
    s2_send_input_report();
    assert(test_u32(last_noti_buf) == 268435u);
    mock_sys_tick += 160000u; /* wraps past 2^32 */
    s2_send_input_report();
    assert(test_u32(last_noti_buf) == 268445u);
    /* A full-scale reading is clamped, not wrapped, after the axis negation. */
    mock_imu[1] = -32768;
    s2_send_input_report();
    assert(test_s16(&last_noti_buf[0x30]) == 32767);
    /* Motion stays zero until the host enables it. */
    g_s2_test_state.enabled_features = 0u;
    s2_send_input_report();
    for (unsigned i = 0x2au; i < 0x3cu; i++) assert(last_noti_buf[i] == 0u);
    /* With 0x000e also subscribed (the console), only the Pro Controller 2 report is sent. */
    g_s2_test_state.cccd_pro2[0] = 0x01u;
    s2_send_input_report();
    assert(last_noti_handle == S2_H_PRO2_INPUT);
    /* Neither subscribed: nothing is sent. */
    g_s2_test_state.cccd_pro2[0] = 0u;
    g_s2_test_state.cccd_common[0] = 0u;
    last_noti_len = -1;
    s2_send_input_report();
    assert(last_noti_len == -1);
    g_s2_test_state.cccd_pro2[0] = 0x01u;
    g_s2_test_state.enabled_features = 0x2f;
    mock_btn = 0u; mock_trig = 0u; mock_bat = 100u;
    printf("PASS: Common input report 0x05 (clock, buttons, sticks, battery, motion) verified!\n");

    /* Exercise both BLE rumble paths with independent left and right levels. */
    uint8_t rumble_att[9 + 42] = {0};
    rumble_att[2] = 3 + 33;
    uint8_t *rumble = rumble_att + 9;
    rumble[1] = 0x50;
    rumble[4] = 0x08;   /* Left low-band amplitude 512 -> 255 */
    rumble[17] = 0x50;
    rumble[22] = 0x40;  /* Right high-band amplitude 256 -> 128 */
    s2_gatt_table[0x0012].w(rumble_att);
    assert(mock_rumble_calls == 1 && mock_rumble[0] == 255 && mock_rumble[1] == 128);
    /* A following silence packet must not erase the short pulse before the 10 ms motor tick. */
    uint8_t silent_att[9 + 33] = {0};
    silent_att[2] = 3 + 33;
    silent_att[9 + 1] = 0x50;
    silent_att[9 + 17] = 0x50;
    s2_gatt_table[0x0012].w(silent_att);
    assert(mock_rumble_calls == 1 && mock_rumble[0] == 255 && mock_rumble[1] == 128);
    rumble_att[2] = 3 + 32;
    s2_gatt_table[0x0012].w(rumble_att);
    assert(mock_rumble_calls == 1);
    rumble_att[2] = 3 + 42;
    rumble[33] = 0x09;
    rumble[34] = 0x91;
    rumble[35] = 0x01;
    rumble[36] = 0x07;
    rumble[41] = 0x03;
    s2_gatt_table[S2_H_VIB_COMMAND].w(rumble_att);
    assert(mock_rumble_calls == 2 && last_noti_handle == S2_H_CMD_RESP2);
    /* Command 0x0a/02 built-in vibration presets (connect buzz, Find Controllers, stop). */
    uint8_t vib_sample = 3u;
    send_vib_cmd(0x0a, 0x02, &vib_sample, 1);
    assert(mock_rumble_calls == 3 && mock_rumble[0] == 110 && mock_rumble[1] == 110);
    vib_sample = 0u;
    send_vib_cmd(0x0a, 0x02, &vib_sample, 1);
    assert(mock_rumble_calls == 4 && mock_rumble[0] == 0 && mock_rumble[1] == 0);
    /* Re-arm rumble_active so disconnect test verifies rumble stop. */
    vib_sample = 2u;
    send_vib_cmd(0x0a, 0x02, &vib_sample, 1);
    assert(mock_rumble_calls == 5 && mock_rumble[0] == 255 && mock_rumble[1] == 255);
    printf("PASS: Rumble channels and presets verified!\n");

    s2_service_ble(1u, 0u, 0u, 0u);
    assert(mock_flash_writes == 0);
#ifdef S2_BOND_DIAGNOSTICS
    assert((g_s2_test_state.bond_diagnostics & 0x03u) == 0x03u);
    assert((g_s2_test_state.bond_diagnostics & 0x78u) == 0u);
#endif
    s2_service_ble(2u, 1u, 0u, 0u);
#ifdef S2_BOND_DIAGNOSTICS
    assert((g_s2_test_state.bond_diagnostics & 0x7bu) == 0x73u);
#endif

    /* 7. Verify reconnect ADV_IND, CCCD full clear, and flash bond persistence + console wake */
    g_s2_test_state.cccd_pro2[1] = 0x01u;
    g_s2_test_state.cccd_unk1[0] = 0x01u;
    g_s2_test_state.cccd_svc[1]  = 0x02u;
    s2_on_ble_disconnect(10u, 0u);
    assert(g_s2_test_state.cccd_pro2[0] == 0u && g_s2_test_state.cccd_pro2[1] == 0u);
    assert(g_s2_test_state.cccd_unk1[0] == 0u && g_s2_test_state.cccd_svc[1] == 0u);
    assert(mock_rumble_calls == 6 && mock_rumble[0] == 0 && mock_rumble[1] == 0);
    assert(last_adv_buf[5] == 0x53 && last_adv_buf[6] == 0x05);
    assert(last_adv_buf[16] == 0x00u); /* disconnect uses plain reconnect, not wake */
    assert(memcmp(&last_adv_buf[17], &addr_req[2], 6) == 0);
    assert(mock_flash_erases == 0 && mock_flash_writes == 1);

    /* Ordinary reconnect must NOT allow replacing an existing bond outside Pair window. */
    {
        uint8_t spoof_addr[8] = { 0x00, 0x01, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
        s2_on_ble_connect();
        send_vib_cmd(0x15, 0x01, spoof_addr, sizeof(spoof_addr));
        assert(last_noti_len == -1 && g_s2_test_state.pairing_stage == 0u);
        assert(memcmp(g_s2_test_state.host_addr, &addr_req[2], 6) == 0);
        /* Opening the Pair window allows pairing; timeout closes it again. */
        s2_pairing_advertising(100u);
        assert(g_s2_test_state.flags & S2_FLAG_PAIRING_OPEN);
        s2_service_ble(15000u, 0u, 0u, 0u);
        assert((g_s2_test_state.flags & S2_FLAG_PAIRING_OPEN) == 0u);
        send_vib_cmd(0x15, 0x01, spoof_addr, sizeof(spoof_addr));
        assert(last_noti_len == -1);
    }

    /* Simulate full power-off (RAM wiped) and reboot with s2_bond_load() */
    uint8_t saved_ltk[16];
    memcpy(saved_ltk, g_s2_test_state.ltk, 16);
    memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
    s2_bond_load();
    assert(g_s2_test_state.have_ltk == 0x01u);
    assert(memcmp(g_s2_test_state.ltk, saved_ltk, 16) == 0);
    assert(memcmp(g_s2_test_state.host_addr, &addr_req[2], 6) == 0);

    /* Wake ADV_IND, matching the Pro 2 capture with the test console address. */
    uint8_t adv[31];
    const uint8_t expected_wake[31] = {
        0x02, 0x01, 0x06, 0x1b, 0xff, 0x53, 0x05, 0x01,
        0x00, 0x03, 0x7e, 0x05, 0x69, 0x20, 0x00, 0x01,
        0x81, 0x5f, 0x11, 0x85, 0xeb, 0xf1, 0x48, 0x0f,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    s2_build_adv_data(adv, S2_ADV_WAKE_FLAG);
    assert(memcmp(adv, expected_wake, sizeof(adv)) == 0);

    /* Keep wake enabled during a transient link drop, including a timer wrap. */
    s2_startup_advertising(65530u, 0u);
    assert(last_adv_buf[16] == S2_ADV_WAKE_FLAG);
    s2_on_ble_connect();
    s2_service_ble(4u, 1u, 0u, 0u);
    adv_busy_once = 1;
    s2_on_ble_disconnect(5u, 0u);
    assert(g_s2_test_state.flags & S2_FLAG_ADV_PENDING);
    s2_service_ble(10u, 0u, 0u, 0u);
    assert((g_s2_test_state.flags & S2_FLAG_ADV_PENDING) == 0u && last_adv_buf[16] == S2_ADV_WAKE_FLAG);
    s2_service_ble(2000u, 0u, 0u, 0u);
    assert(last_adv_buf[16] == 0u);

    /* A secured link ends wake immediately. Later disconnects stay passive. */
    s2_startup_advertising(2100u, 0u);
    s2_service_ble(2110u, 1u, 1u, 0u);
    s2_on_ble_disconnect(2120u, 0u);
    assert(last_adv_buf[16] == 0u);

    /* Force-discovery ADV_IND (Pair button held even when bonded) */
    static const uint8_t zero6[6] = {0, 0, 0, 0, 0, 0};
    s2_build_adv_data(adv, S2_ADV_FORCE_DISCOVERY);
    assert(adv[16] == 0x00u);
    assert(memcmp(&adv[17], zero6, 6) == 0);
    s2_on_ble_disconnect(2500u, 1u);
    assert(memcmp(&last_adv_buf[17], zero6, 6) == 0);
    assert(g_s2_test_state.flags & S2_FLAG_PAIRING_OPEN);
    s2_startup_advertising(3000u, 0u);
    s2_pairing_advertising(3005u);
    assert((g_s2_test_state.flags & S2_FLAG_WAKE_ACTIVE) == 0u && last_adv_buf[16] == 0u);
    assert(g_s2_test_state.flags & S2_FLAG_PAIRING_OPEN);
    assert(memcmp(&last_adv_buf[17], zero6, 6) == 0);

    /* A partially written replacement leaves the previous bond readable. */
    g_s2_test_state.host_addr[0] ^= 1u;
    g_s2_test_state.have_ltk |= S2_BOND_DIRTY | S2_BOND_READY;
    /* Deferred commit: must not erase/write flash before features are enabled. */
    s2_service_ble(0u, 1u, 1u, 0u);
    assert(mock_flash_writes == 1);
    g_s2_test_state.enabled_features = 0x04u;
    mock_interrupt_write = 1;
    s2_service_ble(1u, 1u, 1u, 0u);
    assert(g_s2_test_state.have_ltk & S2_BOND_DIRTY);
    s2_service_ble(2u, 1u, 1u, 0u);
    assert(mock_flash_writes == 2);
    memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
    s2_bond_load();
    assert(memcmp(g_s2_test_state.host_addr, &addr_req[2], 6) == 0);

    /* A successful retry makes the newer record authoritative on boot. */
    mock_interrupt_write = 0;
    const uint8_t new_host_first_byte = g_s2_test_state.host_addr[0] ^ 1u;
    g_s2_test_state.host_addr[0] = new_host_first_byte;
    g_s2_test_state.have_ltk |= S2_BOND_DIRTY | S2_BOND_READY;
    g_s2_test_state.enabled_features = 0x04u;
    s2_service_ble(3u, 1u, 1u, 0u);
    assert(g_s2_test_state.have_ltk == S2_BOND_VALID);
    assert(mock_flash_erases == 1 && mock_flash_writes == 3);
    memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
    s2_bond_load();
    assert(g_s2_test_state.host_addr[0] == new_host_first_byte);

    /* A duplicate commit leaves flash untouched. */
    s2_on_ble_connect();
    g_s2_test_state.have_ltk |= S2_BOND_DIRTY | S2_BOND_READY;
    g_s2_test_state.enabled_features = 0x04u;
    s2_service_ble(4u, 1u, 1u, 0u);
    assert(g_s2_test_state.have_ltk == S2_BOND_VALID);
    assert(mock_flash_erases == 1 && mock_flash_writes == 3);

    /* Persisted BT/2.4G mode flags preserve the Switch 2 bond and vice versa. */
    uint8_t cfg_flags = S2_CFG_BT_STOCK | (1u << S2_CFG_24G_SHIFT); /* 8BitDo BLE + 2.4G DInput */
    s2_cfg_save_flags(cfg_flags);
    assert(s2_cfg_load() == cfg_flags);
    memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
    s2_bond_load();
    assert(g_s2_test_state.have_ltk == S2_BOND_VALID);
    assert(g_s2_test_state.host_addr[0] == new_host_first_byte);
    /* Saving a new bond preserves existing mode flags. */
    g_s2_test_state.host_addr[0] ^= 2u;
    g_s2_test_state.have_ltk |= S2_BOND_DIRTY | S2_BOND_READY;
    g_s2_test_state.enabled_features = 0x04u;
    s2_service_ble(5u, 1u, 1u, 0u);
    assert(s2_cfg_load() == cfg_flags);

    /* Corrupt checksum -> s2_bond_load must reject */
    mock_bond_flash[0][28] ^= 0x01u;
    mock_bond_flash[1][28] ^= 0x01u;
    memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
    s2_bond_load();
    assert(g_s2_test_state.have_ltk == 0u);
    assert(s2_cfg_load() == 0u);

    /* Saving mode flags before any Switch 2 bond exists leaves have_ltk == 0. */
    memset(mock_bond_flash, 0xff, sizeof(mock_bond_flash));
    s2_cfg_save_flags(1u << S2_CFG_24G_SHIFT);
    assert(s2_cfg_load() == (1u << S2_CFG_24G_SHIFT));
    s2_bond_load();
    assert(g_s2_test_state.have_ltk == 0u);

    /* Multi-slot universal BLE persistence + per-slot Pair MAC generation counters. */
    s2_bt_boot_t b = { 0 };
    s2_cfg_load_bt(&b);
    uint8_t slot2_flags = S2_CFG_BT_STOCK | (2u << S2_CFG_BT_SLOT_SHIFT);
    b.cfg = slot2_flags;
    b.slot = 2u;
    b.slot_modes = S2_DEFAULT_SLOT_MODES;
    assert(s2_cfg_save_bt(&b, 0u) == 1 && b.mac_gen == 0u);
    s2_bt_boot_t loaded = { 0 };
    s2_cfg_load_bt(&loaded);
    assert(loaded.cfg == slot2_flags && loaded.slot_modes == S2_DEFAULT_SLOT_MODES);
    /* Saved wired USB mode (record byte 41) round-trips and survives unrelated saves. */
    assert(loaded.wired == 0u);
    loaded.wired = USB_MODE_DINPUT;
    assert(s2_cfg_save_bt(&loaded, 0u) == 1);
    s2_cfg_save_flags(slot2_flags | (2u << S2_CFG_24G_SHIFT));
    s2_cfg_load_bt(&loaded);
    assert(loaded.wired == USB_MODE_DINPUT && ((loaded.cfg & S2_CFG_24G_MASK) >> S2_CFG_24G_SHIFT) == 2u);
    s2_cfg_save_flags(slot2_flags);
    s2_cfg_load_bt(&loaded);
    assert(loaded.wired == USB_MODE_DINPUT);
    loaded.wired = 0u;
    assert(s2_cfg_save_bt(&loaded, 0u) == 1);
    s2_cfg_load_bt(&loaded);
    assert(loaded.wired == 0u && loaded.cfg == slot2_flags);
    /* Bumping Pair MAC for Slot 2 increments only Slot 2; other slots stay 0. */
    assert(s2_cfg_save_bt(&b, 1u) == 1 && b.mac_gen == 1u);
    assert(s2_cfg_save_bt(&b, 1u) == 1 && b.mac_gen == 2u);
    b.cfg = S2_CFG_BT_STOCK | (1u << S2_CFG_BT_SLOT_SHIFT); b.slot = 1u;
    assert(s2_cfg_save_bt(&b, 0u) == 1 && b.mac_gen == 0u);
    b.cfg = 3u << S2_CFG_BT_SLOT_SHIFT; b.slot = 3u;
    assert(s2_cfg_save_bt(&b, 1u) == 1 && b.mac_gen == 1u);
    b.cfg = slot2_flags; b.slot = 2u;
    assert(s2_cfg_save_bt(&b, 0u) == 1 && b.mac_gen == 2u); /* Slot 2 bump preserved */
    /* Failed commit returns 0 and leaves previous record authoritative. */
    mock_interrupt_write = 1;
    assert(s2_cfg_save_bt(&b, 1u) == 0);
    mock_interrupt_write = 0;
    s2_cfg_load_bt(&loaded);
    assert(loaded.mac_gen == 2u);

    /* Verify derived MACs are distinct across slots 0..3 and preserve base MAC for Slot 0. */
    uint8_t m0[6] = { 0x10, 0x20, 0x30, 0xd8, 0x17, 0xe4 };
    uint8_t m1[6] = { 0x10, 0x20, 0x30, 0xd8, 0x17, 0xe4 };
    uint8_t m2[6] = { 0x10, 0x20, 0x30, 0xd8, 0x17, 0xe4 };
    uint8_t m3[6] = { 0x10, 0x20, 0x30, 0xd8, 0x17, 0xe4 };
    s2_derive_slot_mac(m0, 0u, 0u);
    s2_derive_slot_mac(m1, 1u, 0u);
    s2_derive_slot_mac(m2, 2u, 2u);
    s2_derive_slot_mac(m3, 3u, 0u);
    assert(m0[0] == 0x10 && m0[1] == 0x20);
    assert(m1[0] == 0x10 && m1[1] == 0x30);
    assert(m2[0] == 0x12 && m2[1] == 0x00);
    assert(m3[0] == 0x10 && m3[1] == 0x10);

    /* Verify universal D-pad slot resolution: recall, assign, and per-mode last-used shortcuts. */
    {
        s2_bt_boot_t r = { (1u << S2_CFG_24G_SHIFT), S2_DEFAULT_SLOT_MODES, 0u,
                           S2_DEFAULT_LAST_MODE_SLOTS, 0u, S2_SLOT_MODE_STOCK, 0u, 0u };

        /* Recall Down (Stock) -> records Down as last Stock slot */
        assert(s2_resolve_bt_boot(&r, 1u, 0xffu) == 0u);
        assert(r.slot == 1u && r.mode == S2_SLOT_MODE_STOCK);

        /* Recall Left -> Elite without changing mode */
        assert(s2_resolve_bt_boot(&r, 2u, 0xffu) == 0u);
        assert(r.slot == 2u && r.mode == S2_SLOT_MODE_ELITE && r.slot_modes == S2_DEFAULT_SLOT_MODES);
        assert((r.cfg & S2_CFG_24G_MASK) == (1u << S2_CFG_24G_SHIFT));

        /* Face-only B (Stock) -> returns to Down (last-used Stock slot), not Up */
        assert(s2_resolve_bt_boot(&r, 0xffu, S2_SLOT_MODE_STOCK) == 0u);
        assert(r.slot == 1u && r.mode == S2_SLOT_MODE_STOCK);

        /* Plain Home -> stays on Down (Stock) */
        assert(s2_resolve_bt_boot(&r, 0xffu, 0xffu) == 0u);
        assert(r.slot == 1u && r.mode == S2_SLOT_MODE_STOCK);

        /* Face-only Y -> jumps to Right (default Switch 2 slot) without clobbering Down */
        assert(s2_resolve_bt_boot(&r, 0xffu, S2_SLOT_MODE_S2) == 0u);
        assert(r.slot == 3u && r.mode == S2_SLOT_MODE_S2 && r.slot_modes == S2_DEFAULT_SLOT_MODES);

        /* Assign Down + X -> changes Down from Stock to Elite (mode_changed = 1) */
        assert(s2_resolve_bt_boot(&r, 1u, S2_SLOT_MODE_ELITE) == 1u);
        assert(r.slot == 1u && r.mode == S2_SLOT_MODE_ELITE);
        assert(s2_slot_mode_get(r.slot_modes, 1u) == S2_SLOT_MODE_ELITE);

        /* Face-only B now falls back to Up because Down was reassigned to Elite */
        assert(s2_resolve_bt_boot(&r, 0xffu, S2_SLOT_MODE_STOCK) == 0u);
        assert(r.slot == 0u && r.mode == S2_SLOT_MODE_STOCK);

        /* Re-assigning Down + X when already Elite is idempotent (mode_changed = 0) */
        assert(s2_resolve_bt_boot(&r, 1u, S2_SLOT_MODE_ELITE) == 0u);
        assert(r.slot == 1u && r.mode == S2_SLOT_MODE_ELITE);

        /* If all 4 slots are assigned Stock, Face-only X reassigns the active slot to Elite. */
        r.slot_modes = 0x55u;
        assert(s2_resolve_bt_boot(&r, 0xffu, S2_SLOT_MODE_ELITE) == 1u);
        assert(r.slot == 1u && r.mode == S2_SLOT_MODE_ELITE);
        assert(s2_slot_mode_get(r.slot_modes, 1u) == S2_SLOT_MODE_ELITE);
    }

    /* Per-slot Switch 2 bond isolation: two consoles on Slot 3 (Right) and Slot 1 (Down). */
    {
        memset(mock_bond_flash, 0xff, sizeof(mock_bond_flash));
        s2_bt_boot_t sb = { 0 };
        s2_cfg_load_bt(&sb);
        /* Select Slot 3 (Right, default Switch 2) and pair Console A */
        assert(s2_resolve_bt_boot(&sb, 3u, 0xffu) == 0u);
        assert(s2_cfg_save_bt(&sb, 0u) == 1);
        memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
        memset(g_s2_test_state.ltk, 0xaa, 16u);
        memset(g_s2_test_state.host_addr, 0xa1, 6u);
        g_s2_test_state.have_ltk = S2_BOND_VALID | S2_BOND_DIRTY | S2_BOND_READY;
        g_s2_test_state.enabled_features = 0x04u;
        s2_service_ble(10u, 1u, 1u, 0u);
        assert(g_s2_test_state.have_ltk == S2_BOND_VALID);

        /* Assign Slot 1 (Down) to Switch 2 -> must NOT inherit Console A's bond */
        s2_cfg_load_bt(&sb);
        assert(s2_resolve_bt_boot(&sb, 1u, S2_SLOT_MODE_S2) == 1u);
        sb.s2_bond_mask &= (uint8_t)~(1u << sb.slot);
        assert(s2_cfg_save_bt(&sb, 1u) == 1);
        memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
        s2_bond_load();
        assert(g_s2_test_state.have_ltk == 0u);

        /* Pair Console B on Slot 1 */
        memset(g_s2_test_state.ltk, 0xbb, 16u);
        memset(g_s2_test_state.host_addr, 0xb2, 6u);
        g_s2_test_state.have_ltk = S2_BOND_VALID | S2_BOND_DIRTY | S2_BOND_READY;
        g_s2_test_state.enabled_features = 0x04u;
        s2_service_ble(20u, 1u, 1u, 0u);
        assert(g_s2_test_state.have_ltk == S2_BOND_VALID);

        /* Reboot into Slot 3 -> Console A bond intact */
        s2_cfg_load_bt(&sb);
        assert(s2_resolve_bt_boot(&sb, 3u, 0xffu) == 0u);
        assert(s2_cfg_save_bt(&sb, 0u) == 1);
        memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
        s2_bond_load();
        assert(g_s2_test_state.have_ltk == S2_BOND_VALID);
        assert(g_s2_test_state.ltk[0] == 0xaau && g_s2_test_state.host_addr[0] == 0xa1u);

        /* Reboot into Slot 1 -> Console B bond intact */
        s2_cfg_load_bt(&sb);
        assert(s2_resolve_bt_boot(&sb, 1u, 0xffu) == 0u);
        assert(s2_cfg_save_bt(&sb, 0u) == 1);
        memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
        s2_bond_load();
        assert(g_s2_test_state.have_ltk == S2_BOND_VALID);
        assert(g_s2_test_state.ltk[0] == 0xbbu && g_s2_test_state.host_addr[0] == 0xb2u);
    }
    printf("PASS: Reconnect/Wake/Discovery ADV_IND + per-slot S2 bonds & universal BT slots verified!\n");

    /* v4 CRC covers five MAC counters. Migrating preserves the stock slots,
     * the Switch 2 bond, and the selected 2.4 GHz mode even if first saved from 2.4 GHz. */
    const uint8_t v4_record[40] = {
        'S', '2', 'B', 'D',
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
        17, 18, 19, 20, 21, 22, 4, 17, 0x4f, 0x12, 0x93, 0,
        1, 2, 3, 4, 5, 0, 0, 0,
    };
    memset(mock_bond_flash, 0xff, sizeof(mock_bond_flash));
    memcpy(mock_bond_flash[0], v4_record, sizeof(v4_record));
    /* First write after upgrade happens from 2.4 GHz mode (XInput -> Switch) */
    uint8_t mig_cfg = s2_cfg_load();
    assert(mig_cfg == (slot2_flags | (1u << S2_CFG_24G_SHIFT)));
    s2_cfg_save_flags((uint8_t)((mig_cfg & (uint8_t)~S2_CFG_24G_MASK) | (2u << S2_CFG_24G_SHIFT)));
    s2_cfg_load_bt(&loaded);
    assert(loaded.slot == 2u && loaded.mode == S2_SLOT_MODE_STOCK);
    assert(s2_slot_mode_get(loaded.slot_modes, 2u) == S2_SLOT_MODE_STOCK);
    assert((loaded.cfg & S2_CFG_24G_MASK) == (2u << S2_CFG_24G_SHIFT));
    /* Switch 2 bond migrated to Slot 3 (Right) stays readable */
    assert(s2_resolve_bt_boot(&loaded, 3u, 0xffu) == 0u);
    assert(s2_cfg_save_bt(&loaded, 0u) == 1);
    memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
    s2_bond_load();
    assert(g_s2_test_state.have_ltk == S2_BOND_VALID);
    assert(memcmp(g_s2_test_state.ltk, &v4_record[4], 16u) == 0);
    assert(memcmp(g_s2_test_state.host_addr, &v4_record[20], 6u) == 0);
    printf("PASS: v4 record migration (including 2.4 GHz first-save) verified!\n");

#ifndef S2_BOND_DIAGNOSTICS
    /* 12. Wired Pro Controller 2 (USB, latch 2): descriptors, framing, init, reports */
    {
        /* Config descriptor: 80 B, 2 interfaces, endpoints 0x84/0x05 (HID) and 0x06/0x83 (bulk) */
        assert(s2_usb_cfg_desc[2] == S2_USB_DESC_CFG_LEN && s2_usb_cfg_desc[4] == 2u);
        unsigned off = 0, eps = 0, total = 0;
        const uint8_t want_eps[4][2] = { { 0x84, 3 }, { 0x05, 3 }, { 0x06, 2 }, { 0x83, 2 } };
        while (off < S2_USB_DESC_CFG_LEN) {
            uint8_t bl = s2_usb_cfg_desc[off], ty = s2_usb_cfg_desc[off + 1];
            assert(bl >= 2u);
            if (ty == 0x05u) {
                assert(eps < 4u && s2_usb_cfg_desc[off + 2] == want_eps[eps][0] &&
                       s2_usb_cfg_desc[off + 3] == want_eps[eps][1] && s2_usb_cfg_desc[off + 4] == 64u);
                eps++;
            }
            if (ty == 0x21u) assert(off == 26u && s2_usb_cfg_desc[off + 7] == S2_USB_DESC_REPORT_LEN);
            off += bl; total += bl;
        }
        assert(total == S2_USB_DESC_CFG_LEN && eps == 4u);
        assert(s2_usb_dev_desc[0] == 18u && s2_usb_dev_desc[9] == 0x05u && s2_usb_dev_desc[10] == 0x69u &&
               s2_usb_dev_desc[11] == 0x20u && s2_usb_dev_desc[14] == 0u && s2_usb_dev_desc[15] == 0u);
        assert(s2_usb_report_desc[0] == 0x05u && s2_usb_report_desc[S2_USB_DESC_REPORT_LEN - 1] == 0xc0u);
        /* c0 03 = simulated flash 0x013000.., c0 02 = 10 B info + BD_ADDR */
        assert(s2_usb_info_013000[18] == 0x7eu && s2_usb_info_013000[20] == 0x69u && s2_usb_info_013000[63] == 0xffu);
        uint8_t info[16];
        s2_usb_info_c002(info);
        assert(info[0] == 1u && info[2] == 5u && info[6] == 0x0cu && info[9] == 0u);

        memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
        g_sw1_test_usb = 1u;
        g_s2_usb_test_state.stream = 1u;
        g_s2_usb_test_state.rem_len = 5u;
        s2_usb_begin();
        assert(g_s2_usb_test_state.stream == 0u && g_s2_usb_test_state.rem_len == 0u);
        int noti_before = last_noti_len;
        (void)noti_before;

        /* 07/01 -> USB header 07 01 00 01 00 f8 00 00 + Z1, on bulk (not GATT) */
        const uint8_t c0701[8] = { 0x07, 0x91, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00 };
        bulk_calls = 0;
        s2_handle_command_bytes(0u, c0701, 8u);
        const uint8_t r0701[9] = { 0x07, 0x01, 0x00, 0x01, 0x00, 0xf8, 0x00, 0x00, 0x00 };
        assert(bulk_calls == 1 && last_bulk_len == 9 && memcmp(last_bulk, r0701, 9) == 0);

        /* 03/0D (USB init) -> 01 00 00 00 and starts Report 0x09 */
        const uint8_t c030d[16] = { 0x03, 0x91, 0x00, 0x0d, 0x00, 0x08, 0x00, 0x00,
                                    0x01, 0x00, 0xf3, 0xb9, 0x34, 0x8c, 0x81, 0x78 };
        s2_handle_command_bytes(0u, c030d, 16u);
        const uint8_t r030d[12] = { 0x03, 0x01, 0x00, 0x0d, 0x00, 0xf8, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00 };
        assert(last_bulk_len == 12 && memcmp(last_bulk, r030d, 12) == 0 && g_s2_usb_test_state.stream == 1u);

        /* 02/04 flash read 0x40 @ 0x013080 -> 80 B reply (bulk send splits 64 + 16) */
        const uint8_t c0204[16] = { 0x02, 0x91, 0x00, 0x04, 0x00, 0x08, 0x00, 0x00,
                                    0x40, 0x7e, 0x00, 0x00, 0x80, 0x30, 0x01, 0x00 };
        s2_handle_command_bytes(0u, c0204, 16u);
        const uint8_t h0204[17] = { 0x02, 0x01, 0x00, 0x04, 0x00, 0xf8, 0x00, 0x00,
                                    0x40, 0x00, 0x00, 0x00, 0x80, 0x30, 0x01, 0x00, 0x01 };
        assert(last_bulk_len == 80 && memcmp(last_bulk, h0204, 17) == 0 && last_bulk[17] == 0xadu);

        /* Busy bulk IN: reply stays pending and s2_usb_poll retries it */
        bulk_busy = 1;
        int before = bulk_calls;
        s2_handle_command_bytes(0u, c0701, 8u);
        assert(bulk_calls == before && g_s2_test_state.pending_rsp_valid != 0u);
        bulk_busy = 0;
        g_s2_usb_test_state.stream = 0u;
        s2_usb_poll();
        assert(bulk_calls == before + 1 && memcmp(last_bulk, r0701, 9) == 0 &&
               g_s2_test_state.pending_rsp_valid == 0u);

        /* Report 0x09 on EP4, 63 B, paced to 4 ms, with the 30-byte compact motion block */
        g_s2_usb_test_state.stream = 1u;
        g_s2_test_state.enabled_features = 0xffu;
        g_s2_test_state.scratch.imu.valid = 0u;
        mock_imu[0] = -526; mock_imu[1] = -100; mock_imu[2] = 4120;
        mock_imu[3] = 0; mock_imu[4] = 0; mock_imu[5] = 1638; /* ~100 deg/s yaw */
        mock_sys_tick = 1000u << 10;
        g_s2_usb_test_state.last_tick = 0u;
        usb_calls = 0;
        s2_usb_poll();
        assert(usb_calls == 1 && last_usb_id == 0x09 && last_usb_len == 63 && last_usb[0x0e] == 0x1eu);
        assert(last_usb[0x11] == 0x00u && last_usb[0x12] == 0x0cu && last_usb[0x13] == 0x00u);
        for (unsigned k = 0; k < 3u; k++) /* identity: all three ratios are 0 -> raw 2^24 */
            assert(test_get_bits(last_usb, 161u + 31u * k, 25u) == (1u << 24));
        assert((int16_t)(last_usb[0x21] | last_usb[0x22] << 8) == 100);   /* +X = -u_ay */
        assert((int16_t)(last_usb[0x25] | last_usb[0x26] << 8) == -526);  /* +Y = +u_ax */
        assert((int16_t)(last_usb[0x29] | last_usb[0x2a] << 8) == 4120);  /* +Z = +u_az */
        assert(last_usb[0x2b] == 0u && last_usb[0x2c] == 0u && last_usb[0x2d] == 0u);
        mock_sys_tick += (S2_USB_REPORT_TICKS - 1u) << 10;
        s2_usb_poll();
        assert(usb_calls == 1);
        mock_sys_tick += 1u << 10;
        s2_usb_poll();
        assert(usb_calls == 2 && last_usb[0x0e] == 0x1eu);
        {   /* 4 ms of +Z yaw: z/w ratio grows, x/y stay 0; u4 delta ~ 3..4 (960 Hz clock) */
            uint32_t dt4 = last_usb[0x10] >> 4;
            int32_t rz = (int32_t)test_get_bits(last_usb, 161u + 62u, 25u) - (1 << 24);
            assert(dt4 >= 3u && dt4 <= 4u);
            assert(test_get_bits(last_usb, 161u, 25u) == (1u << 24));
            assert(rz > 52000 && rz < 64000); /* tan(0.5 * 100 deg/s * 3.97 ms) * 2^24 ~ 58.1k */
        }

        /* Wired 15/01 pairing is answered even with an existing bond and no Pair window */
        g_s2_test_state.have_ltk = S2_BOND_VALID;
        g_s2_test_state.flags = 0u;
        const uint8_t c1501[22] = { 0x15, 0x91, 0x00, 0x01, 0x00, 0x0e, 0x00, 0x00, 0x00, 0x02,
                                    0xf3, 0xb9, 0x34, 0x8c, 0x81, 0x78, 0xf2, 0xb9, 0x34, 0x8c, 0x81, 0x78 };
        before = bulk_calls;
        s2_handle_command_bytes(0u, c1501, 22u);
        assert(bulk_calls == before + 1 && last_bulk_len == 17 && last_bulk[0] == 0x15u &&
               last_bulk[5] == 0xf8u && last_bulk[8] == 0x01u && last_bulk[9] == 0x04u &&
               g_s2_test_state.pairing_stage == 1u);
        /* Wired 15/02 straight after 15/01 confirms the stored bond LTK (doc example vector) */
        const uint8_t ltk_doc[16] = { 0x69, 0xf5, 0x07, 0x50, 0xae, 0x58, 0x74, 0xc5,
                                      0x04, 0x83, 0x6f, 0x43, 0x82, 0x0f, 0xdc, 0x5b };
        memcpy(g_s2_test_state.ltk, ltk_doc, 16);
        const uint8_t c1502[25] = { 0x15, 0x91, 0x00, 0x02, 0x00, 0x11, 0x00, 0x00, 0x00,
                                    0x6f, 0xc6, 0xdf, 0x8a, 0xd8, 0xfe, 0xdf, 0x15,
                                    0xbb, 0x8c, 0x15, 0xe9, 0x1f, 0x32, 0x05, 0x44 };
        s2_handle_command_bytes(0u, c1502, 25u);
        const uint8_t b2_doc[16] = { 0x13, 0x4c, 0x97, 0xf5, 0x11, 0xb9, 0xb6, 0xdd,
                                     0x4d, 0x86, 0xfd, 0x40, 0xf5, 0x36, 0xe9, 0xed };
        assert(last_bulk_len == 25 && last_bulk[3] == 0x02u && last_bulk[8] == 0x01u &&
               memcmp(&last_bulk[9], b2_doc, 16) == 0 && g_s2_test_state.pairing_stage == 3u);
        g_s2_test_state.pairing_stage = 0u;

        /* Not latched: replies go back to GATT with BT framing */
        g_sw1_test_usb = 0u;
        g_s2_test_state.cccd_resp1[0] = 1u;
        before = bulk_calls;
        s2_handle_command_bytes(0u, (const uint8_t[8]){ 0x07, 0x91, 0x01, 0x01, 0, 0, 0, 0 }, 8u);
        assert(bulk_calls == before && last_noti_buf[2] == 0x01u && last_noti_buf[4] == 0x10u &&
               last_noti_buf[5] == 0x78u);

        /* Over BLE, 15/02 with transport 0 must not confirm the stored LTK, even with the Pair
         * window open; otherwise any peer gets AES under the bond key of a block it chose. */
        g_s2_test_state.have_ltk = S2_BOND_VALID;
        g_s2_test_state.flags = S2_FLAG_PAIRING_OPEN;
        s2_handle_command_bytes(0u, c1501, 22u);
        assert(g_s2_test_state.pairing_stage == 1u);
        last_noti_len = -1;
        s2_handle_command_bytes(0u, c1502, 25u);
        assert(last_noti_len == -1 && g_s2_test_state.pairing_stage == 0u);
        g_s2_test_state.flags = 0u;
        printf("PASS: Wired Pro Controller 2 descriptors, USB framing, 03/0D init, split flash reply, "
               "retry & paced Report 0x09 + 30-byte motion verified!\n");
    }
#endif

#ifdef S2_BOND_DIAGNOSTICS
    memset(mock_diag_flash, 0xff, sizeof(mock_diag_flash));
    mock_diag_flash[0] = 0x01u;
    g_s2_test_state.bond_diagnostics = 0x0fu;
    g_s2_test_state.report_seq = 191u;
    int writes_before_diag = mock_flash_writes;
    s2_save_bond_diagnostics();
    assert(mock_diag_flash[1] == 0xffu);
    g_s2_test_state.report_seq++;
    s2_save_bond_diagnostics();
    s2_save_bond_diagnostics();
    assert(mock_diag_flash[0] == 0x01u && mock_diag_flash[1] == 0x0fu);
    assert(mock_diag_flash[2] == 0xffu && mock_flash_writes == writes_before_diag + 1);
#endif

    return 0;
}
