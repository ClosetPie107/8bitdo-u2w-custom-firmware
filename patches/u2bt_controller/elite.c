/* Xbox Bluetooth Classic personality (Elite Series 2 045e:0b05, or
 * Xbox One S 045e:02fd when compiled with -DXBOX_ONE_S) for the
 * 8BitDo Ultimate 2 Bluetooth controller (type 97), stock application v2.01.
 *
 * The stock image already carries a dormant mode 3 ("XINPUT_M"): its own BD_ADDR
 * derivation, an Xbox One S SDP record, an input builder, a Guide report and a
 * rumble handler. It is never selected. This patch:
 *   - selects mode 3 instead of mode 0 in the Bluetooth slider position while
 *     the Elite flag is set (hooks.S, inside the stock selector 0x0101f230);
 *   - Home + X held at power-on (read in the first 1.5 s of the main loop)
 *     requests Xbox mode; the stock mode-change path reboots into it, carried
 *     by a one-shot RAM token. Any other power-on = Switch. No flash writes;
 *   - replaces the mode-3 input builder with either the 39-byte Elite Series 2
 *     layout (default: paddles at byte 17/18) or the 17-byte Xbox One S layout
 *     (-DXBOX_ONE_S: 16 data bytes, no paddles).
 * The SDP record, PnP ID and Bluetooth name are patched by the build script.
 */
#include <stdint.h>

/* Stock v2.01 functions (Thumb addresses, bit 0 set). */
#define STOCK_SELECT      ((int (*)(int))0x0101f231)       /* slider -> mode, debounced */
#define STOCK_POSITIONAL  ((int (*)(void))0x0102654d)      /* A/B X/Y swap flag */
#define STOCK_CFG_WORD    ((uint32_t (*)(void))0x0101fab9) /* bit 14: digital triggers */

/* Stock RAM. */
#define BUTTONS   (*(volatile uint32_t *)0x0002016cu)
#define LAST_BTNS (*(volatile uint32_t *)0x00020268u)       /* guide-change tracking */

/* Patch RAM above the stock ZI end (0x29344), far below the stack top 0x2ff00.
 * Not initialized by the C runtime; elite_boot_select sets it on every boot. */
#define ELITE_FLAG  (*(volatile uint32_t *)0x00029400u)
#define ELITE_MAGIC 0xE117E002u

/* Stock button word bits (from the D-Input report-3 builder 0x01022bb4). */
#define B_PLUS   (1u << 0)
#define B_L3     (1u << 1)
#define B_R3     (1u << 2)
#define B_MINUS  (1u << 3)
#define B_X      (1u << 4)
#define B_Y      (1u << 5)
#define B_DPAD   (0xfu << 6)
#define B_L      (1u << 10)
#define B_R      (1u << 11)
#define B_B      (1u << 12)
#define B_A      (1u << 13)
#define B_ZL     (1u << 14)
#define B_ZR     (1u << 15)
#define B_HOME   (1u << 17)
#define B_L4     (1u << 21)
#define B_PL     (1u << 25)   /* verified on hardware 2026-11-29 */
#define B_PR     (1u << 26)
#define B_R4     (1u << 30)

/* No flash writes: on this chip the stock erase/write helpers used on a new
 * sector (0x0103c000) erased scattered rows of the application instead
 * (see FINDINGS.md). The chord only sets RAM state and lets the stock
 * mode-change path reboot; the next boot consumes a one-shot RAM token. */
#define STOCK_GPIO_IN   ((int (*)(int, uint32_t))0x0101e249)
#define SLIDER_AT_BT()  (!STOCK_GPIO_IN(2, 0x200))

#define CHORD_STATE (*(volatile uint32_t *)0x00029404u)  /* 0 idle, 1 open, 2 done */
#define CHORD_T0    (*(volatile uint32_t *)0x00029408u)
#define PENDING     (*(volatile uint32_t *)0x00029410u)  /* survives the soft reboot? */
#define PEND_MAGIC  0x50453245u                          /* "E2EP" */
#define NOW_TICKS   (*(volatile uint32_t *)0x00020200u)  /* stock tick (0x0101faa0) */
#define STOCK_MS_TO_TICKS ((uint32_t (*)(uint32_t))0x010301e1)
#define CHORD_WINDOW_MS 1500u
#define STOCK_REBOOT_MODE ((void (*)(int))0x0101c069)

/* Preserves Elite mode across stock soft-reboots that should stay in the
 * current mode (6 s reconnect retries in 0x01028b78 and Pair button in
 * 0x0101c39c). Sleep/power-off does not go through here, so normal power-on
 * still starts in Switch mode. */
void elite_keep_reboot(int mode) {
    if (ELITE_FLAG == ELITE_MAGIC)
        PENDING = PEND_MAGIC;
    STOCK_REBOOT_MODE(mode);
}

/* Replaces STOCK_SELECT(0) in the boot init (0x0102a5cc). Elite only when
 * the previous run requested it (one-shot token); otherwise Switch. */
int elite_boot_select(int n) {
    uint32_t pend = PENDING;
    PENDING = 0;
    ELITE_FLAG = 0;
    CHORD_STATE = 0;
    if (pend == PEND_MAGIC && SLIDER_AT_BT())
        ELITE_FLAG = ELITE_MAGIC;
    return STOCK_SELECT(n);
}

/* Replaces STOCK_SELECT(10) in the main loop (0x01023cb8). During the first
 * 1.5 s after start-up, X held (without Y) with the slider at Bluetooth
 * requests Elite: the flag makes the stock selector report mode 3 and the
 * stock change path reboots; the token carries the request across that reboot.
 * Checking X without requiring Home to still be held avoids missing the chord
 * when Home is released before the 100 ms loop starts. */
