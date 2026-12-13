# 8BitDo Ultimate 2 Bluetooth — Controller Custom Firmware

Unofficial open-source Yichip `YC3121-L` (ARM Cortex-M0) firmware patch for the **8BitDo Ultimate 2 Bluetooth Controller** (firmware type `97`, logical PID `0x600f`, stock public **v2.01**), unlocking the firmware's dormant Bluetooth Classic Xbox mode as **`Xbox Wireless Controller`** — selectable at flash time as either **Xbox One S (`045e:02fd`, default)** for broadest compatibility (Windows XInput, Linux/Steam, iPadOS, Android) or **Xbox Elite Series 2 (`045e:0b05`)** with **all 4 independent paddles (`PL`, `PR`, `L4`, `R4`)** — while keeping stock **Switch / Switch 2** Bluetooth (including Switch 2 wake) and **2.4G dongle** modes completely intact.

> [!WARNING]
> **Flashing custom firmware carries risk.**
> - This is an **unofficial**, community-made modification with **no warranty** of any kind.
> - **Supported hardware ONLY:** **8BitDo Ultimate 2 Bluetooth Controller** (Switch layout, logical PID `0x600f`, type 97, Yichip `YC3121-L`) running **stock firmware v2.01**.
> - **Do NOT flash** this onto the *Ultimate 2 Wireless* (`0x6012`), the *Ultimate 2 Bluetooth 2.4G receiver* (`0x6011`), or any other controller. The flasher checks `CMD_IDENTIFY == 0x600f` and aborts on any other hardware.
> - Only section 1 (the Cortex-M0 application at `0x01018000`) and the bootloader metadata sector (`0x01017000`, via `save-info`) are written; section 0, the bootloader, and persistent pairing records (`0x0107c000–0x01080000`) are never touched. The flasher also requires the controller's installed metadata version to be `201` (v2.01) before erasing, so a v2.00 controller cannot be flashed with a mismatched companion section. If anything goes wrong, power off (hold **Home** ~15 s if needed), hold **LB + RB** while plugging in USB to enter `2dc8:3208` boot mode, and restore stock v2.01 with `--restore` or 8BitDo's official updater.
> - No proprietary 8BitDo firmware binaries are distributed in this repository. `--fetch` downloads stock public v2.01 directly from 8BitDo's official API, verifies its SHA-256, and patches it locally using [dist/u2bt-controller-v2.01-elite.patch.json](dist/u2bt-controller-v2.01-elite.patch.json) (which contains only our compiled ARM Thumb code cave, 231-byte Report 1 HID descriptor for the 39-byte Elite input report, and replacement hook bytes).

## Features

