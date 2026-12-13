/* Xbox Bluetooth Classic personality (Xbox One S 045e:02fd when compiled with
 * -DXBOX_ONE_S, or Elite Series 2 045e:0b05) + 4 universal Bluetooth device
 * slots for the 8BitDo Ultimate 2 Bluetooth controller (type 97, stock v2.01).
 *
 * The stock image already carries a dormant mode 3 ("XINPUT_M"): its own
 * BD_ADDR derivation, an Xbox One S SDP record, an input builder, a Guide
 * report and a rumble handler. It is never selected. This patch:
 *   - provides 4 universal Bluetooth slots bound to the D-pad directions:
 *       logical slot 0 = Up    -> flash slot 1 (default: Switch)
 *       logical slot 1 = Down  -> flash slot 2 (default: Xbox)
 *       logical slot 2 = Left  -> flash slot 3 (default: Xbox, preserves stock mode-3 slot/MAC)
 *       logical slot 3 = Right -> flash slot 0 (default: Switch, preserves Switch/Switch 2 wake)
 *   - persists the active slot, each slot's mode (Switch vs. Xbox), and the
 *     other mode's last-used slot in the unused trailing 2 bytes (+0x9e..+0x9f,
 *     RAM 0x000250f6, flash 0x0107d09e) of the stock 160-byte user-settings
 *     struct at 0x0107d000, flushed by stock's own 0x01030f70 before reboot;
 *   - gives every (slot, mode) pair a distinct local BD_ADDR (keeping Right/Switch
 *     and Left/Xbox identical to their prior BD_ADDRs), isolates each slot's
 *     28-byte pairing record in 0x0107e000, and gates Switch 2 BLE wake
 *     (0x0107e0e8) strictly to flash slot 0 (Right) so pairing PCs on other
 *     Switch slots never clobbers or falsely triggers Switch 2 wake;
 *   - selects mode 3 instead of mode 0 in the Bluetooth slider position while
 *     the active slot is Xbox (hooks.S, inside the stock selector 0x0101f230);
 *   - replaces the mode-3 input builder with either the 17-byte Xbox One S
 *     layout (-DXBOX_ONE_S: 16 data bytes, no paddles) or the 39-byte Elite
 *     Series 2 layout (default: paddles at bytes 17/18).
 * The SDP record, PnP ID and Bluetooth name are patched by the build script.
 */
#include <stdint.h>

/* Stock button word bits (from the D-Input report-3 builder 0x01022bb4). */
#define B_PLUS   (1u << 0)
#define B_L3     (1u << 1)
#define B_R3     (1u << 2)
#define B_MINUS  (1u << 3)
#define B_X      (1u << 4)
#define B_Y      (1u << 5)
#define B_RIGHT  (1u << 6)
#define B_LEFT   (1u << 7)
#define B_DOWN   (1u << 8)
#define B_UP     (1u << 9)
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

/* 4-slot state encoding stored in 16 bits at flash 0x0107d09e (RAM 0x000250f6):
 *   [15:8] magic      = 0xE5 (v2 4-slot tag)
 *   [7:4]  slot_modes = bit i is 1 for Xbox, 0 for Switch (i = 0:Up, 1:Down, 2:Left, 3:Right)
 *   [3:2]  active     = active logical slot (0..3)
 *   [1:0]  other      = last-used logical slot of the opposite mode (0..3)
 *
 * Factory default: Up=Switch(0), Down=Xbox(1), Left=Xbox(1), Right=Switch(0)
 *   -> slot_modes = 0b0110 (0x6), active = 3 (Right), other = 2 (Left). */
#define BT_STATE_MAGIC_MASK  0xFF00u
#define BT_STATE_MAGIC       0xE500u
#define BT_LEGACY_XBOX_TAG   0xE258u  /* v1 single-mode tag -> migrate to Left (Xbox) */

#define SLOT_UP     0u
#define SLOT_DOWN   1u
#define SLOT_LEFT   2u
#define SLOT_RIGHT  3u

#define DEFAULT_SLOT_MODES   0x6u     /* Up=Sw, Down=Xbox, Left=Xbox, Right=Sw */
#define BT_STATE_PACK(modes, act, oth) \
    ((uint16_t)(BT_STATE_MAGIC | (((uint16_t)(modes) & 0xFu) << 4) | \
                (((uint16_t)(act) & 0x3u) << 2) | ((uint16_t)(oth) & 0x3u)))
