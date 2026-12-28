# Development status

Last updated 2026-12-29.
The tables below describe the macOS host unless a row says Linux.

## Environment

| Item | Value |
|---|---|
| Project path | `/Users/you/Downloads/emu-fire` |
| Host | macOS 26.3 (25D125), arm64 (the hand-off assumed Ubuntu 24.04) |
| ESP-IDF | v6.1.1, commit `051e4c4eb20346e043cdd47bc388fde75ff8af63`, in `sdk/esp-idf` |
| Tools | `sdk/.espressif`; gcc esp-15.2.0_20251204; Python 3.12.14; CMake 4.4.3; Ninja 1.13.2; esptool 5.7.0 |
| Activate | `source scripts/env.sh` |
| VS Code | espressif.esp-idf-extension 2.3.0; settings from `scripts/vscode_setup.sh` |
| BLE test host | bleak 3.1.0 in `venv/`, macOS CoreBluetooth |

## Board identification

| Item | Value |
|---|---|
| USB bridge | WCH CH343, `1a86:55d3` "USB Single Serial", serial XXXXXXXXXX |
| Port | `/dev/cu.usbmodemXXXXXXXXXX1` (only serial device connected) |
| Chip | ESP32-C3 (QFN32) revision v0.4, 40 MHz crystal |
| MAC | Wi-Fi `02:00:00:00:00:20`, BLE `02:00:00:00:00:22` |
| Flash | manufacturer 0x5e, device 0x4016, 4 MB |
| Previous firmware | Rust esp-idf-svc app on IDF v5.1.2, factory partition 4032 KB |
| Backup | `backups/flash_020000000020_20261224-013933.bin`, 4 MB, SHA-256 `33e8b1ecb5c69e67fa238efae39cfe5dd602e5b873927bdb75c7f3024222f37e`; first 64 KB re-read and matched |

eFuses were not changed and the whole flash was never erased.
One failed `idf.py flash` erased 0x0–0x5FFF before aborting.
The bootloader was rewritten successfully (troubleshooting.md).

## Effective configuration (native build)

```ini
CONFIG_ESPTOOLPY_FLASHMODE_DIO=y
CONFIG_ESPTOOLPY_FLASHSIZE="4MB"
CONFIG_FREERTOS_HZ=1000
CONFIG_BT_NIMBLE_ENABLED=y
CONFIG_BT_NIMBLE_MAX_CONNECTIONS=1
CONFIG_OC_OUTPUT_NATIVE_OD=y
CONFIG_OC_OUTPUT_GPIO=4
CONFIG_OC_OUTPUT_READBACK=y
CONFIG_OC_LED_STATE_GPIO=12
CONFIG_OC_LED_LINK_GPIO=13
CONFIG_OC_DEVICE_NAME="C3-OC-Control"
CONFIG_OC_PULSE_MS=300
CONFIG_OC_MAX_ON_MS=0
CONFIG_OC_CMD_QUEUE_LEN=8
CONFIG_OC_SECURITY_OPEN=y
# local sdkconfig only (this Mac): CONFIG_ESPTOOLPY_NO_STUB=y
```

The boot log confirms `SPI Mode: DIO` and `SPI Flash Size: 4MB`
(`docs/evidence/boot_log_native.txt`).

## Build sizes (commit c4d4c21)

| Variant | .bin bytes | Warnings |
|---|---|---|
| native | 496 848 | 0 |
| external | 496 512 | 0 |
| ledonly | 496 640 | 0 |
| encrypted (+max-ON, debug logs) | 497 984 | 0 |
| selftest | 159 424 | 0 |

Native: Flash code 340 026 B, flash data 71 896 B, DRAM 90 249 B (28.1 %).
The app partition is 1 MB, about 53 % free.
Free heap after start: 219 348 B.

## Checks

