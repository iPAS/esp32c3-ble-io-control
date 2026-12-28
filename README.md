# esp32c3_ble_oc_controller

BLE-controlled open-drain output for the LuatOS CORE ESP32-C3 board.
An Android phone running CircuitMagic BLE Controller sends one-character
commands over the Nordic UART Service.
The board sinks or releases **IO04**.

- **ON** (`1`) sinks IO04 continuously, **OFF** (`0`) releases it.
- **PULSE** (`P`) sinks for 300 ms, like a momentary button press.
- **PULSE ×3** (`3`) gives three presses, **STATUS** (`?`) reports the state.
- **RUN** (`R`, off by default: `OC_RUN_ENABLE`) presses until the level on GPIO3 reaches the threshold
  (`T<mV>`, saved), stopping if the level wraps down; **ADC** (`A`) reads it.
- **D4** (GPIO12) shows the commanded state, **D5** (GPIO13) the BLE link.
- Disconnect always releases the output; reconnect starts in OFF.

> [!WARNING]
> The default build is **unauthenticated**: anyone in radio range can
> operate the output.
> Use it only on an isolated bench.
> BLE is not a safety interlock.
> Read [docs/wiring.md](docs/wiring.md) before connecting any equipment.

```mermaid
flowchart LR
    Phone["Android<br/>CircuitMagic"] -- "BLE NUS<br/>1 / 0 / P / ?" --> C3["ESP32-C3<br/>NimBLE"]
    C3 -- "OUT=… replies" --> Phone
    C3 --> IO4["IO04 open-drain<br/>sink / release"]
    C3 --> D4["D4 command"]
    C3 --> D5["D5 link"]
```

## Quick start (macOS or Linux)

```bash
source scripts/env.sh          # in-project ESP-IDF v6.1.1, sets PORT if unique
./scripts/build.sh             # build + size
./scripts/flash.sh -p "$PORT"  # bootloader, partitions, app (no full erase)
./scripts/monitor.sh           # Ctrl+] to exit
```

First-time SDK installation: [docs/setup.md](docs/setup.md).

## Documentation

| Topic | File |
|---|---|
| SDK, VS Code, serial port | [docs/setup.md](docs/setup.md) |
| Pins, bench wiring, output modes | [docs/wiring.md](docs/wiring.md) |
| Components, tasks, timing | [docs/architecture.md](docs/architecture.md) |
| Phone app buttons | [docs/android.md](docs/android.md) |
| BLE UUIDs, commands, replies, security | [docs/protocol.md](docs/protocol.md) |
| Host, build-matrix, BLE and hardware tests | [docs/testing.md](docs/testing.md) |
| Known problems and fixes | [docs/troubleshooting.md](docs/troubleshooting.md) |
| Current status and evidence | [docs/development_status.md](docs/development_status.md) |
| **Hand-off to Linux (start here)** | [docs/HANDOFF.md](docs/HANDOFF.md) |
| Original assignment | [docs/LuatOS-ESP32-C3-BLE-Open-Drain-Handoff.md](docs/LuatOS-ESP32-C3-BLE-Open-Drain-Handoff.md) |

## Layout

```text
main/                 app_main.c, Kconfig.projbuild (menuconfig options)
components/oc_proto/  command parser and reply strings (pure C)
components/oc_ctrl/   output state machine (pure C) + FreeRTOS owner task
components/board_io/  GPIO setup: IO04 mode, D4, D5, pin checks
components/ble_nus/   NimBLE Nordic UART service, advertising, link LED
configs/              build-matrix variants (incl. must-fail pin tests)
scripts/              env, build, flash, monitor, matrix, VS Code setup
test/host/            host unit tests (parser, state machine, load model)
test/ble/             BLE acceptance test run from a computer
sdk/                  ESP-IDF + tools (untracked; see docs/setup.md)
```

## License

[MIT](LICENSE).
ESP-IDF is not included; it has its own license.
