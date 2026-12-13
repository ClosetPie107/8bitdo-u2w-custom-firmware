/* Xbox Bluetooth Classic personality (Elite Series 2 045e:0b05, or
 * Xbox One S 045e:02fd when compiled with -DXBOX_ONE_S) for the
 * 8BitDo Ultimate 2 Bluetooth controller (type 97), stock application v2.01.
 *
 * The stock image already carries a dormant mode 3 ("XINPUT_M"): its own BD_ADDR
 * derivation, an Xbox One S SDP record, an input builder, a Guide report and a
 * rumble handler. It is never selected. This patch:
 *   - selects mode 3 instead of mode 0 in the Bluetooth slider position while
 *     the Elite flag is set (hooks.S, inside the stock selector 0x0101f230);
 *   - remembers the last-used Bluetooth mode (Switch vs. Xbox) in the unused
 *     trailing 2 bytes (+0x9e..+0x9f, RAM 0x000250f6, flash 0x0107d09e) of the
 *     stock 160-byte user-settings struct at 0x0107d000. On mode switch, we
 *     update that RAM tag and set stock's own dirty flag (0x00020218 = 1) so
 *     the stock mode-change path (0x01023ce0 -> 0x01030f70) flushes 0x0107d000
 *     using its own tested erase/write routine before rebooting;
 *   - Home + X held at power-on (first 1.5 s) selects Xbox and persists it;
 *     Home + Y held at power-on (first 1.5 s) selects Switch and persists it;
 *     plain Home boots the remembered Bluetooth mode (Switch on first boot);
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

/* Persistent BT mode storage: reuse stock's 160-byte user-settings struct
 * (RAM 0x00025058..0x000250f7, persisted at flash 0x0107d000..0x0107d09f).
 * Bytes +0x00..+0x0d hold flags/count/per-mode profile slots; +0x0e..+0x9d
 * hold 6 x 24-byte entries (144 B); +0x9e..+0x9f (RAM 0x000250f6, flash
 * 0x0107d09e) are unused trailing padding inside both the 162-byte boot read
 * (0x01024ba8) and the 160-byte stock flush (0x01030fd2). We never call any
 * custom flash erase/write on new sectors: setting SETTINGS_DIRTY = 1 lets
 * stock's own 0x01030f70 flush 0x0107d000 at 0x01023ce0 right before reboot,
 * and subsequent stock settings saves automatically preserve these 2 bytes. */
#define STOCK_GPIO_IN      ((int (*)(int, uint32_t))0x0101e249)
#define STOCK_FLASH_READ   ((int (*)(uint32_t, void *, uint32_t))0x01032a41)
#define SLIDER_AT_BT()     (!STOCK_GPIO_IN(2, 0x200))

#define BT_MODE_FLASH_WORD 0x0107d09cu                   /* upper 16 bits = 0x0107d09e */
#define BT_MODE_TAG_RAM    (*(volatile uint16_t *)0x000250f6u)
#define SETTINGS_DIRTY     (*(volatile uint8_t  *)0x00020218u)
#define BT_MODE_XBOX_TAG   0xE258u                       /* "X" -> Xbox */
#define BT_MODE_SW_TAG     0xE253u                       /* "S" -> Switch */

#define CHORD_STATE (*(volatile uint32_t *)0x00029404u)  /* 0 idle, 1 open, 2 done */
#define CHORD_T0    (*(volatile uint32_t *)0x00029408u)
#define PENDING     (*(volatile uint32_t *)0x00029410u)  /* survives soft reboot */
#define PEND_MAGIC  0x50453245u                          /* "E2EP" -> Xbox */
#define PEND_SW     0x50533245u                          /* "E2SP" -> Switch */
#define NOW_TICKS   (*(volatile uint32_t *)0x00020200u)  /* stock tick (0x0101faa0) */
#define STOCK_MS_TO_TICKS ((uint32_t (*)(uint32_t))0x010301e1)
#define CHORD_WINDOW_MS 1500u
#define STOCK_REBOOT_MODE ((void (*)(int))0x0101c069)

static int read_saved_xbox(void) {
    uint32_t primask, word = 0;
    __asm__ volatile("mrs %0, PRIMASK" : "=r"(primask));
    STOCK_FLASH_READ(BT_MODE_FLASH_WORD, &word, 4u);
    __asm__ volatile("msr PRIMASK, %0" :: "r"(primask) : "memory");
    return (word >> 16) == BT_MODE_XBOX_TAG;
}

/* Preserves Xbox mode across stock soft-reboots that should stay in the
 * current mode (6 s reconnect retries in 0x01028b78 and Pair button in
 * 0x0101c39c). */
void elite_keep_reboot(int mode) {
    if (ELITE_FLAG == ELITE_MAGIC)
        PENDING = PEND_MAGIC;
    STOCK_REBOOT_MODE(mode);
}

/* Replaces STOCK_SELECT(0) in the boot init (0x0102a5cc). Restores the last
 * saved Bluetooth mode from 0x0107d09e (or the pending soft-reboot token). */
int elite_boot_select(int n) {
    uint32_t pend = PENDING;
    PENDING = 0;
    ELITE_FLAG = 0;
    CHORD_STATE = 0;
    if (SLIDER_AT_BT()) {
        if (pend == PEND_MAGIC || (pend != PEND_SW && read_saved_xbox()))
            ELITE_FLAG = ELITE_MAGIC;
    }
    return STOCK_SELECT(n);
}

/* Replaces STOCK_SELECT(10) in the main loop (0x01023cb8). During the first
 * 1.5 s after start-up with the slider at Bluetooth:
 *   - X held (without Y): switch to Xbox and persist in 0x0107d09e;
 *   - Y held (without X): switch to Switch and persist in 0x0107d09e.
 * Checking X/Y without requiring Home to still be held avoids missing the
 * chord when Home is released before the 100 ms loop starts. */
int elite_tick_select(int n) {
    uint32_t st = CHORD_STATE;
    if (st == 0) {
        CHORD_T0 = NOW_TICKS;
        CHORD_STATE = st = 1;
    }
    if (st == 1) {
        uint32_t xy = BUTTONS & (B_X | B_Y);
        if (SLIDER_AT_BT() && (xy == B_X || xy == B_Y)) {
            if (xy == B_X && ELITE_FLAG != ELITE_MAGIC) {
                BT_MODE_TAG_RAM = BT_MODE_XBOX_TAG;
                SETTINGS_DIRTY = 1u;
                PENDING = PEND_MAGIC;
                ELITE_FLAG = ELITE_MAGIC;
            } else if (xy == B_Y && ELITE_FLAG == ELITE_MAGIC) {
                BT_MODE_TAG_RAM = BT_MODE_SW_TAG;
                SETTINGS_DIRTY = 1u;
                PENDING = PEND_SW;
                ELITE_FLAG = 0u;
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