#define BT_STATE_DEFAULT      BT_STATE_PACK(DEFAULT_SLOT_MODES, SLOT_RIGHT, SLOT_LEFT)
#define BT_STATE_MIGRATE_XBOX BT_STATE_PACK(DEFAULT_SLOT_MODES, SLOT_LEFT, SLOT_RIGHT)

/* Logical slot -> 28-byte flash slot index in 0x0107e000 (slot 5 is 2.4G dongle). */
static const uint8_t SLOT_TO_FLASH[4] = { 1u, 2u, 3u, 0u };

static inline uint8_t state_modes(uint16_t st)  { return (uint8_t)((st >> 4) & 0xFu); }
static inline uint8_t state_active(uint16_t st) { return (uint8_t)((st >> 2) & 0x3u); }
static inline uint8_t state_other(uint16_t st)  { return (uint8_t)(st & 0x3u); }
static inline int slot_is_xbox(uint16_t st, uint8_t slot) {
    return (state_modes(st) >> (slot & 3u)) & 1u;
}
static inline uint8_t state_flash_slot(uint16_t st) {
    return SLOT_TO_FLASH[state_active(st)];
}

static uint16_t bt_decode_state(uint16_t raw_tag) {
    if ((raw_tag & BT_STATE_MAGIC_MASK) == BT_STATE_MAGIC)
        return raw_tag;
    if (raw_tag == BT_LEGACY_XBOX_TAG)
        return BT_STATE_MIGRATE_XBOX;
    return BT_STATE_DEFAULT;
}

static int bt_dpad_to_slot(uint32_t dpad) {
    switch (dpad & B_DPAD) {
    case B_UP:    return (int)SLOT_UP;
    case B_DOWN:  return (int)SLOT_DOWN;
    case B_LEFT:  return (int)SLOT_LEFT;
    case B_RIGHT: return (int)SLOT_RIGHT;
    default:      return -1;
    }
}

/* Pure state transition for a boot-window chord (unit-tested on host).
 *   dpad: single cardinal bit (B_UP/B_DOWN/B_LEFT/B_RIGHT) or 0.
 *   xy:   single face button bit (B_X for Xbox, B_Y for Switch) or 0.
 * Writes the flash slot index to wipe (0..3) into *clear_fslot_out if a slot's
 * mode changed, or -1 if no pairing needs clearing.
 * Returns the updated 0xE5xx state word (equal to `st` if no-op). */
static uint16_t bt_apply_chord(uint16_t st, uint32_t dpad, uint32_t xy, int *clear_fslot_out) {
    *clear_fslot_out = -1;
    int req_slot = bt_dpad_to_slot(dpad);
    int req_mode = -1;
    if ((xy & (B_X | B_Y)) == B_X)      req_mode = 1;
    else if ((xy & (B_X | B_Y)) == B_Y) req_mode = 0;

    if (req_slot < 0 && req_mode < 0)
        return st;

    uint8_t modes = state_modes(st);
    uint8_t cur   = state_active(st);
    uint8_t oth   = state_other(st);
    int cur_mode  = (modes >> cur) & 1;

    if (req_slot >= 0) {
        uint8_t s = (uint8_t)req_slot;
        int old_mode = (modes >> s) & 1;
        int new_mode = (req_mode >= 0) ? req_mode : old_mode;

        if (new_mode != old_mode) {
            modes ^= (uint8_t)(1u << s);
            *clear_fslot_out = (int)SLOT_TO_FLASH[s];
        } else if (s == cur) {
            return st;
        }
        if (new_mode != cur_mode && s != cur)
            oth = cur;
        return BT_STATE_PACK(modes, s, oth);
    }

    /* Mode button only (X or Y, no D-pad). */
    if (req_mode == cur_mode)
        return st;

    int target = -1;
    if (((modes >> oth) & 1) == req_mode) {
        target = (int)oth;
    } else {
        /* Preference order matches factory defaults:
         * Xbox -> Left, Down, Up, Right; Switch -> Right, Up, Down, Left. */
        static const uint8_t PREF_XBOX[4] = { SLOT_LEFT, SLOT_DOWN, SLOT_UP, SLOT_RIGHT };
        static const uint8_t PREF_SW[4]   = { SLOT_RIGHT, SLOT_UP, SLOT_DOWN, SLOT_LEFT };
        const uint8_t *pref = req_mode ? PREF_XBOX : PREF_SW;
        for (unsigned i = 0; i < 4u; ++i) {
            if (((modes >> pref[i]) & 1) == req_mode) {
                target = (int)pref[i];
                break;
            }
        }
    }

    if (target >= 0) {
        return BT_STATE_PACK(modes, (uint8_t)target, cur);
    }

    /* No slot currently has req_mode: reassign active slot. */
    modes ^= (uint8_t)(1u << cur);
    *clear_fslot_out = (int)SLOT_TO_FLASH[cur];
    return BT_STATE_PACK(modes, cur, oth);
}

