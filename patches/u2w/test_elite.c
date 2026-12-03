/* cc -DHOST_TEST patches/u2w/elite.c patches/u2w/test_elite.c -o /tmp/test_elite */
#include <assert.h>
#include <stdint.h>
#include <string.h>

void elite_pack_report(uint8_t out[38], const uint8_t stock[33]);
unsigned elite_test_motor_scale(uint8_t strength, uint8_t loop_count);
int elite_decode_rumble(const uint8_t *p, uint8_t motors[2]);
void elite_gatt_init(void);
int elite_notify_hook(uint16_t conn, uint16_t handle, const uint8_t *value, int len);
int elite_rumble_hook(void *p);

static void test_examples(void) {
    uint8_t stock[33] = {
        7, 0x00, 0x80, 0xff, 0x12, 0x40, 0xff, 0xff, 0xff, 3, 0, 0, 0, 0,
        0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0, 0x21, 0x43, 0x65, 0x87,
    };
    const uint8_t expected[38] = {
        0, 0, 0x80, 0x80, 0xff, 0xff, 0x12, 0x12, 0xff, 3, 1, 1,
        8, 0xdb, 0x7c, 0, 0x0f, 0, 0, 0, 0, 0,
        0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0, 0x21, 0x43, 0x65, 0x87,
        0, 0, 0, 0,
    };
    uint8_t report[38];
    memset(report, 0xff, sizeof(report));
    elite_pack_report(report, stock);
    assert(memcmp(report, expected, sizeof(report)) == 0);

    stock[0] = 15;
    stock[7] = 0;
    stock[9] = 2;
    elite_pack_report(report, stock);
    assert(report[12] == 0 && report[16] == 1); /* R4 */
    stock[9] = 1;
    elite_pack_report(report, stock);
    assert(report[16] == 4); /* L4 */
    stock[9] = 0;
    stock[7] = 4;
    elite_pack_report(report, stock);
    assert(report[16] == 2); /* PR */
    stock[7] = 32;
    elite_pack_report(report, stock);
    assert(report[16] == 8); /* PL */

    uint8_t packet[17] = { [2] = 11, [9] = 15, 25, 9, 0, 100, 10, 0, 0 };
    uint8_t motors[2];
    assert(elite_decode_rumble(packet, motors));
    assert(motors[0] == 128 && motors[1] == 255);
    packet[16] = 0xeb;
    packet[13] = 255;
    assert(elite_decode_rumble(packet, motors));
    assert(motors[0] == 64 && motors[1] == 255);
    packet[2] = 7;
    assert(!elite_decode_rumble(packet, motors));
}

/* Reference implementation from the released patch at e3df328. */
#define REPORT_SIZE 38u

static void ref_pack_report(uint8_t out[38], const uint8_t stock[33]) {
    for (unsigned i = 0; i < 4u; ++i) {
        out[i * 2u] = out[i * 2u + 1u] = stock[i + 1u];
    }
    for (unsigned i = 0; i < 2u; ++i) {
        uint8_t trigger = stock[6u - i];
        out[8u + i * 2u] = (uint8_t)((trigger << 2) | (trigger >> 6));
        out[9u + i * 2u] = trigger >> 6;
    }
    out[12] = stock[0] < 8u ? stock[0] + 1u : 0u;
    out[13] = stock[7] & 0xdbu;
    out[14] = stock[8] & 0x7cu;
    for (unsigned i = 15u; i < REPORT_SIZE; ++i) out[i] = 0u;
    /* P1 = R4, P2 = PR, P3 = L4, P4 = PL. Profile byte stays zero. */
    out[16] = ((stock[9] & 2u) >> 1) | ((stock[7] & 4u) >> 1)
            | ((stock[9] & 1u) << 2) | ((stock[7] & 32u) >> 2);
    for (unsigned i = 0; i < 12u; ++i) out[22u + i] = stock[14u + i];
}

static uint8_t ref_motor_scale(uint8_t strength, uint8_t loop_count) {
    if (strength > 100u) strength = 100u;
    if (loop_count) {
        unsigned amplitude = ((uint32_t)strength * 164u) >> 6;
        return amplitude > 255u ? 255u : (uint8_t)amplitude;
    }

    /* Apple sends 100 * intensity^2. Recover the nearest 8-bit amplitude. */
    uint32_t scaled_square = (uint32_t)strength * 2601u;
    unsigned root = 0u;
    for (unsigned bit = 128u; bit; bit >>= 1) {
        unsigned candidate = root | bit;
        if (candidate * candidate <= scaled_square / 4u) root = candidate;
    }
    unsigned midpoint = 2u * root + 1u;
    return (uint8_t)(root + (scaled_square >= midpoint * midpoint));
}

