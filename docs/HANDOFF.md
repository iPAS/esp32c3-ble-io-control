# Hand-off: esp32c3_ble_oc_controller → Linux

**27 December 2026 · from the macOS development machine**

This file is the starting point for the next agent or developer.
It replaces nothing: the original assignment is
[LuatOS-ESP32-C3-BLE-Open-Drain-Handoff.md](LuatOS-ESP32-C3-BLE-Open-Drain-Handoff.md),
current evidence is in [development_status.md](development_status.md), and
the task ledger is [../TASKS.md](../TASKS.md).
Read [../AGENTS.md](../AGENTS.md) before touching hardware.

## 1. What exists

ESP-IDF v6.1.1 firmware for a LuatOS CORE ESP32-C3 that drives one
open-drain output (IO04) from the Android app CircuitMagic BLE Controller
1.2.1 over the Nordic UART Service.
IO04 acts as a momentary button for an external device.

| Command | Action | Reply |
|---|---|---|
| `1` / `0` | Sink continuously / release | `OUT=ON` / `OUT=OFF` |
| `P` | One press, 300 ms | `OUT=PULSE`, then `OUT=OFF` |
| `3` | Three presses, 300 ms on / 300 ms off | `OUT=PULSE`, then `OUT=OFF` |
| `?` | Status | `OUT=…` |
| `T1250` / `T` | Set (NVS) / show threshold, mV | `THR=1250` |
| `A` | Read level on GPIO3 | `ADC=873` |
| `R` | Press, wait 1 s, measure; repeat until level ≥ threshold | `RUN …`, `STEP …`, `DONE`/`WRAP`/`LIMIT`/`TIME` |

`R` stops with `WRAP` when the level falls by more than 100 mV, which
means the target wrapped from its top step back to a low one.
Full protocol: [protocol.md](protocol.md).
Design: [architecture.md](architecture.md).

## 2. State at hand-off

| Item | State |
|---|---|
| Repository | Git, no remote, branch `master`; tree clean before this file |
| Host tests | PASS: parser 284 checks, controller 1696 checks (ASan/UBSan) |
| Build matrix | PASS: native, external, ledonly, selftest, encrypted, 0 warnings; 3 must-fail pin configs rejected |
| Firmware **on the board** | Commit `366a5bd` (`3` command). **The ADC run (`T`/`A`/`R`, `cd3c629`) is built but not flashed.** |
| BLE tests on the board | PASS 52/52 with `366a5bd`; `T`/`A`/`R` checks written, never run |
| Phone (CircuitMagic) | PASS: connect, `1`/`0`/`?`, `P`, `3`, disconnect during ON |
| Real target device | PASS: `P` turns it on (user report) |
| Electrical / scope | NOT TESTED: IO04 voltage, glitches at power-up/reset/flash |
| ADC wiring | NOT DONE: GPIO3 not connected; target's maximum level unknown |

## 3. Move the project

On the Mac, the repository has no remote.
Transfer it with a bundle plus the untracked backup:

```bash
cd ~/Downloads/emu-fire
git bundle create ~/emu-fire.bundle --all
tar czf ~/emu-fire-backups.tgz backups/
# copy both files to the Linux machine
```

On Linux:

```bash
git clone ~/emu-fire.bundle ~/emu-fire
cd ~/emu-fire && tar xzf ~/emu-fire-backups.tgz
sha256sum backups/flash_020000000020_20261224-013933.bin
# expect 33e8b1ecb5c69e67fa238efae39cfe5dd602e5b873927bdb75c7f3024222f37e
```

Do **not** copy `sdk/`, `build*/`, `venv/`, `sdkconfig` or
`.vscode/settings.json`.
They contain macOS binaries or Mac paths and are recreated below.
`backups/` holds the only copy of the board's original firmware
(a Rust esp-idf-svc app); keep it.

## 4. Set up Linux

Tested target: Ubuntu 24.04 (its `python3` is 3.12, which this ESP-IDF
release supports).
Everything installs inside the project.
If system packages are missing, list them for the user instead of using
sudo.

```bash
cd ~/emu-fire
# Needed system tools (ask the user to install if absent):
#   git python3 python3-venv cmake ninja-build libusb-1.0-0 bluez
for t in git python3 cmake ninja; do command -v $t || echo "missing $t"; done

mkdir -p sdk/pybin
ln -sf "$(command -v python3.12 || command -v python3)" sdk/pybin/python3
ln -sf "$(command -v python3.12 || command -v python3)" sdk/pybin/python
git clone --depth 1 --branch v6.1.1 --recurse-submodules \
    --shallow-submodules https://github.com/espressif/esp-idf.git sdk/esp-idf
git -C sdk/esp-idf rev-parse HEAD   # expect 051e4c4eb20346e043cdd47bc388fde75ff8af63
(cd sdk/esp-idf && PATH="$PWD/../pybin:$PATH" \
    IDF_TOOLS_PATH="$PWD/../.espressif" ./install.sh esp32c3)

source scripts/env.sh
idf.py --version                    # ESP-IDF v6.1.1

python3 -m venv venv
venv/bin/pip install bleak pyserial
```

Then verify the toolchain:

