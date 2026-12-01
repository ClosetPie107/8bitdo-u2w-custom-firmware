/* U2W Elite Series 2 BLE report format, as documented by the U2W Toolkit
 * prototype. Apple uses 045e:0b05 and a 39-byte report including its ID.
 */
#include <stdint.h>
#include "s2_state.h"

#ifdef HOST_TEST
#include <string.h>
extern volatile uint8_t g_elite_test_mode_latch, g_elite_test_output_report_ref;
#define ELITE_MODE_LATCH g_elite_test_mode_latch
#define ELITE_OUTPUT_REPORT_REF g_elite_test_output_report_ref
#define elite_copy(dst, src, len) memcpy((dst), (src), (len))
#define elite_fill(dst, v, len) memset((dst), (v), (len))
extern volatile uint32_t g_elite_test_raw_buttons;
#define ELITE_RAW_BUTTONS g_elite_test_raw_buttons
#else
extern void stock_copy_bytes(void *dst, const void *src, unsigned len);
#define ELITE_MODE_LATCH S2_STOCK_BT
/* First byte of the initialized stock HID Output Report Reference. */
#define ELITE_OUTPUT_REPORT_REF (*(volatile uint8_t *)0x00845a14u)
#define elite_copy(dst, src, len) stock_copy_bytes((dst), (src), (len))
extern void stock_fill_bytes(void *dst, unsigned value, unsigned len);
#define elite_fill(dst, v, len) stock_fill_bytes((dst), (v), (len))
/* Raw button word; bit 27 is the physical Square (Turbo) button (as in s2_proto.c). */
#define ELITE_RAW_BUTTONS (*(const volatile uint32_t *)0x00845fe8u)
#endif

#ifdef ELITE_MODERN
/* Xbox Elite Series 2, firmware 5.13+ BLE layout (045e:0b22): the Series report
 * plus profile (byte 16), 0x99 nibble (17) and paddle bitmap (18), as SDL's
 * HIDAPI Xbox One Bluetooth driver reads its 20-byte packet with report ID. */
#define ELITE_REPORT_SIZE 19u
#elif defined(ELITE_SERIES)
/* Xbox Series X|S (model 1914) for Windows XInput: 16-byte report, layout as in
 * Mystfit ESP32-BLE-CompositeHID XboxGamepadInputReportData. */
#define ELITE_REPORT_SIZE 16u
#else
#define ELITE_REPORT_SIZE 38u
#endif

void elite_pack_report(uint8_t out[ELITE_REPORT_SIZE], const uint8_t stock[33]) {
    for (unsigned i = 0; i < 4u; ++i) {
        out[i * 2u] = out[i * 2u + 1u] = stock[i + 1u];
    }
    for (unsigned i = 0; i < 2u; ++i) {
        uint8_t trigger = stock[6u - i];
        out[8u + i * 2u] = (uint8_t)((trigger << 2) | (trigger >> 6));
        out[9u + i * 2u] = trigger >> 6;
    }
    unsigned hat = stock[0];
    if (hat < 8u) ++hat;
    else hat = 0u;
    out[12] = hat;
    out[13] = stock[7] & 0xdbu;
    out[14] = stock[8] & 0x7cu;
#ifdef ELITE_MODERN
    out[15] = out[16] = out[17] = 0u; /* record, profile 0 (paddles unmapped), 0x99 */
    /* P1 = R4, P2 = PR, P3 = L4, P4 = PL, same bits as the 0b05 report. */
    unsigned extra = stock[9], buttons = stock[7];
    out[18] = (((extra & 2u) | (buttons & 4u)) >> 1)
            | (((extra & 1u) | ((buttons & 32u) >> 4)) << 2);
}
#elif defined(ELITE_SERIES)
    out[15] = (uint8_t)((ELITE_RAW_BUTTONS >> 27) & 1u); /* Square (Turbo) -> Share */
}
#else
    for (unsigned i = 15u; i < ELITE_REPORT_SIZE; ++i) out[i] = 0u;
    /* P1 = R4, P2 = PR, P3 = L4, P4 = PL. Profile byte stays zero. */
    unsigned extra = stock[9], buttons = stock[7];
    out[16] = (((extra & 2u) | (buttons & 4u)) >> 1)
            | (((extra & 1u) | ((buttons & 32u) >> 4)) << 2);
    /* The notification hook supplies a separate output buffer. */
    elite_copy(out + 22, stock + 14, 12u);
}
#endif

