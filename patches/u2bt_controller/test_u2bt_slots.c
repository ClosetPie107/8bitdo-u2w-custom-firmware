/* Host unit tests for U2BT 4-slot universal Bluetooth state machine & BD_ADDR salting. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HOST_TEST 1
#include "elite.c"

static void stock_bdaddr_sim(uint8_t *buf, const uint8_t base6[6], int mode, int one_s) {
    /* Exact model of stock 0x0101f058 (with optional one-s 0x0101f096 +7 salt). */
    buf[0] = (uint8_t)(base6[0] ^ base6[5]);
    buf[1] = (uint8_t)(base6[1] ^ base6[4]);
    buf[2] = (uint8_t)(base6[2] ^ base6[3]);
    buf[3] = 0xD8u;
    buf[4] = 0x17u;
    buf[5] = 0xE4u;
    if (mode == 3) {
        buf[1] ^= (uint8_t)((uint8_t)(~buf[0]) + (one_s ? 7u : 1u));
        buf[2] ^= (uint8_t)((uint8_t)(~buf[0]) + 2u);
    } else if (mode == 0) {
        buf[0] ^= (uint8_t)(buf[1] + 5u);
        buf[1] ^= (uint8_t)(buf[2] + 6u);
    } else if (mode == 5) {
        buf[0] ^= (uint8_t)(buf[1] + 7u);
        buf[1] ^= (uint8_t)(buf[2] + 8u);
    }
}

static void test_defaults_and_migration(void) {
    /* Fresh / stock flash -> defaults: Up=Sw(1), Down=Xbox(2), Left=Xbox(3), Right=Sw(0), active=Right */
    uint16_t st = bt_decode_state(0xFFFFu);
    assert(st == BT_STATE_DEFAULT);
    assert(state_active(st) == SLOT_RIGHT);
    assert(state_other(st) == SLOT_LEFT);
    assert(state_flash_slot(st) == 0u);
    assert(!slot_is_xbox(st, SLOT_UP));
    assert(slot_is_xbox(st, SLOT_DOWN));
    assert(slot_is_xbox(st, SLOT_LEFT));
    assert(!slot_is_xbox(st, SLOT_RIGHT));

    /* Legacy v1 Switch tag (0xE253) -> Right (Switch, flash slot 0) */
    assert(bt_decode_state(0xE253u) == BT_STATE_DEFAULT);

    /* Legacy v1 Xbox tag (0xE258) -> Left (Xbox, flash slot 3) */
    st = bt_decode_state(0xE258u);
    assert(st == BT_STATE_MIGRATE_XBOX);
    assert(state_active(st) == SLOT_LEFT);
    assert(state_other(st) == SLOT_RIGHT);
    assert(state_flash_slot(st) == 3u);
    assert(slot_is_xbox(st, SLOT_LEFT));

    /* Valid v2 tag round-trips verbatim */
    uint16_t custom = BT_STATE_PACK(0xAu, SLOT_UP, SLOT_DOWN);
    assert(bt_decode_state(custom) == custom);
}

static void test_recall_and_mode_jump(void) {
    int clr = -1;
    uint16_t st = BT_STATE_DEFAULT; /* active=Right(Sw), other=Left(Xbox) */

    /* Recalling already-active Right -> no-op */
    assert(bt_apply_chord(st, B_RIGHT, 0, &clr) == st);
    assert(clr == -1);

    /* Plain Y while already in Switch -> no-op */
    assert(bt_apply_chord(st, 0, B_Y, &clr) == st);
    assert(clr == -1);

    /* Plain X -> jumps to Left (Xbox), remembers other=Right */
    st = bt_apply_chord(st, 0, B_X, &clr);
    assert(clr == -1);
    assert(state_active(st) == SLOT_LEFT);
    assert(state_other(st) == SLOT_RIGHT);
    assert(state_flash_slot(st) == 3u);

    /* Plain Y -> jumps back to Right (Switch), remembers other=Left */
    st = bt_apply_chord(st, 0, B_Y, &clr);
    assert(clr == -1);
    assert(state_active(st) == SLOT_RIGHT);
    assert(state_other(st) == SLOT_LEFT);

    /* Home + Up -> recalls Up (Switch, flash slot 1), same mode so other stays Left */
    st = bt_apply_chord(st, B_UP, 0, &clr);
    assert(clr == -1);
    assert(state_active(st) == SLOT_UP);
    assert(state_flash_slot(st) == 1u);
    assert(state_other(st) == SLOT_LEFT);
    assert(!slot_is_xbox(st, SLOT_UP));

    /* Now Home + X -> jumps to Left (Xbox) and remembers other=Up! */
    st = bt_apply_chord(st, 0, B_X, &clr);
    assert(clr == -1);
    assert(state_active(st) == SLOT_LEFT);
    assert(state_other(st) == SLOT_UP);

    /* Home + Down -> recalls Down (Xbox, flash slot 2), same mode so other stays Up */
    st = bt_apply_chord(st, B_DOWN, 0, &clr);
    assert(clr == -1);
    assert(state_active(st) == SLOT_DOWN);
    assert(state_flash_slot(st) == 2u);
    assert(state_other(st) == SLOT_UP);

    /* Home + Y -> jumps back to Up (last-used Switch slot), remembers other=Down! */
    st = bt_apply_chord(st, 0, B_Y, &clr);
    assert(clr == -1);
    assert(state_active(st) == SLOT_UP);
    assert(state_other(st) == SLOT_DOWN);

    /* Home + X -> jumps back to Down (last-used Xbox slot)! */
    st = bt_apply_chord(st, 0, B_X, &clr);
    assert(clr == -1);
    assert(state_active(st) == SLOT_DOWN);
    assert(state_other(st) == SLOT_UP);
}

