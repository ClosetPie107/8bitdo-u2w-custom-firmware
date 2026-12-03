# 8BitDo Ultimate 2 — Custom Firmware

Unofficial open-source custom firmware patches for **8BitDo Ultimate 2** hardware targets (note that the *Ultimate 2 Wireless* and *Ultimate 2 Bluetooth* are completely different hardware platforms):

| Hardware Target | Layout / Model | What Gets Flashed | Flasher | Guide |
| --- | --- | --- | --- | --- |
| **Ultimate 2 Wireless** (`PID 0x6012`, stock v1.10) | **Xbox** layout (A/B/X/Y) | **Controller** (Telink TLSR8258) | `tools/flash.py` | **This README** (below) |
| **Ultimate 2 Bluetooth** (`PID 0x600f`, stock v2.01) | **Switch** layout (B/A/Y/X) | **Controller** (Yichip YC3121-L) | `tools/u2bt_ctrl_flash.py` | **[U2BT_CONTROLLER.md](U2BT_CONTROLLER.md)** |
| **Ultimate 2 Bluetooth** (`PID 0x6011`, stock v1.03) | **Switch** layout (B/A/Y/X) | **2.4G USB Receiver** (JieLi BR22) | `tools/u2bt_flash.py` | **[U2BT_DONGLE.md](U2BT_DONGLE.md)** |

> [!NOTE]
> All flashers verify hardware identity (`CMD_IDENTIFY` logical PID + bootloader checks) before erasing anything and will abort early if you accidentally run the wrong tool on the wrong controller or receiver.

---

## Ultimate 2 Wireless Controller (Telink TLSR8258, v1.10)

Unofficial open-source Telink TLSR8258 firmware patches for the **8BitDo Ultimate 2 Wireless** (`VID 0x2DC8`, `PID 0x6012`, stock firmware **v1.10**), adding native **Nintendo Switch 2 Pro Controller BLE** support, **4 universal Bluetooth device slots**, an **Xbox BLE mode** (Xbox Series X|S for native Windows XInput by default, or Xbox Elite Series 2 with separate paddles), **wired USB Nintendo Switch modes** (Pro Controller 2 on Switch 2, or Switch 1 Pro Controller with the Switch 1 build) with automatic console detection, and **persistent Bluetooth/2.4G/wired mode memory** while keeping stock 8BitDo Bluetooth, 2.4G dongle, and USB modes intact.

> [!WARNING]
> **Flashing custom firmware carries risk.**
> - This is an **unofficial**, community-made modification with **no warranty** of any kind.
> - Flashing the wrong controller model or interrupting power/USB mid-write can **brick** your controller.
> - **Supported hardware ONLY:** **8BitDo Ultimate 2 Wireless** (Xbox layout, logical PID `0x6012`) running **stock firmware v1.10**.
> - **Do NOT flash** this onto the *Ultimate 2 Bluetooth* (Switch layout), *Ultimate 2C*, or any other controller/version.
> - No proprietary 8BitDo firmware binaries are distributed in this repository. The flasher patches your own stock v1.10 firmware in memory and saves a local backup first.

## Features

- **Native Nintendo Switch 2 BLE Pro Controller emulation:**
  - BLE 5.0 CSA #2 channel selection, 2M PHY, and **5 ms (200 Hz)** polling interval
  - Full Switch 2 pairing (`0x15` handshake + LTK encryption) with **dual-sector flash bond persistence**
  - **Wake Switch 2 from sleep** with the Home button
  - **6-axis IMU / gyro & accelerometer** (Switch 2 native 40-byte `0x09` motion packing + fixed-point quaternion integration)
  - **Vibration / rumble:** both in-game streaming HD Rumble 2 (handle `0x0012`) and system UI vibration presets (`0x0A/02` connect buzz, vibration toggle, Search for Controllers)
  - **Rear paddles mapped to GL / GR** (Nintendo Pro Controller 2 grip buttons)
  - **Square (Map) button mapped to Capture** (screenshots / video clips on Switch 2)
  - **Battery level reporting** and stock front profile LED behavior