static unsigned elite_motor_scale(unsigned strength, unsigned loop_count) {
    if (strength >= 100u) return 255u;
    if (loop_count) return (strength * 164u) >> 6;

    /* Apple sends strength = 100 * intensity^2. For an amplitude to round
     * up to candidate, (2 * candidate - 1)^2 must be <= strength * 51^2.
     */
    unsigned scaled_square = strength * 2601u;
    unsigned root = 0u;
    for (unsigned bit = 128u; bit; bit >>= 1) {
        unsigned candidate = root + bit;
        unsigned midpoint = 2u * candidate - 1u;
        if (midpoint * midpoint <= scaled_square) root = candidate;
    }
    return root;
}

#ifndef HOST_TEST
static
#endif
int elite_decode_rumble(const uint8_t *p, uint8_t motors[2]) {
    /* The stock ATT callback receives a packet with its value at byte 9. */
    if (p[2] != 11u || p[3] != 0u) return 0;
    unsigned left = p[10];
    if (left < p[12]) left = p[12];
    unsigned right = p[11];
    if (right < p[13]) right = p[13];
    motors[0] = elite_motor_scale(left, p[16]);
    motors[1] = elite_motor_scale(right, p[16]);
    return 1;
}

#ifdef HOST_TEST
unsigned elite_test_motor_scale(uint8_t strength, uint8_t loop_count) {
    return elite_motor_scale(strength, loop_count);
}
#endif

extern int stock_gatt_notify(uint16_t conn, uint16_t handle, const uint8_t *value, int len);
extern int stock_ble_rumble(void *p);
extern void stock_set_rumble(uint8_t left, uint8_t right, uint8_t duration);
extern const uint8_t stock_hid_map[113], stock_hid_pnp[7];
extern const uint8_t stock_hid_name[26];
extern uint8_t elite_map_ram[113], elite_pnp_ram[7];
#ifdef ELITE_MODERN
#define ELITE_MAP_LEN 219u
#elif defined(ELITE_SERIES)
#define ELITE_MAP_LEN 198u
#endif
#ifdef ELITE_SERIES
extern uint8_t elite_hidmap_ram[ELITE_MAP_LEN];
/* Shared stock ATT Report Map length (stock 113), patched only in Series builds. */
__attribute__((section(".elite_map_len"), used)) static const uint32_t elite_map_len = ELITE_MAP_LEN;
#endif
extern uint8_t elite_name_ram[26];

/* Keep the stock appearance and advertised services. The scan response and
 * the GAP Device Name return the same full name. */
__attribute__((section(".elite_fixed"))) const uint8_t elite_adv_data[30] = {
    16, 0x08, '8','B','i','t','D','o',' ','U','2','W',' ','X','b','o','x',
    2, 0x01, 0x06,               /* General Discoverable, LE only */
    3, 0x19, 0xc4, 0x03,         /* Gamepad appearance */
    5, 0x02, 0x12, 0x18, 0x0f, 0x18, /* HID and Battery services */
};
/* The scan response sends only the AD field. Its zero padding fills the
 * 26-byte GAP characteristic shared with stock mode. */
__attribute__((section(".elite_fixed"))) const uint8_t elite_scan_rsp[28] = "\x17\x09" "8BitDo Ultimate 2 Xbox";

/* Keep the stock ATT map length. A 16-bit Usage Page and four balanced
 * Push/Pop pairs bring the Elite map to 113 bytes with explicit Logical Min
 * on sticks (0), hat switch (1..8, 0=null), and buttons (0..1), and 10-bit
 * trigger max (0..1023) so Linux hid-generic decodes them accurately.
 * Keep the map and PnP ID together to share flash alignment padding.
 */
#ifdef ELITE_MODERN
/* Elite Series 2 BLE descriptor (firmware 5.17/5.23 Linux captures, 464 B)
 * reduced to 219 bytes: the separate consumer (0x0C) and keyboard (0x05)
 * application collections are dropped and redundant global items removed.
 * Axes are declared as on the genuine controller: right stick Z/Rz, LT
 * Simulation Brake, RT Accelerator. Windows xinputhid picks its sparse button
 * table (1,2,4,5,7,8,11..15) only when a Brake usage is present; without it,
 * it maps Button 1..12 consecutively and X/Y/LB/RB/View/Menu come out shifted.
 * The trigger declarations match the Series descriptor byte for byte. */