static int ref_decode_rumble(const uint8_t *p, uint8_t motors[2]) {
    /* The stock ATT callback receives a packet with its value at byte 9. */
    if (p[2] != 11u || p[3] != 0u) return 0;
    uint8_t left = p[10] > p[12] ? p[10] : p[12];
    uint8_t right = p[11] > p[13] ? p[11] : p[13];
    motors[0] = ref_motor_scale(left, p[16]);
    motors[1] = ref_motor_scale(right, p[16]);
    return 1;
}

/* Synthetic stock inputs let both implementations run without a stock image. */
const uint8_t stock_hid_map[113] = {[0] = 0xff, [42] = 0xa5, [112] = 0x5a};
const uint8_t stock_hid_pnp[7] = {0x12, 1, 2, 3, 4, 5, 6};
const uint8_t stock_hid_name[26] = "Stock name";

volatile uint8_t g_elite_test_mode_latch, g_elite_test_output_report_ref;
volatile uint32_t g_elite_test_raw_buttons;
uint8_t elite_map_ram[113], elite_pnp_ram[7], elite_name_ram[26];
static uint8_t ref_map_ram[113], ref_pnp_ram[7], ref_name_ram[26];
static uint8_t ref_output_report_ref;

static const uint8_t ref_scan_rsp[28] = "\x19\x09" "Xbox Wireless Controller";

/* Keep the stock ATT map length. A 16-bit Usage Page and four balanced
 * Push/Pop pairs bring the Elite map to 113 bytes with explicit Logical Min
 * on sticks (0), hat switch (1..8, 0=null), and buttons (0..1), and 10-bit
 * trigger max (0..1023) so Linux hid-generic decodes them accurately.
 */
static const uint8_t ref_hid_map[113] = {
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
};
static const uint8_t ref_hid_pnp[] = {2u, 0x5eu, 0x04u, 0x05u, 0x0bu, 1u, 0u};

static void ref_gatt_init(void) {
    uint8_t elite = g_elite_test_mode_latch >= 5u;
    const uint8_t *map = elite ? ref_hid_map : stock_hid_map;
    const uint8_t *pnp = elite ? ref_hid_pnp : stock_hid_pnp;
    const uint8_t *name = elite ? ref_scan_rsp + 2 : stock_hid_name;
    for (unsigned i = 0; i < sizeof(ref_map_ram); ++i) ref_map_ram[i] = map[i];
    for (unsigned i = 0; i < sizeof(ref_pnp_ram); ++i) ref_pnp_ram[i] = pnp[i];
    ref_pnp_ram[0] = 2u; /* Fix stock 0x12 Vendor ID Source typo so BlueZ parses 2dc8:6012 */
    for (unsigned i = 0; i < sizeof(ref_name_ram); ++i) ref_name_ram[i] = name[i];
    /* First byte of the initialized stock HID Output Report Reference. */
    ref_output_report_ref = elite ? 3u : 5u;
}

/* xorshift32 with a fixed, nonzero seed for reproducible coverage. */
static uint8_t random_byte(void) {
    static uint32_t state = 0x831fc79du;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state >> 24;
}

static void check_report(const uint8_t stock[33]) {
    uint8_t expected[REPORT_SIZE], actual[REPORT_SIZE];
    memset(expected, 0x5a, sizeof(expected));
    memset(actual, 0xa5, sizeof(actual));
    ref_pack_report(expected, stock);
    elite_pack_report(actual, stock);
    assert(memcmp(actual, expected, sizeof(actual)) == 0);
}

static void test_report_differential(void) {
    uint8_t stock[33];
    for (unsigned trial = 0; trial < 1000000u; ++trial) {
        for (unsigned i = 0; i < sizeof(stock); ++i) stock[i] = random_byte();
        check_report(stock);
    }
    for (unsigned value = 0; value < 256u; ++value) {
        memset(stock, value, sizeof(stock));
        check_report(stock);
    }
    memset(stock, 0, sizeof(stock));
    for (unsigned i = 0; i < sizeof(stock); ++i) {
        for (unsigned value = 0; value < 256u; ++value) {
            stock[i] = value;
            check_report(stock);
        }
        stock[i] = 0;
    }
}

static void test_motor_scale_differential(void) {
    for (unsigned strength = 0; strength < 256u; ++strength) {
        for (unsigned loops = 0; loops < 256u; ++loops) {
            assert(elite_test_motor_scale(strength, loops) == ref_motor_scale(strength, loops));
        }
    }
}