- **Wired USB Nintendo Switch modes (details under **Wired USB** below):**
  - **Switch 2 build:** wired **Pro Controller 2** (`057e:2069`) with pairing over the cable, HD rumble and 6-axis motion; the wired bond carries over to Bluetooth
  - **Switch 1 build:** wired **Switch 1 Pro Controller** (`057e:2009`) with rumble and 6-axis IMU, verified on an original Switch and a Switch 2
  - The last wired mode (XInput / D-Input / Switch) is remembered, and a plain plug-in into a Switch console is detected automatically
- **Linux / Steam Input Bluetooth PnP ID fix:**
  - Fixes stock v1.10's invalid BLE PnP ID Vendor Source byte (`0x12` → `0x02`) so Linux BlueZ properly exposes `2dc8:6012`, allowing Steam's `udev` rules (`60-steam-input.rules`) to grant `hidraw` access for native Steam Input gyro and all 4 extra buttons (`L4`, `R4`, `PL`, `PR`) over Bluetooth
- **Xbox BLE mode (`Xbox Wireless Controller`), chosen when flashing with `--xbox`:**
  - **`--xbox series` (default, broadest compatibility): Xbox Series X|S (`045e:0b13`).** Native **XInput on Windows** over Bluetooth (Xbox app / Game Pass and other XInput-only games, no dongle needed), with rumble and battery level, and a standard Xbox controller on macOS/iOS/iPadOS, Linux and Steam without extra setup. The **Square (Map)** button is the Xbox **Share** button (Game Bar / Steam screenshots). Its report has no paddle or motion fields, so assign the rear paddles to other buttons with the controller's paddle mapping (hold a paddle + a button, then press Square). Descriptor based on [Mystfit/ESP32-BLE-CompositeHID](https://github.com/Mystfit/ESP32-BLE-CompositeHID).
  - **`--xbox elite`: Xbox Elite Series 2, BLE firmware 5.13+ (`045e:0b22`)**, for **Windows and Linux** with separate paddles. Native **XInput on Windows** (all buttons, rumble) like `series`, and on Linux Steam shows **all 4 independent paddles (`P1`–`P4`)** and rumble through Steam's own `udev` rules, no extra rule needed. Its report map declares the same fields as the genuine controller (sticks, `Brake`/`Accelerator` triggers, sparse buttons, profile byte, paddle nibble). XInput itself has no paddle buttons, so on Windows only Steam sees the paddles: with Steam's **Xbox Extended Feature Support** driver installed (Steam → Settings → Controller), Steam shows it as an *Xbox One Elite 2 Controller* with `P1`–`P4`. Without that driver it still works in Steam as a regular Xbox controller, just without the paddles. For other games, assign the paddles with the paddle mapping. Buttons, sticks, triggers and rumble verified on Windows XInput; paddles verified in Windows Steam and, with rumble, in Linux Steam.
  - **`--xbox elite-legacy`: Xbox Elite Series 2, older BLE firmware (`045e:0b05`)**, for **macOS/iOS/iPadOS/tvOS and Linux** with separate paddles, using the [8bitdo-ultimate-toolkit](https://github.com/craigmdennis/8bitdo-ultimate-toolkit/blob/u2w-xbox-rumble/u2w_xbox/README.md) report format. Exposes **rumble** (Apple Core Haptics quadratic and SDL linear scaling), **battery level** and **all 4 independent paddles (`P1`–`P4`)** to apps using Apple's GameController framework and to Steam/SDL (verified on macOS/tvOS, iPadOS 15 and Linux Steam with the `udev` rule below), and keeps live 6-axis IMU bytes in the 39-byte raw HID report tail (`bytes 23–34`) for raw-HID-aware apps. On Windows this identity is a generic HID gamepad (no XInput); use `elite` there.
  - Holding a rear paddle and pressing **Square** clears that paddle's mapping (stock 8BitDo behavior), so avoid pressing Share / Capture while holding a paddle.
- **Which Bluetooth mode to use:**

  | Host | Recommended | Notes |
  | --- | --- | --- |
  | Windows | Xbox mode, default `--xbox series` | Native XInput (Xbox app / Game Pass games), rumble, Share. `--xbox elite` is also native XInput and adds the paddles in Steam (needs Steam's Xbox Extended Feature Support driver). For Steam games, Stock 8BitDo mode also works and adds gyro and the 4 extra buttons (it is not XInput, so non-Steam games won't see it as an Xbox controller). |
  | Linux / Steam Deck | Stock 8BitDo mode, or Xbox mode (`--xbox elite` for separate paddles) | Stock mode: Steam Input gets gyro and all 4 extra buttons (see the PnP ID fix above). `--xbox elite`: Steam shows the paddles as P1–P4 with Steam's own `udev` rules. `--xbox elite-legacy` also shows P1–P4 once Steam may read the raw HID device; install [`tools/udev/61-u2w-xbox-elite.rules`](tools/udev/61-u2w-xbox-elite.rules) for it (Steam's rules only cover the real Elite 2's `045e:0b22`), see below. The default `--xbox series` works too (`hid-microsoft`, rumble, Steam) but has no paddle fields. |
  | macOS / iOS / iPadOS / tvOS | Xbox mode, `--xbox elite-legacy` for separate paddles | Separate paddles P1–P4 and rumble via GameController. With the default `series` identity it is a standard Xbox controller (no paddles). On iPadOS 15 the paddles work in apps (verified with Steam Link) but are not listed in Settings → Game Controller, because iPadOS 15 marks them non-remappable. `elite` is untested on Apple platforms. For Steam games on macOS, Stock 8BitDo mode should also work (untested). |
  | Switch 2 | Switch 2 mode | |

  Linux paddle access for `--xbox elite-legacy`:
  ```bash
  sudo cp tools/udev/61-u2w-xbox-elite.rules /etc/udev/rules.d/
  sudo udevadm control --reload && sudo udevadm trigger
  ```
  Then reconnect the controller and restart Steam.

  **xpadneo:** some gaming distros (e.g. Nobara) ship the third-party `xpadneo` driver. With it, non-Steam games may see shifted buttons in all Xbox modes, because xpadneo recognizes Microsoft descriptors by their exact byte layout. Steam is unaffected (it reads the raw reports directly). Use Stock 8BitDo mode, or the kernel's `hid-microsoft` driver instead of xpadneo. *(Based on xpadneo's source; not hardware-tested.)*

