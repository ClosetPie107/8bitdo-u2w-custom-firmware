/* Host tests for the --xbox series and --xbox elite-modern builds of elite.c.
 *
 * cc -std=gnu99 -Wall -Wextra -Werror -DHOST_TEST -DELITE_SERIES \
 *     patches/u2w/elite.c patches/u2w/test_elite_xbox.c -o /tmp/test_elite_series
 * cc -std=gnu99 -Wall -Wextra -Werror -DHOST_TEST -DELITE_SERIES -DELITE_MODERN \
 *     patches/u2w/elite.c patches/u2w/test_elite_xbox.c -o /tmp/test_elite_modern
 */
#include <assert.h>
#include <stdint.h>
#include <string.h>

#ifndef ELITE_SERIES
#error "build with -DELITE_SERIES (and -DELITE_MODERN for elite-modern)"
#endif

#ifdef ELITE_MODERN
#define REPORT_SIZE 19u
#define MAP_LEN 219u
static const uint8_t expected_pnp[7] = {2u, 0x5eu, 0x04u, 0x22u, 0x0bu, 0x13u, 0x05u};
#else
#define REPORT_SIZE 16u
#define MAP_LEN 198u
static const uint8_t expected_pnp[7] = {2u, 0x5eu, 0x04u, 0x13u, 0x0bu, 0x09u, 0x05u};
#endif

void elite_pack_report(uint8_t out[REPORT_SIZE], const uint8_t stock[33]);
void elite_gatt_init(void);
int elite_notify_hook(uint16_t conn, uint16_t handle, const uint8_t *value, int len);

const uint8_t stock_hid_map[113] = {[0] = 0xff, [42] = 0xa5, [111] = 0x77, [112] = 0x5a};
const uint8_t stock_hid_pnp[7] = {0x12, 1, 2, 3, 4, 5, 6};
const uint8_t stock_hid_name[26] = "Stock name";

volatile uint8_t g_elite_test_mode_latch, g_elite_test_output_report_ref;
volatile uint32_t g_elite_test_raw_buttons;
uint8_t elite_map_ram[113], elite_pnp_ram[7], elite_name_ram[26];
uint8_t elite_hidmap_ram[MAP_LEN];

static int notify_len;
int stock_gatt_notify(uint16_t conn, uint16_t handle, const uint8_t *value, int len) {
    (void)conn; (void)handle; (void)value;
    notify_len = len;
    return 0;
}
int stock_ble_rumble(void *p) { (void)p; return 0; }
void stock_set_rumble(uint8_t left, uint8_t right, uint8_t duration) { (void)left; (void)right; (void)duration; }

/* Walk the short items: lengths must add up exactly, collections and
 * Push/Pop must balance, and the bits of each report are summed. */
struct map_info { unsigned in1_bits, out3_bits; int has_brake, has_accel; };

static struct map_info parse_map(const uint8_t *d, unsigned len) {
    struct map_info info = {0, 0, 0, 0};
    unsigned i = 0, page = 0, size = 0, count = 0, id = 0, depth = 0, push = 0;
    unsigned saved_page = 0, saved_size = 0, saved_count = 0, saved_id = 0;
    while (i < len) {
        uint8_t b = d[i];
        unsigned n = (b & 3u) == 3u ? 4u : (b & 3u), v = 0;
        assert(i + 1u + n <= len);
        for (unsigned k = 0; k < n; ++k) v |= (unsigned)d[i + 1u + k] << (8u * k);
        switch (b & 0xfcu) {
        case 0x04: page = v; break;
        case 0x74: size = v; break;
        case 0x94: count = v; break;
        case 0x84: id = v; break;
        case 0x08:
            if (page == 0x02u && v == 0xc5u) info.has_brake = 1;
            if (page == 0x02u && v == 0xc4u) info.has_accel = 1;
            break;
        case 0xa0: ++depth; break;
        case 0xc0: assert(depth > 0u); --depth; break;
        case 0xa4: ++push; saved_page = page; saved_size = size; saved_count = count; saved_id = id; break;
        case 0xb4:
            assert(push > 0u); --push;
            page = saved_page; size = saved_size; count = saved_count; id = saved_id;
            break;
        case 0x80: if (id == 1u) info.in1_bits += size * count; break;
        case 0x90: if (id == 3u) info.out3_bits += size * count; break;
        default: break;
        }
        i += 1u + n;
    }
    assert(i == len && depth == 0u && push == 0u);
    return info;
}

