# Troubleshooting

## `idf.py flash` fails: "0105: The format of the received message is invalid"

Seen on the development Mac: macOS 26.3, Apple CDC driver
(`/dev/cu.usbmodem…`), CH343 `1a86:55d3`, connected through a USB hub.

Symptoms:

- `Uploading stub flasher... Failed to write to target RAM (0107: Checksum error)`.
- With `--no-stub`: the region is erased, then
  `Failed to write to target flash after seq 0 (0105 …)`.
- Reads (chip ID, flash ID, `read-flash`) work.

Host-to-board packets of 1 KB or more get corrupted.
256-byte packets work at 115200 and 460800 baud.
Splitting each packet into 64-byte serial writes did not help.

> [!WARNING]
> A failed `idf.py flash` has already **erased** the bootloader region,
> so the board will not boot.
> The ROM download mode is in mask ROM and always recovers.
> Just reflash.

Fix used by this project:

```bash
./scripts/flash.sh -p "$PORT"     # ROM loader, 256-byte blocks (default on macOS)
OC_FLASH_BLOCK=0x40 ./scripts/flash.sh   # even smaller blocks if needed
OC_SAFE_FLASH=0 ./scripts/flash.sh       # plain idf.py flash (Linux, other hosts)
```

The local `sdkconfig` on this Mac also has `CONFIG_ESPTOOLPY_NO_STUB=y`.
It is not in `sdkconfig.defaults`.

Things to try for a real fix: connect the board directly to the Mac
instead of through the hub, try another cable, or use WCH's macOS CH34x
driver (`/dev/cu.wchusbserial…`).
Installing the driver is a system change and was not done.

## Opening the serial port resets the board

The CH343's RTS/DTR lines drive EN/GPIO9 through the auto-reset circuit.
macOS toggles them when the port opens.
`scripts/capture_log.py` and the BLE test release DTR, so GPIO9 stays
HIGH and the board boots normally.
Expect a reset whenever a monitor attaches.

## Board not found over BLE

- Check the boot log for `ble_nus: advertising as "C3-OC-Control"`.
- Only one central can connect.
  Disconnect other phones or computers (macOS keeps CoreBluetooth links
  briefly after a script exits).
- Self-test builds (`CONFIG_OC_SELF_TEST`) do not start BLE.

## App shows `UNKNOWN_GATT_ERROR (19)`, board logs no `RX`

The app is writing to a characteristic other than NUS RX.
CircuitMagic picks the first writable one, so the firmware must expose
no other writable characteristic (no `ble_svc_gatt_init()`).
If the phone was paired with this board before, open Android Bluetooth
settings, choose **Forget** for C3-OC-Control, and toggle Bluetooth, so
the app rediscovers the services.

## `ERR=UNKNOWN` for every button

The app is sending extra bytes.
Check the hex dump in the serial log (`RX n byte(s): …`) and the button
settings: text mode, exact characters, line ending.

## Replies missing under heavy traffic

Status replies are skipped when NimBLE buffers run low.
Run results and faults are retried until sent.
State changes are too, if necessary as the then-current state.
Read TX for the authoritative state.

## `phy_init: failed to load RF calibration data` on first boot

Expected once after flashing: the NVS has no calibration yet, so a full
calibration runs and is saved.

## Readback shows level=0 while OFF

With no pull-up on IO04, a released open-drain line floats.
The logged level is meaningless without a pull-up or target load.
Fit the 10 kΩ bench pull-up (wiring.md).

## Restore the original firmware

A full 4 MB backup of the factory flash (a Rust esp-idf-svc app,
IDF v5.1.2) is in `backups/` (untracked, SHA-256 in
development_status.md).

```bash
source scripts/env.sh
python scripts/esptool_small_blocks.py --chip esp32c3 -p "$PORT" \
    --no-stub write-flash 0 backups/flash_020000000020_20261224-013933.bin
```