- **Xbox Bluetooth Classic mode (`Xbox Wireless Controller`), chosen when flashing with `--xbox`:**
  - **`--xbox one-s` (default, broadest compatibility): Xbox One S (`045e:02fd`).** Genuine Xbox One S fw 4.8+ Bluetooth Classic HID descriptor (16-byte input report, `X`/`Y`/`Z`/`Rz` sticks, 10-bit `Brake`/`Accelerator` triggers, hat, sparse 15-button layout + `AC Back`, and Report 2 `AC Home` Guide). Verified on **Windows** (native XInput), **Linux / Steam Input**, and **iPadOS 15**; uses its own BD_ADDR distinct from `elite` so switching profiles never collides with host caches.
  - **`--xbox elite`: Xbox Elite Series 2 (`045e:0b05`).** Full 39-byte SDL/xpadneo Elite Series 2 Bluetooth input report with the same sticks, triggers, buttons, and Guide plus **all 4 independent extra buttons/paddles** (`P1 = R4`, `P2 = PR`, `P3 = L4`, `P4 = PL`, exposed both as Consumer Assign Selection for SDL/Steam/xpadneo and as Buttons 21–24 for Linux `hid-generic` / Android). Verified on **Windows** (native XInput), **Linux / Steam Input**, and **Android**.
  - **Rumble** (Report 3 low/high-frequency motor output) and **Windows stability fix** (skips dormant mode 3's `BT_ResetFeatures`/`BT_SetSniff(0, 0)` calls that disabled LMP Sniff and caused Windows to drop the connection after ~10–15 s) in both profiles.
  - **Own Bluetooth address & pairing slot:** each Bluetooth slot has its own isolated BD_ADDR and 28-byte pairing record in `0x0107e000` (with Switch 2 BLE wake gated strictly to flash slot `0` / `Right`), so pairing PCs, iPads, or Android devices in other slots never overwrites or interferes with your Switch / Switch 2 pairing.
  - **Pair button support:** holding **Pair** for ~1–2 s in any slot (Switch or Xbox) reboots cleanly into pairing mode for that slot only.
- **4 Universal Bluetooth Device Slots (saved in flash across power cycles & firmware flashes):**
  - Each D-pad direction (**Up**, **Down**, **Left**, **Right**) is an independent Bluetooth slot with its own **mode** (**Switch** or **Xbox**), **local BD_ADDR**, and **pairing record** in `0x0107e000` (`Up` → slot 1, `Down` → slot 2, `Left` → slot 3, `Right` → slot 0; the shared 5-entry link-key cache at `0x0107f000` holds all 4 slots without eviction).
  - **Factory defaults:** `Up` = **Switch** (e.g., PC / Steam gyro), `Down` = **Xbox**, `Left` = **Xbox** (preserves prior Xbox slot/MAC), `Right` = **Switch** (preserves prior Switch / Switch 2 slot/MAC and Switch 2 wake).
  - Active slot, per-slot mode table, and last-used slot of the opposite mode are stored in the unused trailing 2 bytes (`0x0107d09e`) of stock's 160-byte user-settings struct (`0x0107d000`) and flushed via stock's own settings saver (`0x01030f70`) only when switching or reassigning a slot. Zero flash writes on normal power-on or reconnect.
- **Stock Switch / Switch 2 & 2.4G modes unchanged:**
  - Switch / Switch 2 Bluetooth (including Switch 2 wake on the `Right` / slot 0 Switch slot) and the **2.4G** slider position are completely untouched.

## Usage

With the rear slider in the **Bluetooth** position (from off, chords accepted during the first 1.5 s after startup):

- **`Home`** → Reconnect to the **last-used** slot (defaults to **`Right` / Switch** on first boot, or **`Left` / Xbox** if upgrading from an earlier build last used in Xbox mode).
- **`Home + Up / Down / Left / Right`** → **Recall** that slot in whatever mode is saved to it (`Up` = Switch, `Down` = Xbox, `Left` = Xbox, `Right` = Switch by default).
- **`Home + D-pad + X`** → **Assign** that slot to **Xbox** (`one-s` or `elite`). If the slot was previously Switch, its old pairing is cleared and it switches to its Xbox BD_ADDR so you can hold **Pair** cleanly.
- **`Home + D-pad + Y`** → **Assign** that slot to **Switch**. If the slot was previously Xbox, its old pairing is cleared and it switches to its Switch BD_ADDR.
- **`Home + X` / `Home + Y`** (no D-pad) → Jump to the **last-used slot** of that mode (`X` = Xbox, `Y` = Switch; or reassign the current slot if no slot uses that mode).
- **Pairing a slot:** Switch to the desired slot, hold **Pair** for ~1–2 s, and pair **`Pro Controller`** (Switch slots) or **`Xbox Wireless Controller`** (Xbox slots) on your host. *(Note: Switch 2 sleep-wake is tied to the `Right` slot — flash slot 0 — so keep your Switch 2 console on `Right` and use `Up` for a PC/Steam Switch Pro pairing.)*

### Host Compatibility

| Host | Status | Notes |
| --- | --- | --- |
| **Windows** | Verified | Native XInput (`Bluetooth XINPUT compatible input device`), stays connected in both `one-s` and `elite` (paddles untested on Windows) |
| **Linux / Steam Input** | Verified | Full buttons, analog triggers, sticks, Guide, rumble (`one-s` & `elite`), plus all 4 independent paddles (`P1`–`P4`) in `elite`; automatic reconnect |
| **iPadOS 15 (iPad Air 2)** | Verified (`one-s`) | Connects cleanly with default `--xbox one-s` (`045e:02fd`); `--xbox elite` (`045e:0b05`) pairing times out |
| **Android** | Verified (`elite`) | Full buttons, triggers, sticks, and paddles via Bluetooth Classic HID (`one-s` expected to work identically without paddles) |
| **Switch / Switch 2** | Verified | Stock Switch mode (Home-only power-on) and Switch 2 wake unaffected |
| **USB wired (in Xbox mode) / macOS / newer iPadOS** | Untested | Stock mode 3 falls through to wired Switch mode on USB |

## Prerequisites

1. **Update your Ultimate 2 Bluetooth controller to stock v2.01** using 8BitDo's official Ultimate Software / Firmware Updater before starting.
2. **Python 3.10+** and **`hidapi`**:
   ```bash
   pip install hidapi
   ```
   *(On Linux, you may need `sudo` or a `udev` rule granting access to `2dc8:3208`.)*
3. **No compiler needed to flash:** [dist/u2bt-controller-v2.01-elite.patch.json](dist/u2bt-controller-v2.01-elite.patch.json) contains the precompiled ARM Thumb cave and HID Report 1 descriptor.

## Flashing Instructions

### 1. Enter USB Boot Mode
1. Unplug the controller and turn it **off** (hold **Home** ~3 s until LEDs turn off).
2. Hold **LB + RB** together.
3. While holding both bumpers, plug the controller into your PC via **USB**.
4. Release the bumpers. The controller enumerates as `2dc8:3208` (`lsusb` on Linux).

### 2. Dry-Run First (Read-Only)
```bash
python3 tools/u2bt_ctrl_flash.py --fetch
```
*(Use `sudo python3 tools/u2bt_ctrl_flash.py --fetch` on Linux if `/dev/hidraw*` requires root.)*

This will:
- Download stock public v2.01 from 8BitDo (cached to `backups/u2bt-controller-stock-v2.01.dat`) and verify its SHA-256.
- Apply `dist/u2bt-controller-v2.01-elite.patch.json` in memory and verify the patched SHA-256.
- Confirm the connected boot device is an **Ultimate 2 Bluetooth controller** (`CMD_IDENTIFY == 0x600f`).
- Save an owner-only (`0600`) backup of your pairing records (`0x0107c000–0x01080000`) to `backups/` on first run without erasing or writing anything.

### 3. Flash the Controller
```bash
python3 tools/u2bt_ctrl_flash.py --fetch --execute                # Xbox One S (045e:02fd, default — Windows/Linux/iPadOS)
python3 tools/u2bt_ctrl_flash.py --fetch --xbox elite --execute   # Xbox Elite Series 2 (045e:0b05 — 4 independent paddles)
```
When switching `--xbox` profiles later (or after upgrading from an earlier build with the old Bluetooth name), remove the old Bluetooth pairing on your host and re-pair so the OS does not keep a cached HID descriptor or name.
Wait ~1–2 minutes until you see `application and persistent records verified`, `save-info OK`, and `reset sent`. The flasher reads back and verifies the entire application region and checks that your pairing records were untouched before committing `save-info` and resetting.

### 4. Restoring Stock Public v2.01
Enter `LB + RB + USB` boot mode and run:
```bash
python3 tools/u2bt_ctrl_flash.py --fetch --restore --execute
```
*(Or pass `--base backups/u2bt-controller-stock-v2.01.dat --restore --execute` offline, or use 8BitDo's official Firmware Updater.)*

## Building from Source (Developers)

Requires `arm-none-eabi-gcc` / `arm-none-eabi-ld` / `arm-none-eabi-objcopy` / `arm-none-eabi-nm` on `PATH`:

```bash
# Run host unit tests for the 4-slot state machine & BD_ADDR salting:
cc -std=gnu99 -Wall -Wextra -Werror patches/u2bt_controller/test_u2bt_slots.c -o /tmp/test_u2bt_slots && /tmp/test_u2bt_slots

# Compile patches/u2bt_controller/, regenerate dist/u2bt-controller-v2.01-elite.patch.json,
# and verify byte-identical JSON patch round-trip:
python3 patches/u2bt_controller/build.py \
    --fetch \
    --export-patch dist/u2bt-controller-v2.01-elite.patch.json
```

## Credits & References

- [aeromodes/8cryptdo](https://github.com/aeromodes/8cryptdo) (v2.0, MIT License) — Yichip firmware cipher parameters used in `tools/u2bt_ctrl_repack.py`
- [craigmdennis/8bitdo-ultimate-toolkit](https://github.com/craigmdennis/8bitdo-ultimate-toolkit/blob/u2w-xbox-rumble/u2w_xbox/README.md) & [libsdl-org/SDL](https://github.com/libsdl-org/SDL) — Xbox Elite Series 2 (`045e:0b05`) 39-byte Bluetooth HID report layout and paddle mapping
- Hardware identification: **Yichip `YC3121-L`** (QFN56, ARM Cortex-M0) per [FCC ID `2AOWFULT2N` internal photos](https://fccid.io/2AOWFULT2N)
