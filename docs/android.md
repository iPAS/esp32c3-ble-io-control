# Android: CircuitMagic BLE Controller

App: CircuitMagic BLE Controller 1.2.1, package `com.circuitmagic.iot`.
See the developer's
[ESP32 BLE guide](https://www.circuitmagic.com/arduino/ble-controller-arduino-esp32-nodemcu-bluetooth-tutorial/).

## Connect

1. Power the board (flashed, normal build).
   D4 and D5 stay dark.
2. In Android settings, allow the app **Nearby devices** (Android 12+) or
   Location (older versions).
3. Open the app, scan, and select **C3-OC-Control**.
   D5 lights when the link is up.
4. Open the **Console** and send `?`.
   Expect `OUT=OFF`.
   If nothing arrives, check that the app subscribed to TX
   (`6E400003…`, notify).

## Remote buttons

Create these buttons in **text mode** with no added line ending, or with
CR, LF or CRLF.

| Button | Text sent | Expected reply | D4 |
|---|---|---|---|
| ON | `1` | `OUT=ON` | lit |
| OFF | `0` | `OUT=OFF` | dark |
| PULSE | `P` | `OUT=PULSE`, then `OUT=OFF` | lit for ~300 ms |
| PULSE ×3 | `3` | `OUT=PULSE`, then `OUT=OFF` (~1.5 s) | blinks 3 times |
| STATUS | `?` | current state | unchanged |
| LEVEL | `A` | `ADC=873` | unchanged |
| RUN (only with `OC_RUN_ENABLE`) | `R` | `RUN …`, `STEP …`, then `DONE`/`WRAP`/`LIMIT`/`TIME` | blinks per press |

Set the threshold once in the Terminal, for example `T1250`.
The board keeps it across power cycles.

If a button gets `ERR=UNKNOWN`, look at the serial monitor.
The firmware logs every write as hex, for example
`ble_nus: RX 1 byte(s): 50`.
Fix the button text before changing the protocol: check case, extra
spaces, and whether hex mode is on.

## Status

- 2026-12-24, app 1.2.1: Terminal commands, PULSE and disconnect during ON
  pass, with serial logs (development_status.md).
- 2026-12-29, firmware with the `nus_tx` task: the user reports that all
  buttons work.
  No serial log; the button list, phone model and LEDs were not recorded.