- **4 Universal Bluetooth device slots (saved in flash across power cycles):**
  - Each D-pad direction (**Up**, **Down**, **Left**, **Right**) is an independent device slot with its own **BLE mode**, **MAC address**, and **pairing bond** (including isolated Switch 2 bonds so you can even pair multiple Switch 2 consoles).
  - **Factory defaults:** `Up` = Stock 8BitDo, `Down` = Stock 8BitDo, `Left` = Xbox, `Right` = Switch 2.
  - **Bluetooth (BT switch, from off):**
    - `Home` → Reconnect to the **last-used** slot
    - `Home + Up / Down / Left / Right` → **Recall** that slot in whatever BLE mode is saved to it
    - `D-pad + B / X / Y + Home` → **Assign** that slot's BLE mode (`B` = Stock 8BitDo, `X` = Xbox, `Y` = Switch 2). If the mode changed, that slot gets a fresh MAC identity and its old bond is cleared so you can press **Pair** cleanly.
    - `Home + B / X / Y` (no D-pad) → Jump to the **last-used slot** of that mode (or reassign the active slot if no slot uses it)
  - **2.4G Dongle (2.4G switch, from off):**
    - `Home + B` → **DInput** (saved)
    - `Home + X` → **XInput** (saved)
    - `Home + Y` → **Switch** (saved)
    - `Home` → **Last used** 2.4G mode (defaults to XInput)
  - **Wired USB (cold boot or hot-plug):** the controller **remembers the last wired mode** you picked and uses it on a plain plug-in (default XInput).
    - Hold **`X`** while plugging in USB → **XInput** (`2dc8:310b`, stock), saved
    - Hold **`B`** while plugging in USB → **D-Input** (`2dc8:6012`, 34-byte 250 Hz reports with live 6-axis gyro, `L4`/`R4`/`PL`/`PR`, and Report ID `0x05` rumble), saved
    - Hold **`Y`** while plugging in USB → **wired Nintendo Switch controller**, saved:
      - **Switch 2 build:** **Pro Controller 2** (`057e:2069`). The console pairs over the cable just like with a real Pro Controller 2: buttons, sticks, HD rumble and 6-axis motion (30-byte compact motion at 250 Hz). Works with the rear switch on BT or 2.4G. After unplugging, the controller reconnects to that Switch 2 over Bluetooth without re-pairing, using the last-used Switch 2 Bluetooth slot. *A wired pairing stores its bond in that Switch 2 Bluetooth slot, replacing any bond there from a different Switch 2.* Switch 2 consoles only; use the Switch 1 build for an original Switch.
      - **Switch 1 build:** **Switch 1 Pro Controller** (`057e:2009`, USB handshake, 0x30 full reports with 6-axis IMU and rumble). Verified on an original Switch, a Switch 2, and with Linux `hid-nintendo` / Steam.
    - **Automatic console detection:** with XInput saved, a plain plug-in starts as XInput and waits about 1 s for the host to talk to it (a PC XInput driver sends an LED command). If nothing arrives, it re-enumerates as the build's Switch controller for about 3 s, alternating up to 10 times before settling on XInput. Plugging into a Switch therefore just works without holding anything. On hosts without an XInput driver (e.g. macOS) this can cause a few seconds of reconnects; pick D-Input (`B`) there, which is never probed.
    - Wired gyro works with the rear switch in **either position** (BT or 2.4G).
