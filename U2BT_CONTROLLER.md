# 8BitDo Ultimate 2 Bluetooth — Controller Custom Firmware

Unofficial open-source Yichip `YC3121-L` (ARM Cortex-M0) firmware patch for the **8BitDo Ultimate 2 Bluetooth Controller** (firmware type `97`, logical PID `0x600f`, stock public **v2.01**), unlocking the firmware's dormant Bluetooth Classic Xbox mode as an **Xbox Elite Series 2 (`045e:0b05`)** personality with **all 4 independent paddles (`PL`, `PR`, `L4`, `R4`)**, **analog triggers**, **Guide button**, **rumble**, and **separate per-mode pairing storage** — while keeping stock **Switch / Switch 2** Bluetooth (including Switch 2 wake) and **2.4G dongle** modes completely intact.

> [!WARNING]
> **Flashing custom firmware carries risk.**
> - This is an **unofficial**, community-made modification with **no warranty** of any kind.
> - **Supported hardware ONLY:** **8BitDo Ultimate 2 Bluetooth Controller** (Switch layout, logical PID `0x600f`, type 97, Yichip `YC3121-L`) running **stock firmware v2.01**.
> - **Do NOT flash** this onto the *Ultimate 2 Wireless* (`0x6012`), the *Ultimate 2 Bluetooth 2.4G receiver* (`0x6011`), or any other controller. The flasher checks `CMD_IDENTIFY == 0x600f` and aborts on any other hardware.
> - Only section 1 (the Cortex-M0 application at `0x01018000`) and the bootloader metadata sector (`0x01017000`, via `save-info`) are written; section 0, the bootloader, and persistent pairing records (`0x0107c000–0x01080000`) are never touched. The flasher also requires the controller's installed metadata version to be `201` (v2.01) before erasing, so a v2.00 controller cannot be flashed with a mismatched companion section. If anything goes wrong, power off (hold **Home** ~15 s if needed), hold **LB + RB** while plugging in USB to enter `2dc8:3208` boot mode, and restore stock v2.01 with `--restore` or 8BitDo's official updater.
> - No proprietary 8BitDo firmware binaries are distributed in this repository. `--fetch` downloads stock public v2.01 directly from 8BitDo's official API, verifies its SHA-256, and patches it locally using [dist/u2bt-controller-v2.01-elite.patch.json](dist/u2bt-controller-v2.01-elite.patch.json) (which contains only our compiled ARM Thumb code cave, 231-byte Report 1 HID descriptor for the 39-byte Elite input report, and replacement hook bytes).

## Features

- **Xbox Elite Series 2 Bluetooth Classic mode (`8BitDo Ultimate 2 BT Xbox`, `045e:0b05`):**
  - Full 39-byte SDL/xpadneo Elite Series 2 Bluetooth input report: 16-bit sticks (`X`/`Y`/`Z`/`Rz`), 10-bit analog triggers (`LT`/`RT`, honoring stock digital-trigger switch), D-pad hat, sparse Xbox face/shoulder/stick buttons, **Guide** (Report 2), and **all 4 independent extra buttons/paddles** (`P1 = R4`, `P2 = PR`, `P3 = L4`, `P4 = PL`, exposed both as Consumer Assign Selection for SDL/Steam/xpadneo and as Buttons 21–24 for Linux `hid-generic` / Android).
  - **Rumble** (Report 3 low/high-frequency motor output).
  - **Own Bluetooth address & pairing slot:** uses the stock firmware's per-mode BD_ADDR derivation and mode-3 pairing slot (`0x0107e054`), so pairing a PC or Android phone in Elite mode does **not** overwrite your Switch / Switch 2 pairing in slot 0.
  - **Pair button support:** holding **Pair** for ~1–2 s while in Elite mode reboots cleanly into Elite pairing mode to pair with a different host.
- **Stock Switch / Switch 2 & 2.4G modes unchanged:**
  - Normal power-on (slider at **Bluetooth**, press **Home**) boots directly into stock Switch mode with Switch 2 reconnect and wake intact.
  - Slider at **2.4G** is completely untouched.
- **No extra flash writes:**
  - Mode selection uses a one-shot RAM token across the stock soft reboot — zero custom flash writes.

## Usage

With the rear slider in the **Bluetooth** position (from off):

- **Switch / Switch 2 mode (default):** Press **Home** to power on.
- **Xbox Elite Series 2 mode:** Hold **X** (without **Y**) while powering on with **Home** (any **X** press without **Y** during the first 1.5 s after startup switches into Elite mode).
  - First time (or to pair a new host): hold **Pair** for ~1–2 s while in Elite mode, then pair **`8BitDo Ultimate 2 BT Xbox`** (`045e:0b05`) on your PC or Android device. *(Note: enabling the Pair button in mode 3 replaces the stock mode-1 Pair gate, which is unused by the U2BT slider.)*
  - Subsequent sessions: holding **X** + tapping **Home** automatically reconnects to the last paired Elite host.
  - Powering off and waking later with just **Home** returns to Switch mode.

### Host Compatibility

| Host | Status | Notes |
| --- | --- | --- |
| **Linux / Steam Input** | Verified | Full buttons, analog triggers, sticks, Guide, rumble, and all 4 paddles (`P1`–`P4`); automatic reconnect |
| **Android** | Verified | Full buttons, triggers, sticks, and paddles via Bluetooth Classic HID |
| **Switch / Switch 2** | Verified | Stock Switch mode (Home-only power-on) and Switch 2 wake unaffected |
| **iPadOS 15 (iPad Air 2)** | Known issue | Discovered in Bluetooth Settings, but pairing times out (*"pairing took too long"*) |
| **USB wired (in Elite mode) / macOS / newer iPadOS** | Untested | Stock mode 3 falls through to wired Switch mode on USB |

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
python3 tools/u2bt_ctrl_flash.py --fetch --execute
```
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