int elite_tick_select(int n) {
    uint32_t st = CHORD_STATE;
    if (st == 0) {
        CHORD_T0 = NOW_TICKS;
        CHORD_STATE = st = 1;
    }
    if (st == 1) {
        if ((BUTTONS & (B_X | B_Y)) == B_X && SLIDER_AT_BT()) {
            if (ELITE_FLAG != ELITE_MAGIC) {
                PENDING = PEND_MAGIC;
                ELITE_FLAG = ELITE_MAGIC;
            }
            CHORD_STATE = 2;
        } else if (NOW_TICKS - CHORD_T0 > STOCK_MS_TO_TICKS(CHORD_WINDOW_MS)) {
            CHORD_STATE = 2;
        }
    }
    return STOCK_SELECT(n);
}

static uint8_t axis_hi(uint8_t v, uint8_t *lo) {
    /* Same 8 -> 16 bit expansion as the stock mode-3 builder. */
    if (v == 0x7f || v == 0x80) { *lo = 0x00; return 0x80; }
    *lo = v ? 0xff : 0x00;
    return v;
}

static uint16_t trig10(uint8_t v) {
    uint32_t t = (uint32_t)v << 2;
    if (t) t += 15u;
    return t > 1023u ? 1023u : (uint16_t)t;
}

#ifdef XBOX_ONE_S
#define XBOX_REPORT_DATA_LEN 16u
#else
#define XBOX_REPORT_DATA_LEN 38u
#endif

/* Replaces the stock mode-3 builder 0x01022d94 (same arguments). out[0..1]
 * holds the HIDP header a1 01; the report data starts at out[2] (SDL data[1]).
 * Returns nonzero when the Home state changed (the caller then sends report 2). */
int elite_build(uint32_t b, uint32_t sticks, uint32_t trig, uint8_t *out) {
    uint8_t *d = out + 1;                 /* d[i] == SDL data[i] */
    for (unsigned i = 1; i <= XBOX_REPORT_DATA_LEN; ++i) d[i] = 0;

    for (unsigned i = 0; i < 4u; ++i)
        d[2 + 2 * i] = axis_hi((uint8_t)(sticks >> (8 * i)), &d[1 + 2 * i]);

    uint16_t lt = trig10((uint8_t)(trig >> 8)), rt = trig10((uint8_t)trig);
    if (STOCK_CFG_WORD() & (1u << 14)) {
        lt = (b & B_ZL) ? 1023u : 0u;
        rt = (b & B_ZR) ? 1023u : 0u;
    }
    d[9] = (uint8_t)lt;  d[10] = (uint8_t)(lt >> 8);
    d[11] = (uint8_t)rt; d[12] = (uint8_t)(rt >> 8);

    static const uint8_t hat[16] = {
        /* index = (b >> 6) & 0xf: bit 0 right, 1 left, 2 down, 3 up.
         * Values as in the stock mode-3 builder: 1 = up ... 8 = up-left. */
        0, 3, 7, 0, 5, 4, 6, 0, 1, 2, 8, 0, 0, 0, 0, 0,
    };
    d[13] = hat[(b & B_DPAD) >> 6];

    uint8_t x = 0;
    if (STOCK_POSITIONAL()) {             /* stock: label mapping */
        if (b & B_A) x |= 0x01;
        if (b & B_B) x |= 0x02;
        if (b & B_X) x |= 0x08;
        if (b & B_Y) x |= 0x10;
    } else {                              /* stock default: positional */
        if (b & B_B) x |= 0x01;
        if (b & B_A) x |= 0x02;
        if (b & B_Y) x |= 0x08;
        if (b & B_X) x |= 0x10;
    }
    if (b & B_L) x |= 0x40;
    if (b & B_R) x |= 0x80;
    d[14] = x;

    x = 0;
    if (b & B_MINUS) x |= 0x04;
    if (b & B_PLUS)  x |= 0x08;
    if (b & B_HOME)  x |= 0x10;
    if (b & B_L3)    x |= 0x20;
    if (b & B_R3)    x |= 0x40;
    d[15] = x;

#ifdef XBOX_ONE_S
    /* SDL/Steam reads View/Select from byte 16 bit 0 (AC Back) on 045e:02fd,
     * while Windows xinputhid and hid-microsoft use Button 11 (d[15] & 0x04). */
    if (b & B_MINUS) d[16] = 0x01;
#else
    /* Paddles, P1 = R4, P2 = PR, P3 = L4, P4 = PL (same as the U2W Elite mode).
     * d[19] (Consumer Order Movie = profile) stays 0, so hosts report the
     * paddles unmapped. */
    x = 0;
    if (b & B_R4) x |= 0x01;
    if (b & B_PR) x |= 0x02;
    if (b & B_L4) x |= 0x04;
    if (b & B_PL) x |= 0x08;
    d[17] = x;   /* Consumer Assign Selection (SDL, xpadneo) */
    d[18] = x;   /* the same bits as Buttons 21-24 (Linux hid-generic, Android) */
#endif

    int guide_changed = (b & B_HOME) != (LAST_BTNS & B_HOME);
    LAST_BTNS = b;
    return guide_changed;
}

/* Bluetooth name for mode 3 (stock returns the shared pointer at 0x205ac). */
const char elite_bt_name[] = "Xbox Wireless Controller";
const char *elite_name(void) { return elite_bt_name; }