/* Mix active flash slot into the low 3 bytes of the 6-byte little-endian
 * BD_ADDR (keeping bytes 3..5 = 8BitDo OUI E4:17:D8).
 * Leaves Right/Switch (fslot 0, mode 0) and Left/Xbox (fslot 3, mode 3)
 * unchanged so existing pairings stay valid across upgrades. */
static void bt_salt_bdaddr(uint8_t *buf, int mode, uint8_t fslot) {
    if (mode != 0 && mode != 3)
        return;
    uint8_t s = (mode == 0) ? (fslot & 3u) : (uint8_t)(3u - (fslot & 3u));
    if (s == 0u)
        return;
    buf[0] ^= (uint8_t)(s * 0x11u);
    buf[1] ^= (uint8_t)(s * 0x13u);
    buf[2] ^= (uint8_t)(s << (mode == 0 ? 2u : 4u));
}

#ifndef HOST_TEST

/* Stock v2.01 functions (Thumb addresses, bit 0 set). */
#define STOCK_SELECT             ((int (*)(int))0x0101f231)       /* slider -> mode, debounced */
#define STOCK_POSITIONAL         ((int (*)(void))0x0102654d)      /* A/B X/Y swap flag */
#define STOCK_CFG_WORD           ((uint32_t (*)(void))0x0101fab9) /* bit 14: digital triggers */
#define STOCK_GPIO_IN            ((int (*)(int, uint32_t))0x0101e249)
#define STOCK_GET_BDADDR         ((void (*)(uint8_t *, int))0x0101f059)
#define STOCK_FLASH_READ         ((int (*)(uint32_t, void *, uint32_t))0x01032a41)
#define STOCK_WRITE_PAIRING_SLOT ((int (*)(const void *, int))0x010290ed)
#define STOCK_READ_SW2_WAKE      ((int (*)(void *))0x0101fb31)
#define STOCK_CHECK_SW2_WAKE     ((void (*)(const void *))0x01029979)
#define STOCK_CLEAR_SW2_WAKE     ((void (*)(void))0x0101c7b9)
#define STOCK_SAVE_SW2_WAKE      ((void (*)(const void *, const void *, uint32_t))0x01029a99)
#define STOCK_MS_TO_TICKS        ((uint32_t (*)(uint32_t))0x010301e1)
#define STOCK_REBOOT_MODE        ((void (*)(int))0x0101c069)

/* Stock RAM. */
#define BUTTONS          (*(volatile uint32_t *)0x0002016cu)
#define CURRENT_MODE     (*(volatile uint8_t  *)0x000201beu)
#define NOW_TICKS        (*(volatile uint32_t *)0x00020200u)      /* stock tick (0x0101faa0) */
#define SETTINGS_DIRTY   (*(volatile uint8_t  *)0x00020218u)
#define LAST_BTNS        (*(volatile uint32_t *)0x00020268u)      /* guide-change tracking */
#define BT_MODE_TAG_RAM  (*(volatile uint16_t *)0x000250f6u)      /* +0x9e in 160B settings */

#define BT_MODE_FLASH_WORD 0x0107d09cu                            /* upper 16 bits = 0x0107d09e */
#define SLIDER_AT_BT()     (!STOCK_GPIO_IN(2, 0x200))

/* Patch RAM above the stock ZI end (0x29344), far below the stack top 0x2ff00.
 * Not initialized by the C runtime; elite_boot_select sets it on every boot. */
#define ELITE_FLAG    (*(volatile uint32_t *)0x00029400u)
#define ELITE_MAGIC   0xE117E002u
#define CHORD_STATE   (*(volatile uint32_t *)0x00029404u)         /* 0 idle, 1 open, 2 done */
#define CHORD_T0      (*(volatile uint32_t *)0x00029408u)
#define CHORD_ARM_T   (*(volatile uint32_t *)0x0002940cu)
#define PENDING       (*(volatile uint32_t *)0x00029410u)         /* survives soft reboot */
#define PEND_PREFIX   0x50530000u                                 /* "PS" + 16-bit 0xE5xx state */
#define BT_STATE      (*(volatile uint32_t *)0x00029414u)         /* active 0xE5xx state word */
#define CHORD_SEEN    (*(volatile uint32_t *)0x00029418u)         /* latched dpad|xy bits */
#define FORCE_REBOOT  (*(volatile uint32_t *)0x0002941cu)         /* force stock save+reboot */

