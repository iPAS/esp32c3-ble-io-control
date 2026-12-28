# Testing

```mermaid
flowchart LR
    H["Host unit tests<br/>no hardware"] --> M["Build matrix<br/>all variants"]
    M --> B["BLE acceptance<br/>board + computer"]
    B --> E["Electrical / LED / phone<br/>manual, on the bench"]
```

## 1. Host unit tests

The parser and state machine compile natively with ASan and UBSan.

```bash
cmake -S test/host -B test/host/build -G Ninja
cmake --build test/host/build
ctest --test-dir test/host/build --output-on-failure -V
```

Covered:

- all four commands with every permitted line ending;
- rejection of empty, NUL, raw 0x01, `X`, `p`, `10`, `01`, LFCR, binary
  and overflow, with the output left untouched;
- ON/OFF, pulse expiry at exactly the deadline, P→ON, P→OFF, P→P
  restart, query during a pulse, max-ON time;
- disconnect during ON and during PULSE, stale-session commands,
  reconnect;
- GPIO faults (release and `ERR=IO`), and an LED fault that must not
  block OFF;
- a model of the owner loop under a query flood and a saturated queue.

## 2. Build matrix

```bash
./scripts/build_matrix.sh
```

Builds every `configs/*.defaults` on top of `sdkconfig.defaults` into
`build-<name>/`:
native, external, ledonly, selftest, and encrypted (with max-ON and debug
logs).
Every build must use DIO flash with 0 warnings.
`conflict` and `reserved` must **fail** with the pin-check `#error`.

## 3. BLE acceptance (board + computer)

The computer acts as the central and reads the serial log at the same time.

```bash
python3.12 -m venv venv && venv/bin/pip install -r test/ble/requirements.txt
source scripts/env.sh
venv/bin/python test/ble/ble_acceptance.py --port "$PORT"
venv/bin/python test/ble/ble_acceptance.py --port "$PORT" --repeat 20 \
    --log docs/evidence/ble_soak_serial.log      # soak
```

Add `--run` if the firmware was built with `OC_RUN_ENABLE`.

67 checks: discovery and properties, TX read, every command and line
ending, both write types, invalid input with notifications and ATT errors,
device-side pulse width, P→ON, P→OFF, P→P, query during a pulse, a
60-write flood, disconnect during ON and PULSE, and reconnect in OFF.
On macOS, allow Bluetooth access for the terminal when prompted.

The flood test sends bursts of unacknowledged writes and checks that presses
and disconnects still release the output on time (about 1 minute):

```bash
venv/bin/python test/ble/ble_flood.py --port "$PORT"
```

Disconnect IO04 from the target before either test.
Both retry failed connections and print `RETRY` for each one.

This proves the protocol and firmware timing.
It does **not** prove LED identity, IO04 voltage or glitch behaviour.

## 4. Manual bench checks

Wire the 10 kΩ pull-up and a meter or scope (wiring.md).
Record the results in development_status.md.

| Test | Expected |
|---|---|
| LED self-test (`configs/selftest.defaults`) | dark → D4 → D5 → both → dark, 1 s each; IO04 stays ~3.3 V |
| Power-up and advertising | D4, D5 dark; IO04 ~3.3 V |
| Connect from phone | D5 lit, D4 dark, IO04 ~3.3 V |
| ON then OFF | D4 follows; IO04 ~0 V then ~3.3 V |
| PULSE | D4 lit and IO04 LOW for ~300 ms (scope) |
| P then ON / OFF / P | stays ON / releases at once / releases 300 ms after 2nd P |
| Disconnect during ON or PULSE | both LEDs dark, IO04 released after supervision timeout |
| Reset, reconnect | no ON restored |
| Scope power-up, reset, flash, disconnect | record any LOW glitches on IO04 |

Build and flash the self-test:

```bash
idf.py -B build-selftest -D SDKCONFIG=build-selftest/sdkconfig \
    -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;configs/selftest.defaults" build
cd build-selftest && python ../scripts/esptool_small_blocks.py --chip esp32c3 \
    -p "$PORT" --no-stub write-flash @flash_args
```