static void check_rumble(const uint8_t packet[17]) {
    uint8_t expected[2] = {0xa5, 0x5a}, actual[2] = {0xa5, 0x5a};
    int accepted = ref_decode_rumble(packet, expected);
    assert(elite_decode_rumble(packet, actual) == accepted);
    assert(memcmp(actual, expected, sizeof(actual)) == 0);
}

static void test_rumble_differential(void) {
    uint8_t packet[17];
    for (unsigned trial = 0; trial < 1000000u; ++trial) {
        for (unsigned i = 0; i < sizeof(packet); ++i) packet[i] = random_byte();
        packet[2] = 11;
        packet[3] = 0;
        /* Exercise both scaling paths. */
        packet[16] = trial & 1u ? packet[16] : 0;
        check_rumble(packet);
    }
    for (unsigned len_lo = 0; len_lo < 256u; ++len_lo) {
        for (unsigned len_hi = 0; len_hi < 256u; ++len_hi) {
            packet[2] = len_lo;
            packet[3] = len_hi;
            check_rumble(packet);
        }
    }
}

static void test_gatt_differential(void) {
    for (unsigned latch = 0; latch < 256u; ++latch) {
        g_elite_test_mode_latch = latch;
        g_elite_test_output_report_ref = 0xa5;
        memset(elite_map_ram, 0xa5, sizeof(elite_map_ram));
        memset(elite_pnp_ram, 0xa5, sizeof(elite_pnp_ram));
        memset(elite_name_ram, 0xa5, sizeof(elite_name_ram));
        ref_gatt_init();
        elite_gatt_init();
        assert(memcmp(elite_map_ram, ref_map_ram, sizeof(elite_map_ram)) == 0);
        assert(memcmp(elite_pnp_ram, ref_pnp_ram, sizeof(elite_pnp_ram)) == 0);
        assert(memcmp(elite_name_ram, ref_name_ram, sizeof(elite_name_ram)) == 0);
        assert(g_elite_test_output_report_ref == ref_output_report_ref);
    }
}

static int notify_calls, stock_rumble_calls, set_rumble_calls;
static const uint8_t *expected_notify_data;
static int expected_notify_len;
static const void *expected_rumble_packet;
static uint8_t expected_motors[2];

int stock_gatt_notify(uint16_t conn, uint16_t handle, const uint8_t *value, int len) {
    ++notify_calls;
    assert(conn == 0x1234 && handle == 0xabcd);
    assert(len == expected_notify_len);
    assert(memcmp(value, expected_notify_data, len) == 0);
    if (g_elite_test_mode_latch < 5u) assert(value == expected_notify_data);
    return 37;
}

int stock_ble_rumble(void *p) {
    ++stock_rumble_calls;
    assert(p == expected_rumble_packet);
    return 19;
}

void stock_set_rumble(uint8_t left, uint8_t right, uint8_t duration) {
    ++set_rumble_calls;
    assert(left == expected_motors[0] && right == expected_motors[1] && duration == 0);
}

static void test_hooks(void) {
    uint8_t stock[33];
    for (unsigned i = 0; i < sizeof(stock); ++i) stock[i] = random_byte();
    uint8_t report[REPORT_SIZE];
    ref_pack_report(report, stock);
    uint8_t packet[17] = {[2] = 11, [10] = 77, [13] = 22};
    assert(ref_decode_rumble(packet, expected_motors));
    expected_rumble_packet = packet;

    g_elite_test_mode_latch = 4;
    expected_notify_data = stock;
    expected_notify_len = sizeof(stock);
    assert(elite_notify_hook(0x1234, 0xabcd, stock, sizeof(stock)) == 37);
    assert(notify_calls == 1);
    assert(elite_rumble_hook(packet) == 19);
    assert(stock_rumble_calls == 1 && set_rumble_calls == 0);

    g_elite_test_mode_latch = 5;
    expected_notify_data = report;
    expected_notify_len = sizeof(report);
    assert(elite_notify_hook(0x1234, 0xabcd, stock, sizeof(stock)) == 37);
    assert(notify_calls == 2);
    assert(elite_rumble_hook(packet) == 0);
    assert(stock_rumble_calls == 1 && set_rumble_calls == 1);
    packet[3] = 1;
    assert(elite_rumble_hook(packet) == 0);
    assert(stock_rumble_calls == 1 && set_rumble_calls == 1);
}

int main(void) {
    test_examples();
    test_report_differential();
    test_motor_scale_differential();
    test_rumble_differential();
    test_gatt_differential();
    test_hooks();
    return 0;
}