static const struct {
    uint8_t map[ELITE_MAP_LEN];
    uint8_t pnp[7];
} elite_hid = {
    .map = {
        0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x01, 0x09, 0x01, 0xa1, 0x00,
        0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x27, 0xff, 0xff, 0x00, 0x00, 0x95,
        0x02, 0x75, 0x10, 0x81, 0x02, 0xc0, 0x09, 0x01, 0xa1, 0x00, 0x09, 0x32,
        0x09, 0x35, 0x81, 0x02, 0xc0, 0x05, 0x02, 0x09, 0xc5, 0x26, 0xff, 0x03,
        0x95, 0x01, 0x75, 0x0a, 0x81, 0x02, 0x25, 0x00, 0x75, 0x06, 0x81, 0x03,
        0x09, 0xc4, 0x26, 0xff, 0x03, 0x75, 0x0a, 0x81, 0x02, 0x25, 0x00, 0x75,
        0x06, 0x81, 0x03, 0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08, 0x35,
        0x00, 0x46, 0x3b, 0x01, 0x66, 0x14, 0x00, 0x75, 0x04, 0x81, 0x42, 0x15,
        0x00, 0x25, 0x00, 0x45, 0x00, 0x65, 0x00, 0x81, 0x03, 0x05, 0x09, 0x19,
        0x01, 0x29, 0x0f, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0f, 0x81, 0x02, 0x95,
        0x01, 0x81, 0x03, 0x05, 0x0c, 0x0a, 0xb2, 0x00, 0x81, 0x02, 0x75, 0x07,
        0x81, 0x03, 0x09, 0x01, 0xa1, 0x01, 0x0a, 0x85, 0x00, 0x26, 0xff, 0x00,
        0x75, 0x08, 0x81, 0x02, 0x0a, 0x99, 0x00, 0x75, 0x04, 0x81, 0x02, 0x81,
        0x03, 0x0a, 0x81, 0x00, 0x81, 0x02, 0x81, 0x03, 0xc0, 0x05, 0x0f, 0x09,
        0x21, 0x85, 0x03, 0xa1, 0x02, 0x09, 0x97, 0x25, 0x01, 0x91, 0x02, 0x91,
        0x03, 0x09, 0x70, 0x25, 0x64, 0x75, 0x08, 0x95, 0x04, 0x91, 0x02, 0x09,
        0x50, 0x66, 0x01, 0x10, 0x55, 0x0e, 0x26, 0xff, 0x00, 0x95, 0x01, 0x91,
        0x02, 0x09, 0xa7, 0x91, 0x02, 0x65, 0x00, 0x55, 0x00, 0x09, 0x7c, 0x91,
        0x02, 0xc0, 0xc0,
    },
    .pnp = {2u, 0x5eu, 0x04u, 0x22u, 0x0bu, 0x13u, 0x05u},
};
#elif defined(ELITE_SERIES)
/* Mystfit XboxOneS_1914_HIDDescriptor (known to bind Windows' xinputhid) with
 * its redundant global items removed: 283 -> 198 bytes, every main item keeps
 * the same usages and global state. 045e:0b13 version 0x0509. */