- **Optional Switch 1 Pro BLE HOGP build (`dist/u2w-v1.10-switch1.patch.json`):**
  - Replaces the Switch 2 BLE slot mode (`Home + Y` / `Right`) with a **Switch 1 Pro Controller BLE HOGP (`057e:2009`)** emulation for macOS / PC / Linux hosts that expect Switch 1 Pro over BLE (keeps Stock 8BitDo, Xbox Elite BLE, 4 universal slots, and wired D-Input).
  - Flash with `python3 tools/flash.py --variant switch1 --execute` (combinable with `--xbox`; or build with `python3 patches/u2w/build.py --variant switch1 ...`).
  - *Note:* Because the TLSR8258 is BLE-only (no Bluetooth Classic BR/EDR), the Bluetooth side of this variant is for **BLE-capable hosts (macOS / Linux / PC)**—not real Nintendo Switch 1 consoles. Its wired **Hold `Y`** mode is a USB Switch 1 Pro Controller.
  - *PC hosts:* Steam, SDL apps and Chromium-based browsers drive the Switch Pro protocol themselves and may switch the IMU off (subcommand `0x40`); motion then stays off until an app turns it back on.

> [!NOTE]
> **Why Switch 2 Bluetooth only (no Switch 1 Bluetooth)?**
> This is a hardware limitation: the Ultimate 2 Wireless uses a **Telink TLSR8258** radio SoC, which supports **Bluetooth Low Energy (BLE) only** and has no Bluetooth Classic (BR/EDR) hardware. Nintendo Switch 1 controllers communicate over Bluetooth Classic, whereas Nintendo Switch 2 moved to BLE. For Switch 1, use the controller's **2.4G USB dongle** (`Home + Y` Switch mode) or a wired USB connection (Hold **`Y`** while plugging in with the Switch 1 build).

## Prerequisites

1. **Update your Ultimate 2 Wireless to stock v1.10** using 8BitDo's official Ultimate Software / Firmware Updater before starting.
2. **Python 3.10+** and **`hidapi`**:
   ```bash
   pip install hidapi
   ```
   *(On Linux, you may need `sudo` or a `udev` rule granting access to `2dc8:3208`.)*
3. **No compiler needed to flash:** `dist/u2w-v1.10-switch2.patch.json` contains only the original compiled TC32 patch sections (~13 KB, zero 8BitDo bytes).

## Flashing Instructions

### 1. Enter USB Boot Mode
1. Unplug the controller and turn it **off** (hold **Home** until LEDs turn off).
2. Hold **LB + RB** together.
3. While holding both bumpers, plug the controller into your PC via **USB**.
4. Release the bumpers. The controller enumerates as `2dc8:3208` (`lsusb` on Linux).

### 2. Dry-Run First (Read-Only)
```bash
python3 tools/flash.py
```
*(Use `sudo python3 tools/flash.py` on Linux if `/dev/hidraw*` requires root.)*