```bash
cmake -S test/host -B test/host/build -G Ninja && cmake --build test/host/build
ctest --test-dir test/host/build --output-on-failure
./scripts/build_matrix.sh           # all PASS, 0 warnings
./scripts/build.sh                  # creates sdkconfig from sdkconfig.defaults
```

VS Code (optional, ask first; it changes the user's editor setup):

```bash
code --install-extension espressif.esp-idf-extension
./scripts/vscode_setup.sh
```

## 5. Serial port on Linux

The board's CH343 (`1a86:55d3`) appears through `cdc_acm` as
`/dev/ttyACM*`.

```bash
lsusb | grep 1a86
ls -l /dev/serial/by-id/          # prefer this stable path
groups | grep -q dialout || echo "user not in dialout"
```

If the user is not in `dialout`, ask them to run
`sudo usermod -aG dialout $USER` and log in again.
Never guess between several boards; pass `-p` explicitly.
`brltty` on some Ubuntu versions grabs CH34x devices; if the port
disappears right after plugging in, ask the user about removing it.

## 6. Flashing: the macOS workaround may not be needed

On the Mac, host-to-board packets of 1 KB or more were corrupted
(troubleshooting.md), so `scripts/flash.sh` defaults to the ROM loader
with 256-byte blocks **on macOS only**.
On Linux it runs plain `idf.py flash` by default.

First flash on Linux, with the user's permission and **IO04 disconnected
from the target**:

```bash
source scripts/env.sh
PORT=/dev/serial/by-id/usb-1a86_USB_Single_Serial_XXXXXXXXXX-if00 # check name
python -m esptool --port "$PORT" flash-id      # read-only; expect 4MB
./scripts/flash.sh -p "$PORT"
```

If it fails with `0105` or `0107` checksum errors, a failed `idf.py flash`
has already erased the bootloader region, so the board won't boot.
The ROM loader in mask ROM always recovers; flash again with the safe path:

```bash
OC_SAFE_FLASH=1 ./scripts/flash.sh -p "$PORT"
```

Record which path worked in development_status.md.
The Mac's local `CONFIG_ESPTOOLPY_NO_STUB=y` was never part of
`sdkconfig.defaults` and does not carry over.

## 7. Next steps, in order

1. **Flash the current firmware** (`cd3c629` or later) as in section 6.
2. **Run the BLE acceptance test** from Linux (BlueZ):
   `venv/bin/python test/ble/ble_acceptance.py --port "$PORT"`.
   Expect all checks to pass, including the new `T`, `A` and `R` checks.
   With GPIO3 floating, `A` returns noise and `R` must still end with
   `LIMIT`, `WRAP` or `TIME` and leave the output OFF.
   Copy results to `docs/evidence/` and update development_status.md.
3. **Find out the target's level range** before wiring GPIO3.
   The ADC pin must stay within 0–3.3 V and is accurate up to ~2.5 V.
   Above that, fit a divider and set `OC_ADC_SCALE_NUM/DEN`
   (wiring.md).
   Board GND must be common with the target.
4. **Real-device run test:** `A` at each step level, then `T<mV>` and
   `R`.
   Check `DONE` at the right step, `WRAP` when starting near the top, and
   that `OC_RUN_SETTLE_MS` (1000 ms) covers the device's ~800 ms delay.
5. **Electrical checks** (testing.md section 4): IO04 voltage, scope for
   LOW glitches at power-up, reset, flashing and disconnect.
6. **Decisions for the user:** `OC_MAX_ON_MS`, the field security model
   (the default build is unauthenticated), whether `P` while ON should
   keep ending in OFF.

## 8. Things that will surprise you

- **CircuitMagic writes to the first writable characteristic it
  discovers.**
  The firmware deliberately does not call `ble_svc_gatt_init()`.
  Adding any other writable characteristic breaks the app
  (GATT error 19).
  A phone that bonded with older firmware should *Forget* the device once.
- **Opening the serial port resets the board** (CH343 auto-reset).
  `scripts/capture_log.py` and `scripts/live_log.py` keep DTR low so it
  boots normally.
  Expect any monitor to reboot the board.
- **IO04 is configured by hand** in `board_io.c` so it is never driven
  push-pull HIGH; do not "simplify" it to `gpio_config()`.
- **Replies are limited to 20 bytes** so they fit a default-MTU link;
  `oc_proto` host tests enforce this.
- **Under notify load**, status/step replies are dropped first; state
  changes and run results are always delivered, deferred if needed.
- `docs/development_status.md` and earlier docs quote Mac paths and
  versions; update them as you re-verify on Linux.

## 9. Key files

| Path | Purpose |
|---|---|
| `components/oc_proto/` | Command parser and reply formatting (pure C) |
| `components/oc_ctrl/oc_ctrl_core.c` | State machine: ON/OFF, pulses, bursts, run (pure C) |
| `components/oc_ctrl/oc_ctrl_task.c` | FreeRTOS owner task, NVS threshold, logs |
| `components/board_io/` | IO04 sequencing, LEDs, ADC, compile-time pin checks |
| `components/ble_nus/` | NimBLE NUS service, advertising, notifications |
| `main/Kconfig.projbuild` | All menuconfig options |
| `configs/*.defaults` | Build-matrix variants, including must-fail ones |
| `scripts/` | env, build, flash, monitor, matrix, logs, VS Code |
| `test/host/`, `test/ble/` | Host unit tests, BLE acceptance test |