static const struct {
    uint8_t map[ELITE_MAP_LEN];
    uint8_t pnp[7];
} elite_hid = {
    .map = {
        0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x01, 0x09, 0x01, 0xa1, 0x00,
        0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x27, 0xff, 0xff, 0x00, 0x00, 0x95,
        0x02, 0x75, 0x10, 0x81, 0x02, 0xc0, 0x09, 0x01, 0xa1, 0x00, 0x09, 0x32,
        0x09, 0x35, 0x81, 0x02, 0xc0, 0x05, 0x02, 0x09, 0xc5, 0x26, 0xff, 0x03,
        0x95, 0x01, 0x75, 0x0a, 0x81, 0x02, 0x25, 0x00, 0x75, 0x06, 0x81, 0x03,
        0x09, 0xc4, 0x26, 0xff, 0x03, 0x75, 0x0a, 0x81, 0x02, 0x25, 0x00, 0x75,
        0x06, 0x81, 0x03, 0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08, 0x35,
        0x00, 0x46, 0x3b, 0x01, 0x66, 0x14, 0x00, 0x75, 0x04, 0x81, 0x42, 0x15,
        0x00, 0x25, 0x00, 0x45, 0x00, 0x65, 0x00, 0x81, 0x03, 0x05, 0x09, 0x19,
        0x01, 0x29, 0x0f, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0f, 0x81, 0x02, 0x25,
        0x00, 0x95, 0x01, 0x81, 0x03, 0x05, 0x0c, 0x0a, 0xb2, 0x00, 0x25, 0x01,
        0x81, 0x02, 0x25, 0x00, 0x75, 0x07, 0x81, 0x03, 0x05, 0x0f, 0x09, 0x21,
        0x85, 0x03, 0xa1, 0x02, 0x09, 0x97, 0x25, 0x01, 0x75, 0x04, 0x91, 0x02,
        0x25, 0x00, 0x91, 0x03, 0x09, 0x70, 0x25, 0x64, 0x75, 0x08, 0x95, 0x04,
        0x91, 0x02, 0x09, 0x50, 0x66, 0x01, 0x10, 0x55, 0x0e, 0x26, 0xff, 0x00,
        0x95, 0x01, 0x91, 0x02, 0x09, 0xa7, 0x91, 0x02, 0x65, 0x00, 0x55, 0x00,
        0x09, 0x7c, 0x91, 0x02, 0xc0, 0xc0,
    },
    .pnp = {2u, 0x5eu, 0x04u, 0x13u, 0x0bu, 0x09u, 0x05u},
};
#else
static const struct {
    uint8_t map[113];
    uint8_t pnp[7];
} elite_hid = {
    .map = {
        0x06,0x01,0x00, 0x09,0x05, 0xa1,0x01, 0x85,0x01,
        0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35, 0x15,0x00, 0x26,0xff,0xff,
        0x95,0x04, 0x75,0x10, 0x81,0x02,
        0x05,0x02, 0x09,0xc5, 0x09,0xc4, 0x26,0xff,0x03, 0x95,0x02, 0x75,0x10, 0x81,0x02,
        0x05,0x01, 0x09,0x39, 0x15,0x01, 0x25,0x08, 0x95,0x01, 0x75,0x04, 0x81,0x42,
        0x95,0x01, 0x75,0x04, 0x81,0x03,
        0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01, 0x95,0x10, 0x75,0x01, 0x81,0x02,
        0x06,0x00,0xff, 0x09,0x01, 0x75,0x08, 0x95,0x17, 0x81,0x02,
        0x05,0x0f, 0x09,0x21, 0x85,0x03, 0x09,0x70, 0x75,0x08, 0x95,0x08, 0x91,0x02,
        0xa4,0xb4, 0xa4,0xb4, 0xa4,0xb4, 0xa4,0xb4,
        0xc0,
    },
    .pnp = {2u, 0x5eu, 0x04u, 0x05u, 0x0bu, 1u, 0u},
};
#endif

void elite_gatt_init(void) {
    const uint8_t *map, *pnp, *name;
    unsigned report_ref;
    if (ELITE_MODE_LATCH >= S2_BT_ELITE_LATCH) {
        map = elite_hid.map;
        pnp = elite_hid.pnp;
        name = elite_scan_rsp + 2;
        report_ref = 3u;
    } else {
        map = stock_hid_map;
        pnp = stock_hid_pnp;
        name = stock_hid_name;
        report_ref = 5u;
    }
#ifdef ELITE_SERIES
    if (report_ref == 3u) {
        elite_copy(elite_hidmap_ram, map, ELITE_MAP_LEN);
    } else {
        /* Stock map minus its End Collection, then 1-byte Physical Minimum = 0
         * items (no main item follows them), then End Collection. */
        elite_copy(elite_hidmap_ram, map, 112u);
#ifdef ELITE_MODERN
        elite_fill(elite_hidmap_ram + 112, 0x34u, ELITE_MAP_LEN - 113u);
#else
        elite_hidmap_ram[112] = 0x34u;
        for (unsigned i = 113u; i < ELITE_MAP_LEN - 1u; ++i) elite_hidmap_ram[i] = (i & 1u) ? 0xa4u : 0xb4u;
#endif
        elite_hidmap_ram[ELITE_MAP_LEN - 1u] = 0xc0u;
    }
#else
    elite_copy(elite_map_ram, map, sizeof(elite_map_ram));
#endif
    elite_copy(elite_pnp_ram, pnp, sizeof(elite_pnp_ram));
    elite_pnp_ram[0] = 2u; /* Fix stock 0x12 Vendor ID Source typo so BlueZ parses 2dc8:6012 */
    elite_copy(elite_name_ram, name, sizeof(elite_name_ram));
    ELITE_OUTPUT_REPORT_REF = report_ref;
}

int elite_notify_hook(uint16_t conn, uint16_t handle, const uint8_t *value, int len) {
    uint8_t report[ELITE_REPORT_SIZE];
    if (ELITE_MODE_LATCH >= S2_BT_ELITE_LATCH) {
        elite_pack_report(report, value);
        value = report;
        len = sizeof(report);
    }
    return stock_gatt_notify(conn, handle, value, len);
}

int elite_rumble_hook(void *p) {
    if (ELITE_MODE_LATCH < S2_BT_ELITE_LATCH) return stock_ble_rumble(p);
    uint8_t motors[2];
    if (elite_decode_rumble(p, motors)) stock_set_rumble(motors[0], motors[1], 0u);
    return 0;
}
