/*
 * Host unit tests for Switch 1 Pro Controller (057e:2009) BLE HOGP GATT table,
 * advertising data, subcommand handling (0x02/0x03/0x10/0x30/0x31/0x40/0x48/0x50),
 * 16-slot reply FIFO retry, 0x3F simple HID, 0x30 full state + IMU frames,
 * Switch 1 HD rumble decoding, CSA #2 / PHY resolver, and flash slot persistence.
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
uint8_t g_sw1_test_usb;

static uint8_t  last_usb_id;
static uint8_t  last_usb_buf[64];
static uint32_t last_usb_len;
static int      usb_calls;
static int      usb_busy_count;
static int      usb_tx_locked;
static int      usb_auto_lock;
static uint32_t mock_tick;
static uint8_t  mock_tx_fifo_num;

uint8_t host_ll_tx_fifo_num(void) { return mock_tx_fifo_num; }

int host_usb_send(const uint8_t *p, uint32_t len, uint8_t report_id) {
    assert(len == SW1_USB_BODY_LEN);
    if (usb_tx_locked) {
        return 0; /* EP4 HW busy until host IN token */
    }
    if (usb_busy_count > 0) {
        usb_busy_count--;
        return 0; /* EP4 busy */
    }
    last_usb_id = report_id;
    last_usb_len = len;
    memcpy(last_usb_buf, p, len);
    usb_calls++;
    if (usb_auto_lock) {
        usb_tx_locked = 1;
    }
    return 1;
}

uint32_t host_get_system_tick(void) { return mock_tick; }

static uint16_t last_noti_handle;
static uint8_t  last_noti_buf[128];
static int      last_noti_len;
static int      noti_calls;
static int      noti_fail_count;
static uint8_t  mock_csa2_remap[38];
static uint32_t mock_btn;
static uint32_t mock_raw_btn;
static uint32_t mock_ls;
static uint32_t mock_rs;
static uint16_t mock_trig;
static uint8_t  mock_bat = 100;
static int16_t  mock_imu[6];
static uint8_t  mock_rumble[3]; /* left, right, duration */
static unsigned mock_rumble_calls;
static uint8_t  mock_bond_flash[2][108];
static int      mock_flash_erases;
static int      mock_flash_writes;
static int      mock_interrupt_write;

static uint8_t *mock_flash_record(uint32_t addr) {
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
    noti_calls++;
    return 0;
}

void host_get_local_bdaddr(uint8_t out[6]) {
    const uint8_t mac[6] = { 0x09, 0xb6, 0xbc, 0xd8, 0x17, 0xe4 };
    memcpy(out, mac, 6);
}

uint32_t host_get_buttons(void)      { return mock_btn; }
uint32_t host_get_raw_buttons(void)  { return mock_raw_btn; }
uint32_t host_get_lstick_raw(void)   { return mock_ls; }
uint32_t host_get_rstick_raw(void)   { return mock_rs; }
uint16_t host_get_triggers_raw(void) { return mock_trig; }
uint8_t  host_get_battery_pct(void)  { return mock_bat; }
void host_get_imu(int16_t *ax, int16_t *ay, int16_t *az,
                  int16_t *gx, int16_t *gy, int16_t *gz) {
    *ax = mock_imu[0]; *ay = mock_imu[1]; *az = mock_imu[2];
    *gx = mock_imu[3]; *gy = mock_imu[4]; *gz = mock_imu[5];
}

void host_set_rumble(uint8_t left, uint8_t right, uint8_t duration) {
    assert(duration > 0u && duration <= 100u);
    mock_rumble[0] = left;
    mock_rumble[1] = right;
    mock_rumble[2] = duration;
    mock_rumble_calls++;
}

static void send_out01(uint8_t seq, const uint8_t rumble[8], uint8_t subcmd,
                       const uint8_t *args, uint16_t arg_len) {
    uint8_t att[80];
    memset(att, 0, sizeof(att));
    uint16_t val_len = (uint16_t)(10u + arg_len);
    uint16_t l2cap_len = (uint16_t)(3u + val_len);
    att[2] = (uint8_t)(l2cap_len & 0xffu);
    att[3] = (uint8_t)(l2cap_len >> 8);
    att[9] = seq & 0x0fu;
    if (rumble) {
        memcpy(&att[10], rumble, 8u);
    } else {
        const uint8_t neutral[8] = { 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40 };
        memcpy(&att[10], neutral, 8u);
    }
    att[18] = subcmd;
    if (arg_len > 0u) {
        memcpy(&att[19], args, arg_len);
    }
    last_noti_len = -1;
    sw1_out01_write_cb(att);
}