#define CHORD_WINDOW_MS 1500u
#define CHORD_SETTLE_MS 120u

static uint16_t read_saved_state(void) {
    uint32_t primask, word = 0;
    __asm__ volatile("mrs %0, PRIMASK" : "=r"(primask));
    STOCK_FLASH_READ(BT_MODE_FLASH_WORD, &word, 4u);
    __asm__ volatile("msr PRIMASK, %0" :: "r"(primask) : "memory");
    return bt_decode_state((uint16_t)(word >> 16));
}

static inline uint16_t cur_state(void) {
    return bt_decode_state((uint16_t)BT_STATE);
}

static inline uint8_t active_flash_slot(void) {
    return state_flash_slot(cur_state());
}

static void clear_pairing_slot(uint8_t fslot) {
    uint8_t ff[28];
    for (unsigned i = 0; i < 28u; ++i) ff[i] = 0xFFu;
    STOCK_WRITE_PAIRING_SLOT(ff, (int)fslot);
    if (fslot == 0u)
        STOCK_CLEAR_SW2_WAKE();
}

/* Preserves active BT slot & mode table across stock soft-reboots that should
 * stay on the current slot (6 s reconnect retries in 0x01028b78 and Pair
 * button in 0x0101c39c). */
void elite_keep_reboot(int mode) {
    PENDING = PEND_PREFIX | (uint32_t)cur_state();
    STOCK_REBOOT_MODE(mode);
}

/* Replaces STOCK_SELECT(0) in the boot init (0x0102a5cc). Restores the saved
 * 4-slot Bluetooth state from 0x0107d09e (or the pending soft-reboot token). */
int elite_boot_select(int n) {
    uint32_t pend = PENDING;
    PENDING = 0u;
    CHORD_STATE = 0u;
    CHORD_ARM_T = 0u;
    CHORD_SEEN = 0u;
    FORCE_REBOOT = 0u;

    uint16_t st;
    if ((pend & 0xFFFF0000u) == PEND_PREFIX)
        st = bt_decode_state((uint16_t)(pend & 0xFFFFu));
    else
        st = read_saved_state();

    BT_STATE = (uint32_t)st;
    ELITE_FLAG = slot_is_xbox(st, state_active(st)) ? ELITE_MAGIC : 0u;
    return STOCK_SELECT(n);
}

/* Replaces STOCK_SELECT(10) in the main loop (0x01023cb8). During the first
 * 1.5 s after start-up with the slider at Bluetooth, recognizes U2W-style
 * universal slot chords:
 *   - D-pad only         : recall that slot in its saved mode
 *   - D-pad + X / Y      : assign that slot to Xbox (X) or Switch (Y)
 *   - X / Y (no D-pad)   : jump to last-used slot of that mode (or reassign)
 * Waits up to 120 ms after the first button appears (or commits immediately
 * once both D-pad and X/Y are seen) so two-button chords register reliably. */
int elite_tick_select(int n) {
    if (FORCE_REBOOT)
        return (int)(CURRENT_MODE ^ 3u);

    uint32_t st_fsm = CHORD_STATE;
    if (st_fsm == 0u) {
        CHORD_T0 = NOW_TICKS;
        CHORD_ARM_T = 0u;
        CHORD_SEEN = 0u;
        CHORD_STATE = st_fsm = 1u;
    }
    if (st_fsm == 1u) {
        if (!SLIDER_AT_BT()) {
            CHORD_STATE = 2u;
        } else {
            uint32_t btns = BUTTONS;
            uint32_t dpad = btns & B_DPAD;
            uint32_t xy   = btns & (B_X | B_Y);
            int dpad_ok = (bt_dpad_to_slot(dpad) >= 0);
            int xy_ok   = (xy == B_X || xy == B_Y);

            int commit = 0;
            if (dpad_ok || xy_ok) {
                uint32_t seen = CHORD_SEEN;
                if (seen == 0u)
                    CHORD_ARM_T = NOW_TICKS;
                if (dpad_ok) seen = (seen & ~B_DPAD) | dpad;
                if (xy_ok)   seen = (seen & ~(B_X | B_Y)) | xy;
                CHORD_SEEN = seen;

                if (((seen & B_DPAD) && (seen & (B_X | B_Y))) ||
                    (NOW_TICKS - CHORD_ARM_T > STOCK_MS_TO_TICKS(CHORD_SETTLE_MS))) {
                    commit = 1;
                }
            } else if (CHORD_SEEN != 0u) {
                /* User released the chord early: commit what we latched. */
                commit = 1;
            } else if (NOW_TICKS - CHORD_T0 > STOCK_MS_TO_TICKS(CHORD_WINDOW_MS)) {
                CHORD_STATE = 2u;
            }

            if (commit) {
                uint32_t seen = CHORD_SEEN;
                uint16_t old_st = cur_state();
                int clear_fslot = -1;
                uint16_t new_st = bt_apply_chord(old_st, seen & B_DPAD,
                                                 seen & (B_X | B_Y), &clear_fslot);
                CHORD_STATE = 2u;
                if (new_st != old_st) {
                    BT_STATE = (uint32_t)new_st;
                    BT_MODE_TAG_RAM = new_st;
                    SETTINGS_DIRTY = 1u;
                    PENDING = PEND_PREFIX | (uint32_t)new_st;
                    ELITE_FLAG = slot_is_xbox(new_st, state_active(new_st))
                                 ? ELITE_MAGIC : 0u;
                    if (clear_fslot >= 0)
                        clear_pairing_slot((uint8_t)clear_fslot);
                    FORCE_REBOOT = 1u;
                    return (int)(CURRENT_MODE ^ 3u);
                }
            }
        }
    }
    return STOCK_SELECT(n);
}