static void test_map(void) {
    g_elite_test_mode_latch = 5u;
    memset(elite_hidmap_ram, 0xee, sizeof(elite_hidmap_ram));
    elite_gatt_init();
    assert(g_elite_test_output_report_ref == 3u);
    assert(memcmp(elite_pnp_ram, expected_pnp, sizeof(expected_pnp)) == 0);
    assert(memcmp(elite_name_ram, "8BitDo Ultimate 2 Xbox", 22) == 0);
    struct map_info info = parse_map(elite_hidmap_ram, MAP_LEN);
    assert(info.in1_bits == REPORT_SIZE * 8u);
    assert(info.out3_bits == 64u);
    /* Windows xinputhid uses its sparse button table only with a Brake usage. */
    assert(info.has_brake && info.has_accel);

    /* Stock mode keeps its 113-byte map, padded to the patched ATT length. */
    g_elite_test_mode_latch = 0u;
    memset(elite_hidmap_ram, 0xee, sizeof(elite_hidmap_ram));
    elite_gatt_init();
    assert(g_elite_test_output_report_ref == 5u);
    assert(memcmp(elite_hidmap_ram, stock_hid_map, 112u) == 0);
    assert(elite_hidmap_ram[MAP_LEN - 1u] == 0xc0u);
    for (unsigned i = 112u; i < MAP_LEN - 1u; ++i) {
        uint8_t b = elite_hidmap_ram[i];
        assert(b == 0x34u || b == 0xa4u || b == 0xb4u);
    }
    assert(elite_pnp_ram[0] == 2u && elite_pnp_ram[1] == 1u);
}

static void test_report(void) {
    uint8_t stock[33] = {
        7, 0x00, 0x80, 0xff, 0x12, 0x40, 0xff, 0xff, 0xff, 3,
    };
    uint8_t report[REPORT_SIZE];

    memset(report, 0xaa, sizeof(report));
    g_elite_test_raw_buttons = 0u;
    elite_pack_report(report, stock);
    const uint8_t head[15] = {0, 0, 0x80, 0x80, 0xff, 0xff, 0x12, 0x12, 0xff, 3, 1, 1, 8, 0xdb, 0x7c};
    assert(memcmp(report, head, sizeof(head)) == 0);

#ifdef ELITE_MODERN
    assert(report[15] == 0u && report[16] == 0u && report[17] == 0u);
    /* P1 = R4 (stock[9] bit1), P2 = PR (stock[7] bit2), P3 = L4 (stock[9] bit0), P4 = PL (stock[7] bit5). */
    for (unsigned m = 0; m < 16u; ++m) {
        stock[7] = (uint8_t)(((m & 2u) ? 4u : 0u) | ((m & 8u) ? 32u : 0u));
        stock[9] = (uint8_t)(((m & 1u) ? 2u : 0u) | ((m & 4u) ? 1u : 0u));
        elite_pack_report(report, stock);
        assert(report[18] == m);
        assert((report[13] & 0x24u) == 0u);
    }
    g_elite_test_raw_buttons = 1u << 27;
    elite_pack_report(report, stock);
    assert(report[15] == 0u); /* no Share field on the Elite */
#else
    assert(report[15] == 0u);
    g_elite_test_raw_buttons = 1u << 27; /* Square (Map) */
    elite_pack_report(report, stock);
    assert(report[15] == 1u);
    g_elite_test_raw_buttons = ~(1u << 27);
    elite_pack_report(report, stock);
    assert(report[15] == 0u);
#endif
}

static void test_notify(void) {
    const uint8_t stock[33] = {0};
    g_elite_test_mode_latch = 5u;
    notify_len = 0;
    elite_notify_hook(0, 0, stock, 33);
    assert(notify_len == (int)REPORT_SIZE);
    g_elite_test_mode_latch = 0u;
    elite_notify_hook(0, 0, stock, 33);
    assert(notify_len == 33);
}

int main(void) {
    test_map();
    test_report();
    test_notify();
    return 0;
}