static void send_out10(uint8_t seq, const uint8_t rumble[8]) {
    uint8_t att[24];
    memset(att, 0, sizeof(att));
    att[2] = (uint8_t)(3u + 9u);
    att[3] = 0u;
    att[9] = seq & 0x0fu;
    memcpy(&att[10], rumble, 8u);
    sw1_out10_write_cb(att);
}

static uint16_t unpack_stick12_x(const uint8_t *d) {
    return (uint16_t)(d[0] | ((d[1] & 0x0fu) << 8));
}

static uint16_t unpack_stick12_y(const uint8_t *d) {
    return (uint16_t)((d[1] >> 4) | (d[2] << 4));
}

static int16_t get_i16(const uint8_t *p) {
    return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

int main(void) {
    memset(mock_bond_flash, 0xff, sizeof(mock_bond_flash));

    /* 1. Verify RAM state budget */
    assert(sizeof(s2_state_t) <= 111u);
    printf("PASS: sizeof(s2_state_t) = %zu bytes (<= 111)\n", sizeof(s2_state_t));

    /* 2. Verify Switch 1 HOGP GATT table layout, UUIDs, PnP ID, Report Refs, Advertising */
    assert(sw1_gatt_table[0].attNum == 0x2du);
    assert(sw1_gatt_table[0x01].attNum == 5u);
    assert(sw1_gatt_table[0x06].attNum == 4u);
    assert(sw1_gatt_table[0x0a].attNum == 5u);
    assert(sw1_gatt_table[0x0f].attNum == 4u);
    assert(sw1_gatt_table[0x13].attNum == 27u);
    assert(sw1_gatt_table[0x03].attrLen == 14u && memcmp(sw1_gatt_table[0x03].pAttrValue, "Pro Controller", 14) == 0);
    const uint8_t exp_pnp[7] = { 0x02, 0x7e, 0x05, 0x09, 0x20, 0x10, 0x02 };
    assert(sw1_gatt_table[0x0e].attrLen == 7u && memcmp(sw1_gatt_table[0x0e].pAttrValue, exp_pnp, 7) == 0);
    assert(sw1_gatt_table[0x1f].pAttrValue[0] == 0x30u && sw1_gatt_table[0x1f].pAttrValue[1] == 0x01u);
    assert(sw1_gatt_table[0x23].pAttrValue[0] == 0x21u && sw1_gatt_table[0x23].pAttrValue[1] == 0x01u);
    assert(sw1_gatt_table[0x27].pAttrValue[0] == 0x3fu && sw1_gatt_table[0x27].pAttrValue[1] == 0x01u);
    assert(sw1_gatt_table[0x2a].pAttrValue[0] == 0x01u && sw1_gatt_table[0x2a].pAttrValue[1] == 0x02u);
    assert(sw1_gatt_table[0x2d].pAttrValue[0] == 0x10u && sw1_gatt_table[0x2d].pAttrValue[1] == 0x02u);
    assert(sw1_gatt_table[SW1_H_IN30].attrLen == 48u);
    assert(sw1_gatt_table[SW1_H_IN21].attrLen == 48u);
    assert(sw1_gatt_table[SW1_H_IN3F].attrLen == 11u);
    assert(sw1_gatt_table[SW1_H_OUT01].attrLen == 48u);
    assert(sw1_gatt_table[SW1_H_OUT10].attrLen == 48u);
    assert(sw1_gatt_table[SW1_H_OUT01].w == sw1_out01_write_cb);
    assert(sw1_gatt_table[SW1_H_OUT10].w == sw1_out10_write_cb);
    assert(sw1_gatt_table[0x1e].pAttrValue != sw1_gatt_table[0x22].pAttrValue);
    assert(sw1_gatt_table[0x22].pAttrValue != sw1_gatt_table[0x26].pAttrValue);
    assert(sw1_gatt_table[0x12].pAttrValue != sw1_gatt_table[0x09].pAttrValue);
    assert(sizeof(sw1_adv_data) == 29u && sw1_adv_data[5] == 0xc4u && sw1_adv_data[6] == 0x03u);
    assert(memcmp(&sw1_adv_data[15], "Pro Controller", 14) == 0);
    assert(sizeof(sw1_scan_rsp) == 16u && memcmp(&sw1_scan_rsp[2], "Pro Controller", 14) == 0);
    printf("PASS: Switch 1 HOGP GATT table & advertising verified!\n");

    /* 2b. Verify CSA #2 selector & symmetric PHY update resolver */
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
        assert(s2_resolve_phy_update(1u, 2u, 1u) == 0u);
        printf("PASS: CSA #2 & PHY update resolver verified!\n");
    }

    /* 3. Connect lifecycle, subcommand 0x02 (Device Info), and SPI flash reads (0x10) */
    memset(&g_s2_test_state, 0, sizeof(g_s2_test_state));
    mock_bat = 82u;
    sw1_on_ble_connect();
    assert(g_s2_test_state.input_mode == 0x3fu && g_s2_test_state.vib_enabled == 1u);
    assert(g_s2_test_state.bat_level == 82u && g_s2_test_state.last_bat_pct == 0xffu);
    g_s2_test_state.cccd_in21[0] = 0x01u;
    g_s2_test_state.cccd_in30[0] = 0x01u;
    g_s2_test_state.cccd_in3f[0] = 0x01u;

    send_out01(0u, NULL, 0x02u, NULL, 0u);
    assert(last_noti_handle == SW1_H_IN21 && last_noti_len == 48);
    assert(last_noti_buf[12] == 0x82u && last_noti_buf[13] == 0x02u);
    assert(last_noti_buf[14] == 0x03u && last_noti_buf[15] == 0x48u);
    assert(last_noti_buf[16] == 0x03u); /* Pro Controller */
    const uint8_t exp_be_mac[6] = { 0xe4, 0x17, 0xd8, 0xbc, 0xb6, 0x09 };
    assert(memcmp(&last_noti_buf[18], exp_be_mac, 6) == 0);
    assert(last_noti_buf[25] == 0x01u); /* SPI colors */

    /* Read factory IMU calibration @ 0x6020 (24 bytes) */
    const uint8_t spi_imu[5] = { 0x20, 0x60, 0x00, 0x00, 24 };
    send_out01(1u, NULL, 0x10u, spi_imu, sizeof(spi_imu));
    assert(last_noti_buf[12] == 0x90u && last_noti_buf[13] == 0x10u);
    assert(last_noti_buf[14] == 0x20u && last_noti_buf[15] == 0x60u && last_noti_buf[18] == 24u);
    assert(get_i16(&last_noti_buf[19 + 0]) == 0);       /* accel origin X */
    assert(get_i16(&last_noti_buf[19 + 6]) == 0x4000);  /* accel coeff X */
    assert(get_i16(&last_noti_buf[19 + 12]) == 0);      /* gyro origin X */
    assert(get_i16(&last_noti_buf[19 + 18]) == 0x343b); /* gyro coeff X */

    /* Read factory Stick calibration @ 0x603D (18 bytes) & verify macOS full-range quirk (max-min <= 1 -> 0x7FF) */
    const uint8_t spi_stk[5] = { 0x3d, 0x60, 0x00, 0x00, 18 };
    send_out01(2u, NULL, 0x10u, spi_stk, sizeof(spi_stk));
    assert(last_noti_buf[18] == 18u);
    assert(unpack_stick12_x(&last_noti_buf[19 + 0]) == 0x7ffu); /* L max X */
    assert(unpack_stick12_y(&last_noti_buf[19 + 0]) == 0x7ffu); /* L max Y */
    assert(unpack_stick12_x(&last_noti_buf[19 + 3]) == 0x800u); /* L ctr X */
    assert(unpack_stick12_y(&last_noti_buf[19 + 3]) == 0x800u); /* L ctr Y */
    assert(unpack_stick12_x(&last_noti_buf[19 + 6]) == 0x7ffu); /* L min X */
    assert(unpack_stick12_y(&last_noti_buf[19 + 6]) == 0x7ffu); /* L min Y */
    assert(unpack_stick12_x(&last_noti_buf[19 + 9]) == 0x800u); /* R ctr X */
    assert(unpack_stick12_x(&last_noti_buf[19 + 12]) == 0x7ffu);/* R min X */
    assert(unpack_stick12_x(&last_noti_buf[19 + 15]) == 0x7ffu);/* R max X */

    /* Read Stick params @ 0x6086 & verify inner deadzone = 0x001 */
    const uint8_t spi_prm[5] = { 0x86, 0x60, 0x00, 0x00, 18 };
    send_out01(3u, NULL, 0x10u, spi_prm, sizeof(spi_prm));
    assert(last_noti_buf[18] == 18u);
    assert(unpack_stick12_x(&last_noti_buf[19 + 3]) == 0x001u);

    /* User stick cal @ 0x8010 returns 0xFF (uncalibrated -> use factory) */
    const uint8_t spi_usr[5] = { 0x10, 0x80, 0x00, 0x00, 22 };
    send_out01(3u, NULL, 0x10u, spi_usr, sizeof(spi_usr));
    assert(last_noti_buf[19] == 0xffu && last_noti_buf[40] == 0xffu);
    printf("PASS: 0x02 device info & 0x10 SPI flash reads verified!\n");

    /* 4. Pending 0x21 FIFO retry under busy TX */
    noti_fail_count = 2;
    const uint8_t mode_30 = 0x30u;
    const uint8_t leds = 0x05u;
    send_out01(4u, NULL, 0x03u, &mode_30, 1u);
    assert(last_noti_len == -1 && g_s2_test_state.input_mode == 0x30u && g_s2_test_state.q_count == 1u);
    send_out01(5u, NULL, 0x30u, &leds, 1u);
    assert(last_noti_len == -1 && g_s2_test_state.player_lights == 0x05u && g_s2_test_state.q_count == 2u);
    sw1_flush_pending_replies();
    assert(g_s2_test_state.q_count == 0u);
    assert(last_noti_handle == SW1_H_IN21 && last_noti_buf[13] == 0x30u);
    send_out01(6u, NULL, 0x31u, NULL, 0u);
    assert(last_noti_buf[12] == 0xb0u && last_noti_buf[13] == 0x31u && last_noti_buf[14] == 0x05u);
    printf("PASS: Pending 0x21 FIFO retry & player lights verified!\n");

    /* 5. Input 0x3F Simple HID report & change detection */
    const uint8_t mode_3f = 0x3fu;
    send_out01(7u, NULL, 0x03u, &mode_3f, 1u);
    mock_btn = (1u << 13) | (1u << 9) | (1u << 6); /* South (bit13=Xbox A -> 0x01 B) + D-pad Up+Right (hat=1) */
    mock_ls = (0x00u << 8) | (0x00u << 24); /* Full Right, Full Up (Y=0) */
    mock_rs = (0x80u << 8) | (0x80u << 24);
    mock_trig = 0u;
    noti_calls = 0;
    sw1_send_input_report();
    assert(noti_calls == 1 && last_noti_handle == SW1_H_IN3F && last_noti_len == 11);
    assert(last_noti_buf[0] == 0x01u && last_noti_buf[2] == 1u);
    assert(last_noti_buf[3] == 0xffu && last_noti_buf[4] == 0xffu); /* LX = +max */
    assert(last_noti_buf[5] == 0x00u && last_noti_buf[6] == 0x00u); /* LY = Up (0) */
    /* Unchanged state suppresses redundant 0x3F packets until idle keepalive */
    sw1_send_input_report();
    assert(noti_calls == 1);
    /* Verify East(bit12->0x02 A), West(bit4->0x04 Y), North(bit5->0x08 X) in 0x3F */
    mock_btn = (1u << 12) | (1u << 4);
    sw1_send_input_report();
    assert(last_noti_buf[0] == (0x02u | 0x04u));
    mock_btn = (1u << 5);
    sw1_send_input_report();
    assert(last_noti_buf[0] == 0x08u);
    /* Busy-TX must not update last_simple so both press and release retry on next poll */
    int prev_calls = noti_calls;
    mock_btn = (1u << 13);
    noti_fail_count = 1;
    assert(sw1_send_input_report() != 0);
    assert(sw1_send_input_report() == 0);
    assert(noti_calls == prev_calls + 1 && last_noti_buf[0] == 0x01u);
    /* Release during busy-TX also retries immediately once TX clears */
    prev_calls = noti_calls;
    mock_btn = 0u;
    noti_fail_count = 1;
    assert(sw1_send_input_report() != 0);
    assert(sw1_send_input_report() == 0);
    assert(noti_calls == prev_calls + 1 && last_noti_buf[0] == 0x00u);
    printf("PASS: 0x3F simple HID mode verified!\n");

    /* 6. Input 0x30 Full State + IMU frames + 12-bit sticks + buttons */
    send_out01(8u, NULL, 0x03u, &mode_30, 1u);
    const uint8_t imu_on = 1u;
    send_out01(9u, NULL, 0x40u, &imu_on, 1u);
    assert(g_s2_test_state.imu_enabled == 1u);

    mock_bat = 90u;
    mock_btn = (1u << 13) | (1u << 9) | (1u << 6) | (1u << 16); /* South (bit13=Xbox A -> 0x04 B), Up, Right, Capture */
    mock_ls = (0x00u << 8) | (0xffu << 24); /* X inv->0xff (0xFFF), Y inv->0x00 (0x000) */
    mock_rs = (0x80u << 8) | (0x80u << 24);
    mock_trig = (0x80u << 8) | 0x00u; /* ZR > 0x4d only */
    mock_imu[0] = -526; mock_imu[1] = -100; mock_imu[2] = 4120;
    mock_imu[3] = 200;  mock_imu[4] = -300; mock_imu[5] = 400;
    sw1_send_input_report();
    assert(last_noti_handle == SW1_H_IN30 && last_noti_len == 48);
    assert(last_noti_buf[1] == 0x80u); /* Full battery */
    assert(last_noti_buf[2] == (0x04u | 0x80u)); /* B (South) + ZR */
    assert(last_noti_buf[3] == 0x20u); /* Capture */
    assert(last_noti_buf[4] == (0x02u | 0x04u)); /* Up + Right */
    assert(last_noti_buf[5] == 0xffu && last_noti_buf[6] == 0x0fu && last_noti_buf[7] == 0x00u);
    for (unsigned f = 0; f < 3u; f++) {
        const uint8_t *im = &last_noti_buf[12u + f * 12u];
        assert(get_i16(&im[0]) == -526 && get_i16(&im[2]) == -100 && get_i16(&im[4]) == 4120);
        assert(get_i16(&im[6]) == 200  && get_i16(&im[8]) == -300 && get_i16(&im[10]) == 400);
    }
    /* Verify East(bit12->0x08 A), West(bit4->0x01 Y), North(bit5->0x02 X) in 0x30 */
    mock_trig = 0u;
    mock_btn = (1u << 12) | (1u << 4) | (1u << 5);
    sw1_send_input_report();
    assert(last_noti_buf[2] == (0x08u | 0x01u | 0x02u));
    /* Square (Map) raw button bit 27 -> Capture */
    mock_btn = 0u;
    mock_raw_btn = 1u << 27;
    sw1_send_input_report();
    assert(last_noti_buf[3] == 0x20u);
    mock_raw_btn = 0u;
    printf("PASS: 0x30 full input report & 3x IMU frames verified!\n");

    /* 7. Battery notification */
    g_s2_test_state.cccd_bat[0] = 0x01u;
    mock_bat = 65u;
    sw1_notify_battery();
    assert(last_noti_handle == SW1_H_BAT_LVL && last_noti_len == 1 && last_noti_buf[0] == 65u);
    printf("PASS: Battery service notifications verified!\n");

    /* 8. Switch 1 HD rumble decoding + enable/disable + L2 length check + disconnect cleanup */
    mock_rumble_calls = 0u;
    /* Left: HF max (0xc8), Right: LF mid (~0x59 -> step=50 -> 100) */
    const uint8_t rumb_active[8] = {
        0x74, 0xc8, 0x3d, 0x40,
        0x74, 0x01, 0x3d, 0x59,
    };
    send_out10(0u, rumb_active);
    assert(mock_rumble_calls == 1u && mock_rumble[0] == 255u && mock_rumble[1] == 100u);
    /* Neutral rumble via 0x01 must NOT stop active rumble */
    send_out01(10u, NULL, 0x04u, NULL, 0u);
    assert(mock_rumble_calls == 1u);
    /* Neutral rumble via 0x10 DOES stop active rumble */
    const uint8_t rumb_neutral[8] = { 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40 };
    send_out10(1u, rumb_neutral);
    assert(mock_rumble_calls == 2u && mock_rumble[0] == 0u && mock_rumble[1] == 0u);
    /* Disable vibration via subcmd 0x48 0x00 */
    const uint8_t vib_off = 0u;
    send_out01(11u, NULL, 0x48u, &vib_off, 1u);
    send_out10(2u, rumb_active);
    assert(mock_rumble_calls == 2u);
    /* Oversized ATT write guard */
    uint8_t bad_att[16] = { 0, 0, 200, 0 };
    last_noti_len = -1;
    sw1_out01_write_cb(bad_att);
    assert(last_noti_len == -1);
    /* Disconnect resets CCCDs & stops rumble */
    const uint8_t vib_on = 1u;
    send_out01(12u, NULL, 0x48u, &vib_on, 1u);
    send_out10(3u, rumb_active);
    assert(mock_rumble_calls == 3u);
    sw1_on_ble_disconnect();
    assert(mock_rumble_calls == 4u && mock_rumble[0] == 0u && mock_rumble[1] == 0u);
    assert(g_s2_test_state.cccd_in30[0] == 0u && g_s2_test_state.cccd_in21[0] == 0u);
    assert(g_s2_test_state.input_mode == 0x3fu && g_s2_test_state.imu_enabled == 0u);
    printf("PASS: Switch 1 HD rumble, L2 length guard, and disconnect reset verified!\n");

    /* 9. Flash config, 4-slot resolution, MAC derivation & v4 record migration */
    memset(mock_bond_flash, 0xff, sizeof(mock_bond_flash));
    s2_bt_boot_t b = { 0 };
    s2_cfg_load_bt(&b);
    assert(b.slot_modes == S2_DEFAULT_SLOT_MODES);
    assert(s2_resolve_bt_boot(&b, 3u, 0xffu) == 0u && b.mode == S2_SLOT_MODE_SW1);
    assert(s2_cfg_save_bt(&b, 1u) == 1 && b.mac_gen == 1u);
    s2_bt_boot_t b2 = { 0 };
    s2_cfg_load_bt(&b2);
    assert(b2.slot == 3u && b2.mode == S2_SLOT_MODE_SW1 && b2.mac_gen == 1u);
    /* Saved wired USB mode (record byte 41) round-trips. */
    assert(b2.wired == 0u);
    b2.wired = USB_MODE_SWITCH;
    assert(s2_cfg_save_bt(&b2, 0u) == 1);
    s2_bt_boot_t b3 = { 0 };
    s2_cfg_load_bt(&b3);
    assert(b3.wired == USB_MODE_SWITCH && b3.slot == 3u);
    /* Assign Down (1) + Y (SW1=0) -> mode_changed = 1 */
    assert(s2_resolve_bt_boot(&b2, 1u, S2_SLOT_MODE_SW1) == 1u && b2.slot == 1u && b2.mode == S2_SLOT_MODE_SW1);
    /* Corrupt CRC test */
    mock_bond_flash[0][28] ^= 0xffu;
    mock_bond_flash[1][28] ^= 0xffu;
    assert(s2_cfg_load() == 0u);
    printf("PASS: Flash persistence & 4-slot Switch 1 mode resolution verified!\n");

    /* 10. Wired USB Switch 1 Pro Controller (057e:2009) descriptors */
    assert(sw1_usb_dev_desc[0] == 18u && sw1_usb_dev_desc[1] == 0x01u && sw1_usb_dev_desc[7] == 8u);
    assert(sw1_usb_dev_desc[8] == 0x7eu && sw1_usb_dev_desc[9] == 0x05u);
    assert(sw1_usb_dev_desc[10] == 0x09u && sw1_usb_dev_desc[11] == 0x20u);
    assert(sw1_usb_cfg_desc[2] == sizeof(sw1_usb_cfg_desc) && sw1_usb_cfg_desc[3] == 0u);
    assert(sw1_usb_cfg_desc[18] == 9u && sw1_usb_cfg_desc[19] == 0x21u && sw1_usb_cfg_desc[24] == 0x22u);
    assert((sw1_usb_cfg_desc[25] | (sw1_usb_cfg_desc[26] << 8)) == sizeof(sw1_usb_report_desc));
    assert(sw1_usb_cfg_desc[29] == 0x84u && sw1_usb_cfg_desc[36] == 0x05u); /* EP4 IN, EP5 OUT */
    {
        /* Report descriptor: well-formed short items, balanced collections, expected report IDs. */
        static const uint8_t kIds[7] = { 0x30u, 0x21u, 0x81u, 0x01u, 0x10u, 0x80u, 0x82u };
        unsigned i = 0, depth = 0, nids = 0;
        while (i < sizeof(sw1_usb_report_desc)) {
            uint8_t pfx = sw1_usb_report_desc[i];
            unsigned sz = (pfx & 3u) == 3u ? 4u : (pfx & 3u);
            if (pfx == 0xa1u) depth++;
            if (pfx == 0xc0u) { assert(depth > 0u); depth--; }
            if (pfx == 0x85u) { assert(nids < 7u && sw1_usb_report_desc[i + 1] == kIds[nids]); nids++; }
            i += 1u + sz;
        }
        assert(i == sizeof(sw1_usb_report_desc) && depth == 0u && nids == 7u);
    }
    printf("PASS: Wired Switch 1 USB descriptors verified (report descriptor %zu B)!\n",
           sizeof(sw1_usb_report_desc));

    /* 11. Wired USB: 0x80 handshake, 0x01 subcommands -> 0x21, paced 0x30 streaming */
    memset(&g_s2_test_state, 0xa5, sizeof(g_s2_test_state));
    sw1_usb_begin();
    g_sw1_test_usb = 1u;
    assert(g_s2_test_state.input_mode == 0x30u && g_s2_test_state.vib_enabled == 1u);
    assert(g_s2_test_state.usb_stream == 0u && g_s2_test_state.q_count == 0u);
    noti_calls = 0;
    usb_calls = 0;
    {
        const uint8_t hs[2] = { 0x80u, 0x02u };
        sw1_usb_out(hs, 2u);
        assert(usb_calls == 1 && last_usb_id == 0x81u && last_usb_buf[0] == 0x02u);
        const uint8_t st[2] = { 0x80u, 0x01u };
        sw1_usb_out(st, 2u);
        assert(last_usb_id == 0x81u && last_usb_buf[0] == 0x01u && last_usb_buf[2] == 0x03u);
        assert(last_usb_buf[3] == 0xe4u && last_usb_buf[8] == 0x09u); /* big-endian BD_ADDR */
        /* EP4 busy: 0x81 reply is retried from the poll loop */
        usb_busy_count = 1;
        const uint8_t baud[2] = { 0x80u, 0x03u };
        sw1_usb_out(baud, 2u);
        assert(usb_calls == 2 && g_s2_test_state.usb_pend81 == 0x03u);
        sw1_usb_poll();
        assert(usb_calls == 3 && last_usb_buf[0] == 0x03u && g_s2_test_state.usb_pend81 == 0u);
        /* No 0x30 streaming before 0x80 0x04 */
        mock_tick = 1000u << 10;
        sw1_usb_poll();
        assert(usb_calls == 3);
        const uint8_t hid_only[2] = { 0x80u, 0x04u };
        sw1_usb_out(hid_only, 2u);
        assert(g_s2_test_state.usb_stream == 1u && usb_calls == 3);
    }
    {
        /* Subcommand 0x02 (device info) via USB Output 0x01 -> Input 0x21, 63-byte body */
        uint8_t out01[64];
        memset(out01, 0, sizeof(out01));
        out01[0] = 0x01u;
        out01[1] = 0x00u;
        const uint8_t neutral[8] = { 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40 };
        memcpy(&out01[2], neutral, 8u);
        out01[10] = 0x02u;
        sw1_usb_out(out01, 11u);
        assert(usb_calls == 4 && last_usb_id == 0x21u && last_usb_len == 63u);
        assert(last_usb_buf[12] == 0x82u && last_usb_buf[13] == 0x02u && last_usb_buf[16] == 0x03u);
        assert((last_usb_buf[1] & 0x0fu) == 0x01u && (last_usb_buf[1] & 0x10u)); /* USB powered + charging */
        /* SPI read 0x6020 (IMU cal) */
        out01[10] = 0x10u;
        out01[11] = 0x20u; out01[12] = 0x60u; out01[13] = 0x00u; out01[14] = 0x00u; out01[15] = 24u;
        sw1_usb_out(out01, 16u);
        assert(last_usb_id == 0x21u && last_usb_buf[12] == 0x90u && last_usb_buf[18] == 24u);
        assert(last_usb_buf[19 + 7] == 0x40u);
        /* Device info tail matches real Pro / 8BitDo dongle: ... 03 01 */
        out01[10] = 0x02u;
        sw1_usb_out(out01, 11u);
        assert(last_usb_buf[24] == 0x03u && last_usb_buf[25] == 0x01u);
        /* Serial reads 0xff, 0x6012..0x6013 = 03 a0 */
        out01[10] = 0x10u;
        out01[11] = 0x00u; out01[12] = 0x60u; out01[15] = 20u;
        sw1_usb_out(out01, 16u);
        for (unsigned i = 0; i < 16u; i++) assert(last_usb_buf[19 + i] == 0xffu);
        assert(last_usb_buf[19 + 0x12] == 0x03u && last_usb_buf[19 + 0x13] == 0xa0u);
        /* Console USB pairing: subcmd 0x01 arg 0x04 -> ACK 0x81, data 03 */
        out01[10] = 0x01u; out01[11] = 0x04u;
        sw1_usb_out(out01, 12u);
        assert(last_usb_id == 0x21u && last_usb_buf[12] == 0x81u && last_usb_buf[13] == 0x01u &&
               last_usb_buf[14] == 0x03u && last_usb_buf[15] == 0x00u);
        /* NFC/IR MCU config: subcmd 0x21 -> ACK 0xa0, data 01 00 ff 00 03 00 05 01 */
        out01[10] = 0x21u; out01[11] = 0x21u;
        sw1_usb_out(out01, 12u);
        {
            const uint8_t want[10] = { 0xa0, 0x21, 0x01, 0x00, 0xff, 0x00, 0x03, 0x00, 0x05, 0x01 };
            assert(memcmp(&last_usb_buf[12], want, 10u) == 0 && last_usb_buf[22] == 0x00u);
        }
        /* Enable IMU (0x40) */
        out01[10] = 0x40u; out01[11] = 1u;
        sw1_usb_out(out01, 12u);
        assert(g_s2_test_state.imu_enabled == 1u);

        /* Burst of 12 pipelined SPI flash reads while EP4 is busy preserves strict FIFO order */
        static const uint16_t kBurstAddrs[12] = {
            0x6000u, 0x6012u, 0x601bu, 0x6020u, 0x603du, 0x6050u,
            0x6080u, 0x6086u, 0x6098u, 0x8010u, 0x603du, 0x6020u,
        };
        usb_tx_locked = 1;
        for (unsigned i = 0; i < 12u; i++) {
            out01[10] = 0x10u;
            out01[11] = (uint8_t)(kBurstAddrs[i] & 0xffu);
            out01[12] = (uint8_t)(kBurstAddrs[i] >> 8);
            out01[13] = 0u; out01[14] = 0u; out01[15] = 18u;
            sw1_usb_out(out01, 16u);
        }
        assert(g_s2_test_state.q_count == 12u);
        usb_auto_lock = 1;
        for (unsigned i = 0; i < 12u; i++) {
            int before = usb_calls;
            usb_tx_locked = 0;
            sw1_usb_poll();
            assert(usb_calls == before + 1 && last_usb_id == 0x21u && last_usb_buf[13] == 0x10u);
            uint16_t got = (uint16_t)last_usb_buf[14] | ((uint16_t)last_usb_buf[15] << 8);
            assert(got == kBurstAddrs[i]);
        }
        usb_auto_lock = 0;
        usb_tx_locked = 0;
        assert(g_s2_test_state.q_count == 0u);
    }
    {
        /* Paced 0x30: at most one report per 8 ms (125 ticks of 1024 sys-ticks) */
        mock_imu[0] = 0x1234; mock_imu[5] = -2;
        mock_tick = 5000u << 10;
        int before = usb_calls;
        sw1_usb_poll();
        assert(usb_calls == before + 1 && last_usb_id == 0x30u && last_usb_len == 63u);
        assert(last_usb_buf[12] == 0x34u && last_usb_buf[13] == 0x12u);
        assert(last_usb_buf[12 + 24 + 10] == 0xfeu && last_usb_buf[12 + 24 + 11] == 0xffu);
        for (unsigned i = SW1_BODY_LEN; i < SW1_USB_BODY_LEN; i++) assert(last_usb_buf[i] == 0u);
        mock_tick += 124u << 10;
        sw1_usb_poll();
        assert(usb_calls == before + 1);
        mock_tick += 1u << 10;
        sw1_usb_poll();
        assert(usb_calls == before + 2 && last_usb_id == 0x30u);
        /* Busy EP4 does not consume the slot: retried on the next poll */
        mock_tick += 200u << 10;
        usb_busy_count = 1;
        sw1_usb_poll();
        assert(usb_calls == before + 2);
        sw1_usb_poll();
        assert(usb_calls == before + 3);
        /* 0x80 0x05 stops streaming */
        const uint8_t stop[2] = { 0x80u, 0x05u };
        sw1_usb_out(stop, 2u);
        mock_tick += 200u << 10;
        sw1_usb_poll();
        assert(usb_calls == before + 3 && g_s2_test_state.usb_stream == 0u);
    }
    {
        /* Output 0x10 rumble over USB drives the ERM motors; no GATT traffic at all */
        unsigned r0 = mock_rumble_calls;
        uint8_t out10[10] = { 0x10u, 0x01u, 0x00, 0xc8, 0x00, 0x72, 0x00, 0xc8, 0x00, 0x72 };
        sw1_usb_out(out10, sizeof(out10));
        assert(mock_rumble_calls == r0 + 1u && mock_rumble[0] > 0u && mock_rumble[1] > 0u);
        /* Oversized / truncated reports are ignored */
        const uint8_t tiny[1] = { 0x80u };
        sw1_usb_out(tiny, 1u);
        assert(noti_calls == 0);
    }
    g_sw1_test_usb = 0u;
    printf("PASS: Wired USB Switch 1 handshake, 0x21 replies, paced 0x30 IMU stream & rumble verified!\n");

    /* 12. BLE TX-FIFO cap allows 1 in-flight unACKed report, drops >=2 backlog without blocking USB */
    {
        sw1_on_ble_connect();
        g_s2_test_state.cccd_in3f[0] = 0x01u;
        g_s2_test_state.cccd_in30[0] = 0x01u;
        g_sw1_test_usb = 0u;

        mock_btn = 1u << 12; /* A */
        int before = noti_calls;
        mock_tx_fifo_num = 1u;
        g_s2_test_state.input_mode = 0x3fu;
        assert(sw1_send_input_report() == 0 && noti_calls == before + 1 && last_noti_handle == SW1_H_IN3F);
        g_s2_test_state.input_mode = 0x30u;
        assert(sw1_send_input_report() == 0 && noti_calls == before + 2 && last_noti_handle == SW1_H_IN30);

        mock_tx_fifo_num = 2u;
        g_s2_test_state.input_mode = 0x3fu;
        assert(sw1_send_input_report() == 1 && noti_calls == before + 2);
        g_s2_test_state.input_mode = 0x30u;
        assert(sw1_send_input_report() == 1 && noti_calls == before + 2);

        /* Wired USB ignores BLE TX FIFO depth */
        sw1_usb_begin();
        g_sw1_test_usb = 1u;
        g_s2_test_state.usb_stream = 1u;
        mock_tx_fifo_num = 3u;
        int usb_before = usb_calls;
        assert(sw1_send_input_report() == 0 && usb_calls == usb_before + 1);
        mock_tx_fifo_num = 0u;
        g_sw1_test_usb = 0u;
        printf("PASS: Switch 1 BLE TX-FIFO pacing verified!\n");
    }

    return 0;
}