/* Replaces calls to STOCK_GET_BDADDR (0x0101f058) from BT init (0x0101f04e),
 * WakeUpNS (0x0101d41e), and Switch Pro Device Info (0x0102afe0). */
void elite_get_bdaddr(uint8_t *buf, int mode) {
    STOCK_GET_BDADDR(buf, mode);
    if (SLIDER_AT_BT())
        bt_salt_bdaddr(buf, mode, active_flash_slot());
}

/* Replaces STOCK_WRITE_PAIRING_SLOT call at 0x0101a594 (BT pairing save). */
int elite_write_pairing_slot(const void *data, int slot) {
    if (SLIDER_AT_BT() && (slot == 0 || slot == 3))
        slot = (int)active_flash_slot();
    return STOCK_WRITE_PAIRING_SLOT(data, slot);
}

/* Replaces `ldr r0, [0x000201be]; ldrb r0, [r0]` at 0x01028a18 (BT reconnect). */
int elite_reconnect_slot(void) {
    uint8_t m = CURRENT_MODE;
    if (m == 5u || !SLIDER_AT_BT())
        return (int)m;
    return (int)active_flash_slot();
}

/* Replaces STOCK_FLASH_READ at 0x0102be62 inside WakeUpNS (0x0102be44).
 * Copies the active flash slot's 28-byte record into slot 0 of the local stack
 * buffer so Switch-mode WakeUpNS pages the active slot's host, never slot 0's. */
int elite_read_wakeup_slot(uint32_t addr, uint8_t *buf, uint32_t len) {
    int r = STOCK_FLASH_READ(addr, buf, len);
    if (SLIDER_AT_BT()) {
        uint8_t fslot = active_flash_slot();
        if (fslot != 0u && len >= (uint32_t)(fslot + 1u) * 28u) {
            const uint8_t *src = buf + (uint32_t)fslot * 28u;
            for (unsigned i = 0; i < 28u; ++i)
                buf[i] = src[i];
        }
    }
    return r;
}

/* Gate Switch 2 BLE wake record (0x0107e0e8) strictly to flash slot 0 (Right)
 * so other Switch slots (e.g. Up for PC gyro) never overwrite, clear, or
 * spuriously trigger Switch 2 wake. */
int elite_read_sw2_wake(void *buf) {
    if (SLIDER_AT_BT() && active_flash_slot() != 0u)
        return 0;
    return STOCK_READ_SW2_WAKE(buf);
}

void elite_check_sw2_wake(const void *mac) {
    if (SLIDER_AT_BT() && active_flash_slot() != 0u)
        return;
    STOCK_CHECK_SW2_WAKE(mac);
}

void elite_clear_sw2_wake(void) {
    if (SLIDER_AT_BT() && active_flash_slot() != 0u)
        return;
    STOCK_CLEAR_SW2_WAKE();
}

void elite_save_sw2_wake(const void *a, const void *b, uint32_t c) {
    if (SLIDER_AT_BT() && active_flash_slot() != 0u)
        return;
    STOCK_SAVE_SW2_WAKE(a, b, c);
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

#endif /* !HOST_TEST */