static void test_reassign_and_all_same_mode(void) {
    int clr = -1;
    uint16_t st = BT_STATE_DEFAULT; /* Up=Sw(1), Down=Xbox(2), Left=Xbox(3), Right=Sw(0); active=Right */

    /* Reassign Up to Xbox (Home + Up + X): clears flash slot 1, switches to Up, remembers other=Right */
    st = bt_apply_chord(st, B_UP, B_X, &clr);
    assert(clr == 1);
    assert(state_active(st) == SLOT_UP);
    assert(state_other(st) == SLOT_RIGHT);
    assert(slot_is_xbox(st, SLOT_UP));

    /* Assigning Up to Xbox again while active -> no-op, does NOT clear flash slot */
    assert(bt_apply_chord(st, B_UP, B_X, &clr) == st);
    assert(clr == -1);

    /* Reassign Right to Xbox too (now ALL 4 slots are Xbox!) */
    st = bt_apply_chord(st, B_RIGHT, B_X, &clr);
    assert(clr == 0);
    assert(state_modes(st) == 0xFu);
    assert(state_active(st) == SLOT_RIGHT);

    /* Press plain Home + Y when NO slot is Switch -> reassigns active slot (Right) back to Switch! */
    st = bt_apply_chord(st, 0, B_Y, &clr);
    assert(clr == 0);
    assert(state_active(st) == SLOT_RIGHT);
    assert(!slot_is_xbox(st, SLOT_RIGHT));

    /* Ambiguous chords (diagonal D-pad or X+Y together) -> ignored cleanly */
    assert(bt_apply_chord(st, B_UP | B_LEFT, 0, &clr) == st);
    assert(clr == -1);
    assert(bt_apply_chord(st, 0, B_X | B_Y, &clr) == st);
    assert(clr == -1);
    /* Diagonal D-pad with single X: D-pad invalid, falls through to plain X */
    uint16_t st2 = bt_apply_chord(st, B_UP | B_LEFT, B_X, &clr);
    assert(state_active(st2) != SLOT_RIGHT);
    assert(slot_is_xbox(st2, state_active(st2)));
    assert(clr == -1);
}

static void test_bdaddr_uniqueness_and_preservation(void) {
    static const uint8_t bases[][6] = {
        { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 },
        { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
        { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },
        { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06 },
        { 0xC9, 0xFA, 0xD6, 0x00, 0x00, 0x00 },
    };

    for (unsigned b = 0; b < sizeof(bases) / sizeof(bases[0]); ++b) {
        for (int one_s = 0; one_s <= 1; ++one_s) {
            uint8_t addrs[9][6];
            unsigned n = 0;

            /* 4 flash slots x 2 BT modes + mode 5 (2.4G) = 9 addresses */
            for (int m_idx = 0; m_idx < 2; ++m_idx) {
                int mode = m_idx ? 3 : 0;
                for (uint8_t fslot = 0; fslot < 4u; ++fslot) {
                    stock_bdaddr_sim(addrs[n], bases[b], mode, one_s);
                    uint8_t stock_copy[6];
                    memcpy(stock_copy, addrs[n], 6);
                    bt_salt_bdaddr(addrs[n], mode, fslot);

                    /* OUI preserved */
                    assert(addrs[n][3] == 0xD8u && addrs[n][4] == 0x17u && addrs[n][5] == 0xE4u);

                    /* Existing Right/Switch (fslot 0, mode 0) & Left/Xbox (fslot 3, mode 3) preserved verbatim! */
                    if ((mode == 0 && fslot == 0u) || (mode == 3 && fslot == 3u))
                        assert(memcmp(addrs[n], stock_copy, 6) == 0);
                    else
                        assert(memcmp(addrs[n], stock_copy, 6) != 0);
                    n++;
                }
            }
            /* Mode 5 (2.4G) untouched */
            stock_bdaddr_sim(addrs[n], bases[b], 5, one_s);
            uint8_t m5_copy[6];
            memcpy(m5_copy, addrs[n], 6);
            bt_salt_bdaddr(addrs[n], 5, 1u);
            assert(memcmp(addrs[n], m5_copy, 6) == 0);
            n++;

            /* All 8 BT (slot, mode) addresses must be pairwise distinct! */
            for (unsigned i = 0; i < 8u; ++i) {
                for (unsigned j = i + 1u; j < 8u; ++j) {
                    assert(memcmp(addrs[i], addrs[j], 6) != 0);
                }
            }
        }
    }
}

int main(void) {
    test_defaults_and_migration();
    test_recall_and_mode_jump();
    test_reassign_and_all_same_mode();
    test_bdaddr_uniqueness_and_preservation();
    printf("u2bt 4-slot unit tests: ALL PASSED\n");
    return 0;
}