| Check | Result | Evidence |
|---|---|---|
| Host parser tests (4 commands × 4 line endings) | PASS | `ctest`: 81 checks |
| Invalid input (empty, NUL, 0x01, X, 10, 01, overflow…) | PASS | host + BLE |
| Mock clock and queue: restart, cancel, stale, disconnect under load | PASS | `ctest`: 88 checks, ASan/UBSan |
| Build matrix: native, external, LED-only (+ self-test, encrypted), DIO | PASS | `build_matrix.sh` |
| Pin conflict / reserved pin rejected at compile time | PASS | `build_matrix.sh` |
| Flash and boot (DIO, 4 MB) | PASS | `evidence/boot_log_native.txt` |
| Advertising `C3-OC-Control` + NUS UUID byte order | PASS | BLE discovery from macOS |
| RX/TX properties, TX read | PASS | BLE test |
| ON / OFF / STATUS, all line endings, both write types | PASS | BLE test |
| PULSE width (firmware timestamps) | PASS | 300–301 ms over 20 cycles |
| PULSE host-observed PULSE→OFF notify latency | PASS | 332 / 348 / 364 ms min / median / max |
| P then ON stays ON | PASS | BLE test |
| P then OFF releases immediately | PASS | BLE test |
| P then P releases 300 ms after 2nd P | PASS | 301 ms device-side |
| Query during pulse reports PULSE, no extension | PASS | BLE test |
| 60-write flood: pulse expires, state reply delivered | PASS | after fix 3f29ce4 (failed before it) |
| Disconnect during ON / PULSE releases (firmware) | PASS | serial: `ended: release`, `state -> OFF` |
| Reconnect starts OFF | PASS | TX read after reconnect |
| Soak: 20 cycles, 1020 checks, ~5 min | PASS | `evidence/ble_soak_*`; heap 219 348 → 219 332 B, min 219 036 B |
| GPIO readback LOW while sinking | PASS | `readback level=0 (commanded PULSE)` |
| Optional LED self-test on hardware | NOT TESTED | build only |
| D4/D5 physical LED behaviour | NOT TESTED | needs a person watching |
| IO04 voltage released / sinking (10 kΩ pull-up) | NOT TESTED | needs a meter |
| Scope: power-up, reset, flashing, disconnect glitches | NOT TESTED | needs a scope |
| Android CircuitMagic Terminal: connect, subscribe, `1`/`0`/`?` | PASS | `evidence/android_session2.log`: single bytes 31/30/3F, no line ending (after fix 8714a73) |
| Android: PULSE | PASS | `evidence/android_session2.log`: 6 pulses, 301–302 ms device-side |
| Android: disconnect while OFF releases and re-advertises | PASS | 02:46:52 `session 1 ended: release`, advertising |
| Android: disconnect during ON | PASS | 02:50:16 clean app disconnect: ON → OFF within 1 ms, re-advertised (firmware log; IO04 not measured) |
| Real device: `P` momentary press turns target device on | PASS | user report 2026-12-24 (IO04 wired to device) |
| `3` burst timing (BLE from Mac, firmware edges) | PASS | `evidence/ble_burst3_results.txt`: 301/300/300/300/300 ms, 52/52 |
| Firmware on the board | INFO | `dc5eca8` plus the `nus_tx` change (reports `dc5eca8-dirty`), flashed 2026-12-29 |
| Linux (Ubuntu 24.04): host tests | PASS | `ctest` 2026-12-29: parser 284, controller 1719, outbox 110 checks |
| Linux: build matrix | PASS | `build_matrix.sh` 2026-12-29: 5 variants, 0 warnings; 3 pin conflicts rejected |
| Linux: flash with plain `idf.py flash` | PASS | commit `203ea87`, hashes verified; the macOS workaround was not needed |
| Linux: BLE acceptance incl. `T` / `A` / `R` | PASS | `evidence/ble_linux_results.txt`: 67/67, GPIO3 floating |
| Run result deferred and delivered when BLE buffers are full | PASS | `evidence/ble_linux_stress30.log`, commit `203ea87`; the 16-entry FIFO that replaced that code is host-tested, no deferral seen on the board since |
| Run result kept when a command arrives as the run ends | NOT TESTED on hardware | host test only (`test_ctrl.c`) |
| Flood of 60 unacknowledged writes per burst | PASS | `evidence/ble_flood_after_fix_results.txt`: 3/3; failed before the `nus_tx` task |
| Linux: BLE acceptance with the `nus_tx` task | PASS | `evidence/ble_linux_tx_task_results.txt`: 67/67 after 2 connection retries |
| `R` disabled by default (`OC_RUN_ENABLE`) | NOT TESTED on hardware | host test (`test_ctrl.c`) and builds; the board still runs a build that accepts `R` |
| `R` on the real device (ADC wired) | NOT TESTED | on hold 2026-12-29: ADC input needs protection; GPIO3 not wired |
| `3` from the app | PASS | user report 2026-12-24 ("all things done correctly"); no serial log |
| Android: all app buttons, `nus_tx` firmware | PASS | user report 2026-12-29; no serial log, button list not recorded |
| Android: D4/D5 seen by user | NOT TESTED | user reported "worked"; LED identity not recorded |
| Encrypted build pairing with the app | NOT TESTED | build only |
| External-transistor mode on hardware | NOT TESTED | build only; needs the circuit |

Release-level readback during OFF reads 0 because IO04 has no pull-up
fitted yet (floating input).
It is not evidence of the electrical state.

## BLE flood blocked the output task (fixed)

With 60 back-to-back unacknowledged writes per burst, the controller ran
out of ACL buffers and each notification waited for the 2000 ms
`NIMBLE_VHCI_TIMEOUT_MS` in `esp_nimble_hci.c`.
Notifications were sent from the `oc_ctrl` task, so it could not release
IO04: with commit `203ea87` a 300 ms press lasted 2017 ms
(`evidence/ble_flood_before_fix.log`).
Now only the `nus_tx` task sends (architecture.md).
Under the same flood, 25 of 25 presses lasted 300-301 ms.

A disconnect from Linux reaches the board about 2 s after the call, with or
without a flood.
That delay is on the computer side.

## Android finding (fixed)

CircuitMagic BLE Controller 1.2.1 writes to the first writable
characteristic it discovers.
NimBLE's GATT service exposed Client Supported Features (0x2B29) as
read/write, so commands went there.
The firmware never saw them, and the third write failed with Android
GATT error 19 (ATT 0x13).
Commit 8714a73 drops that service; NUS RX is now the only writable
characteristic.
A phone that bonded with the board's previous firmware should forget the
pairing once (troubleshooting.md).

## Remaining actions

1. Bench wiring (wiring.md): 10 kΩ from 3.3 V to IO04, meter or scope to
   GND.
   Run the manual table in testing.md, then update the NOT TESTED rows.
2. Flash the self-test build and confirm LED identity (D4 right of USB-C,
   D5 left).
3. On hold: `R` on the real device, until the ADC input has protection.
4. Before field use: authorization and enrollment (protocol.md), and
   choose `OC_MAX_ON_MS`.
5. Optional: find why ≥1 KB serial writes fail (direct port, cable, WCH
   driver).

## Resume commands

```bash
cd /Users/you/Downloads/emu-fire
source scripts/env.sh                      # sets PORT if one board is attached
ctest --test-dir test/host/build --output-on-failure
./scripts/build.sh && ./scripts/flash.sh -p "$PORT"
./scripts/monitor.sh -p "$PORT"            # Ctrl+] to exit
venv/bin/python test/ble/ble_acceptance.py --port "$PORT"
```