This will:
- Verify the device is an **Ultimate 2 Wireless** (`PID 0x6012`) running **stock v1.10** (`SHA-256 43d8cd22...`).
- Automatically save a local backup of your stock v1.10 app to `backups/u2w-stock-v1.10.image.bin`.
- Apply `dist/u2w-v1.10-switch2.patch.json` in memory, verify all safety invariants (RISC-V peer byte-identical, CRC-32 + checksum valid), and print which flash sectors would change without writing anything.

### 3. Flash the Controller
```bash
python3 tools/flash.py --execute                        # Switch 2 + Xbox Series X|S (defaults, broadest compatibility)
python3 tools/flash.py --xbox elite --execute           # Xbox Elite Series 2 (0b22): Windows XInput + Windows/Linux Steam paddles
python3 tools/flash.py --xbox elite-legacy --execute    # Xbox Elite Series 2 (0b05): Apple paddles + Linux Steam (udev rule)
python3 tools/flash.py --variant switch1 --execute      # Switch 1 Pro BLE HOGP & wired (combinable with --xbox)
```
The flasher prints which `--variant` and `--xbox` choices it applied; see **Xbox BLE mode** and **Optional Switch 1 Pro BLE HOGP build** under Features. To switch `--xbox` later (or after an upgrade that changes the advertised name), flash again with the desired choice and re-pair the Xbox slot (Windows and Linux cache the controller's identity and report map, so remove the old pairing first; macOS also caches the HID product name per Bluetooth address, so reassign the slot with `D-pad + X + Home` to get a fresh MAC if apps still show an older name). On Linux the first connection after pairing can show up as `0000:0000` with generic axes; turn the controller off and on once.
Wait ~15–25 seconds until you see `SUCCESS: ... sector(s) flashed and verified`. Header sector `0x5000` is always programmed last, and every sector is read back and verified immediately after writing.

### 4. Power-Cycle & Pair
1. Unplug USB and slide the rear switch to **BT**.
2. Hold **Home** to power off if needed, then pick a slot:
   - **Switch 2:** power on with **Home + Right** (or **Home + Y**), open **Controllers → Change Grip/Order** on Switch 2, and hold **Pair** until it pairs. *(If upgrading from an older version without universal slots, a one-time Switch 2 re-pair is needed because Switch 2 now uses its own slot MAC.)*
   - **PC / Steam Deck (Stock 8BitDo):** power on with **Home + Up** or **Home + Down** (or **Home + B**), then hold **Pair**.
   - **Xbox BLE (any `--xbox` choice):** power on with **Home + Left** (or **Home + X**), then hold **Pair** (`Xbox Wireless Controller`).
3. Once paired, pressing **Home** reconnects to the last-used slot (and wakes Switch 2), or **Home + D-pad** switches directly to any saved slot.

## Upgrading or Restoring Stock v1.10

- **Upgrade to a newer patch** (when already running this custom firmware):
  ```bash
  python3 tools/flash.py --base backups/u2w-stock-v1.10.image.bin --execute
  ```
  Always use `tools/` from the same checkout as `dist/`: newer patches can add sections (e.g. the switch2 `.cave_tail` at `0x286b0`) that older copies of the flasher reject.
- **Restore exact stock v1.10:**
  ```bash
  python3 tools/flash.py --restore backups/u2w-stock-v1.10.image.bin --execute
  ```
  Restoring stock v1.10 replaces the application region `[0x5000, 0x28800)` while leaving the separate flash sectors (`0x2b000`/`0x2c000`) used for Switch 2 bond and mode memory untouched. You can also re-flash stock firmware at any time using 8BitDo's official firmware updater while in `LB + RB + USB` boot mode.
- **Optional full 512 KiB flash dump (read-only):**
  ```bash
  python3 tools/u2w_read_flash.py --boot --start 0 --length 0x80000 -o backups/u2w-full-512k.bin
  ```
  *(Saved with owner-only `0600` permissions since full flash dumps contain device MAC/bond data.)*

## Building from Source (Developers)

Requires the Telink `tc32-elf-gcc` toolchain (on `PATH`, at `~/.local/opt/tc32/bin`, or via `TC32_BIN=/path/to/tc32/bin`) and a local copy of your stock v1.10 app (`backups/u2w-stock-v1.10.image.bin` or `u2w-1.10.dat`):

```bash
# Run host unit tests (exercises C protocol, GATT, CSA #2, PHY, and Elite code directly)
cc -std=gnu99 -Wall -Wextra -Werror -DHOST_TEST \
    patches/u2w/csa2.c patches/u2w/s2_gatt.c patches/u2w/s2_proto.c patches/u2w/test_s2_proto.c -o /tmp/test_s2_proto
/tmp/test_s2_proto
cc -std=gnu99 -Wall -Wextra -Werror -DHOST_TEST \
    patches/u2w/elite.c patches/u2w/test_elite.c -o /tmp/test_elite
/tmp/test_elite
for xbox in "-DELITE_SERIES" "-DELITE_SERIES -DELITE_MODERN"; do
  cc -std=gnu99 -Wall -Wextra -Werror -DHOST_TEST $xbox \
      patches/u2w/elite.c patches/u2w/test_elite_xbox.c -o /tmp/test_elite_xbox && /tmp/test_elite_xbox
done
python3 patches/u2w/test_csa2.py

# Build a patched image (Xbox Elite 0b05 identity by default; add --xbox-series for Series X|S or --xbox-modern for Elite 0b22)
python3 patches/u2w/build.py --base backups/u2w-stock-v1.10.image.bin --variant switch2

# Regenerate dist/ with all --xbox choices (builds each, replays and verifies each)
python3 patches/u2w/export_dist.py --base backups/u2w-stock-v1.10.image.bin \
    --variant switch2 --out dist/u2w-v1.10-switch2.patch.json

# Optional Switch 1 Pro BLE HOGP variant
cc -std=gnu99 -Wall -Wextra -Werror -DHOST_TEST -DSW1_MODE \
    patches/u2w/csa2.c patches/u2w/sw1_gatt.c patches/u2w/sw1_proto.c patches/u2w/test_sw1_proto.c -o /tmp/test_sw1_proto
/tmp/test_sw1_proto
python3 patches/u2w/export_dist.py --base backups/u2w-stock-v1.10.image.bin \
    --variant switch1 --out dist/u2w-v1.10-switch1.patch.json
```

Switch 2 GATT declaration values share UUID bytes with their value attributes.
Keep those UUID pointers word-aligned for the stock ATT lookup. When changing
this layout, verify uncached Find Information, Read By Type (`0x2803` and a
128-bit characteristic UUID), and a direct declaration read on hardware.

## License

MIT — see [LICENSE](LICENSE).

## Credits & References

### 8BitDo Firmware, Bootloader & Flashing
- [craigmdennis/8bitdo-ultimate-toolkit](https://github.com/craigmdennis/8bitdo-ultimate-toolkit/blob/u2w-xbox-rumble/u2w_xbox/README.md) — Xbox Elite Series 2 (`045e:0b05`) BLE identity, 39-byte HID report layout, paddle mapping, and Core Haptics / SDL rumble scaling reference
- [Mystfit/ESP32-BLE-CompositeHID](https://github.com/Mystfit/ESP32-BLE-CompositeHID) — Xbox Series X|S (model 1914, `045e:0b13`) BLE HID descriptor and 16-byte report used by `--xbox series`; [WikDra/esp32-hid-gamepad-bridge](https://github.com/WikDra/esp32-hid-gamepad-bridge) and [lemmingDev/ESP32-BLE-Gamepad](https://github.com/lemmingDev/ESP32-BLE-Gamepad) — Windows `xinputhid` BLE PID allowlist (`0b13`, `0b20`–`0b27`)
- [sibwase/8BitDo-U2W-Enhanced](https://github.com/sibwase/8BitDo-U2W-Enhanced) (PR #6 by Sultan Mahmudov) — Switch 1 Pro Controller BLE HOGP (`057e:2009`) emulation (`sw1_gatt.c`, `sw1_proto.c`, `test_sw1_proto.c`) adapted as `--variant switch1`
- [Crazyawk/8bitdo-ultimate2c-macos-rumble](https://github.com/Crazyawk/8bitdo-ultimate2c-macos-rumble) — Field-tested Telink `0x3208` boot-mode backup and flashing protocol (HID report ID `5`, class-`05` read/erase/write/reset framing)
- [ascendedent/8bitdo-Linux-Software](https://github.com/ascendedent/8bitdo-Linux-Software) — Ultimate 2 protocol framing, device IDs, and report-`81` / `0x0005` firmware notes
- [crackheadakira/8BitDoRetroKeyboardFlasher](https://github.com/crackheadakira/8BitDoRetroKeyboardFlasher) — 8BitDo Telink HID firmware flashing precedent
- [aeromodes/8cryptdo](https://github.com/aeromodes/8cryptdo) — 8BitDo `.dat` firmware container encryption/decryption reference
- [fwupd/fwupd (`plugins/ebitdo`)](https://github.com/fwupd/fwupd/tree/main/plugins/ebitdo) & [fwupd/8bitdo-firmware](https://github.com/fwupd/8bitdo-firmware) — Legacy 8BitDo HID firmware format and archive reference
- The FCC internal photos show the **Telink TLSR8258** (QFN48). [FCC ID `2AOWF-24GULT2` internal photos](https://fccid.io/2AOWF24GULT2/Internal-Photos/Internal-Photos-8068309)
- The stock v1.09 and v1.10 peer firmware points to **WCH CH32X035**. Both images handle the fourth UART at `0x40004c00` on IRQ 43, which matches CH32X035. WCH's CH32V20x SDK assigns that UART to IRQ 61 or 66, depending on the variant. Biase-d also reported reading CH32X035 on their unit. [CH32X035 SDK](https://github.com/openwch/ch32x035/blob/main/EVT/EXAM/SRC/Peripheral/inc/ch32x035.h) · [CH32V20x SDK](https://github.com/openwch/ch32v20x/blob/main/EVT/EXAM/SRC/Peripheral/inc/ch32v20x.h) · [Biase-d's report](https://gist.github.com/barraIhsan/783a82bcf32bed896c85d27dbb8018a5?permalink_comment_id=6490288)
- [libsdl-org/SDL](https://github.com/libsdl-org/SDL) (`SDL_hidapi_8bitdo.c`) — 8BitDo Ultimate 2 Wireless IMU axis orientation and scale reference

### Telink TLSR8258 & TC32 Tooling
- [Telink Platform SDK Handbook](https://doc.telink-semi.cn/doc/en/software/res/sdk/driver/platform_sdk_handbook_en/) & [telink-semi/tc_ble_single_sdk](https://github.com/telink-semi/tc_ble_single_sdk) — `TLNK` image layout, flash/OTA flow, and BLE stack conventions
- [flyskywhy/tc32](https://github.com/flyskywhy/tc32) — Prebuilt `tc32-elf-*` GCC toolchain binaries
- [rgov/Ghidra_TELink_TC32](https://github.com/rgov/Ghidra_TELink_TC32) & [HackSucks/OpenTC32](https://github.com/HackSucks/OpenTC32) — TC32 Ghidra disassembly/decompilation tooling

### Switch 2 BLE Protocol & Motion
- [ndeadly/switch2_controller_research](https://github.com/ndeadly/switch2_controller_research) — Switch 2 BLE GATT layout, pairing handshake, commands, and rumble captures
- [novakpetya/linux-switch2](https://github.com/novakpetya/linux-switch2) — Switch 2 native 40-byte `0x09` motion decoding, 30-byte USB compact motion and its projective quaternion codec, quaternion smallest-three format, and calibration layout
- [ndeadly/switch2_controller_research](https://github.com/ndeadly/switch2_controller_research) USB captures — wired Pro Controller 2 enumeration, vendor requests and bulk command channel
- [espp Switch 2 Pro BLE documentation](https://esp-cpp.github.io/espp/ble/switch2_pro.html) — Device-side Switch 2 BLE reference
- [Reverse Engineering the Switch 2 Pro Controller's Bluetooth Protocol](https://leonsnotes.ca/2026/04/04/reverse-engineering-the-switch-2-pro-controllers-bluetooth-protocol/) — Protocol analysis notes
