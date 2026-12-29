# esp32c3_ble_oc_controller

**I made this for my kid's stage performance.**
The costume is a "fire helmet": a battery-powered fan on a safety helmet
blows a red cloth upwards so that it looks like a flame.
This project lets someone off stage switch the fan on and off from a phone.
See [the fire helmet](#example-the-fire-helmet) for the picture and wiring.

## What it does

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

## Example: the fire helmet

The phone switches the battery-powered fan by "pressing" its button through
the board.
The board runs from the fan's battery, through a voltage regulator.

<img src="docs/fire-helmet-fan.jpg" width="420"
     alt="Drawing of an orange safety helmet with a small fan on top blowing a red cloth upwards; control, GND and Vcc wires run from the fan to an ESP32-C3 board">

*AI-generated illustration, not a photo.
The board and its connector are not drawn accurately; use the table below.*

```text
   Phone                ESP32-C3 board                                     Battery-powered fan
 ┌─────────┐   BLE    ┌──────────────────┐                               ┌───────────────────┐
 │ Circuit │ ───────► │  IO04   (pin 28) ├─ green ───────────────────────┤ control (button)  │
 │ Magic   │          │  GND    (pin 25) ├─ black ───────┬───────────────┤ GND (battery −)   │
 └─────────┘          │                  │        ┌──────┴──────┐        │                   │
                      │                  │        │     GND     │        │                   │
                      │                  │        │  regulator  │        │                   │
                      │  5V or 3.3V *    ├────────┤ OUT      IN ├─ red ──┤ Vcc (battery +)   │
                      └──────────────────┘        └─────────────┘        └───────────────────┘
```

| Wire | Board side | Fan side |
|---|---|---|
| Green, control | IO04, pin 28 | Button line; the board pulls it to GND to "press" |
| Black, GND | GND, pin 25, and the regulator's GND | Battery negative |
| Red, Vcc | Regulator output, to the matching power pin * | Battery positive, to the regulator input |

\* The board accepts either supply, so use one of them:

- **5 V regulator** (used in this build): to a `5V` pin, 16 or 31.
- **3.3 V regulator**: to a `3.3V` pin, 13, 18 or 26.

Never connect the battery straight to the `3.3V` pin.
The drawing leaves the regulator out.

In the app, `P` is one short press, and `1` / `0` hold and release the
button.

> [!CAUTION]
> Measure the fan's button line first, with the button released.
> IO04 takes **3.3 V at most**; a higher voltage can damage the chip.
> Go by the pin names printed on the board: see
> [docs/wiring.md](docs/wiring.md#header-pins).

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
