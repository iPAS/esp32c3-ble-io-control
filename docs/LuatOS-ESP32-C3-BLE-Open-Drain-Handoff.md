# LuatOS CORE ESP32-C3 BLE open-drain controller

**Hand-off for the local coding agent · 23 December 2026**

Use this file as the complete assignment. It supersedes the earlier
external-transistor design and board amendment. Begin with host inspection
and carry out all feasible work, including compilation and tests.

## 1. Outcome

Set up ESP-IDF and VS Code on the user's Ubuntu 24.04 machine. Create
`esp32c3_ble_oc_controller` in C using ESP-IDF, FreeRTOS and NimBLE.
Control one active-low output from CircuitMagic BLE Controller on Android.
No custom Android app, Wi-Fi, broker or cloud service is needed.

**GPIO4 defaults to native open-drain. ON sinks current. OFF releases the
line.** D4 mirrors the commanded state. D5 shows a live BLE connection.
An external transistor is optional and requires a different GPIO mode.

The user has VS Code and the Android app installed. SDK setup, firmware,
USB identification, electrical measurements and hardware tests remain
to be done on the local machine.

## 2. Board and wiring

The photographs identify a blue LuatOS CORE ESP32-C3 with two white buttons
and two discrete LEDs. Verify the revision against the [board manual][board].
With the component side facing you and USB-C at the bottom, use this map.

| Function | Pin | Configuration |
|---|---|---|
| Control terminal | IO04 / GPIO4, header pin 28 | Open-drain, active LOW |
| D4, right of USB-C | GPIO12 | Push-pull, active HIGH, output state |
| D5, left of USB-C | GPIO13 | Push-pull, active HIGH, BLE link |
| BOOT | GPIO9 | Reserve for flashing |
| USB D− and D+ | GPIO18 and GPIO19 | Reserve |
| UART0 RX and TX | GPIO20 and GPIO21 | Reserve |

Use **DIO flash mode**. The board leaves GPIO12 and GPIO13 free for
the LEDs in DIO mode. Keep QIO disabled. Expect 4 MB flash and verify
with the installed esptool. Check effective settings in `sdkconfig`,
the bootloader build and the serial boot log. Do not change eFuses.

```ini
CONFIG_ESPTOOLPY_FLASHMODE_DIO=y
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
```

### Bench wiring before connecting the target

1. Disconnect the external equipment. Power the board over USB.
2. Connect a 10 kΩ resistor from the board's **3.3 V** to IO04.
   Connect the meter or scope between IO04 and board GND.
3. Expect approximately 3.3 V when released and near 0 V when sinking.
   The resistor limits current to about 0.33 mA. Never short IO04 to 3.3 V.
4. Scope power-up, reset, flashing and disconnect. Firmware cannot guarantee
   the pin state before it runs. Record any unintended LOW pulses.

The user's target circuit is unknown. Before direct connection, establish
its open-switch voltage, ground reference, pull-up resistance or sink
current, LOW threshold and power sequencing. Check whether it can drive
the pin while the ESP32 is unpowered. Use an existing compatible pull-up
where available. Do not add a 3.3 V pull-up to another voltage domain.

**Never connect 5 V, 12 V or 24 V pull-ups directly to IO04.**
If the line is incompatible, use a suitably rated external transistor or
isolation stage. If a switch floats or belongs to a scanned matrix,
determine the required contact interface before choosing a driver.
See the [ESP32-C3 datasheet][chip] for DC limits.

### Select exactly one output circuit

| Build option | GPIO4 mode | ON latch | OFF latch |
|---|---|---|---|
| Native, default | Open-drain | 0 | 1, released |
| External NPN or N-MOSFET | Push-pull | 1 | 0 |
| LED-only test | Input, no pulls | High-Z | High-Z |

For the external mode, verify base or gate drive, device ratings and
an external pull-down that keeps the transistor off through reset.
Keep that pull-down off the native open-drain signal. Never switch driver
modes while connected to equipment. Derive polarity from the selected
mode to avoid contradictory settings.

## 3. Set up the local development environment

Work in a dedicated directory. Preserve existing projects, extensions
and settings. Prefer user-local installations and isolated Python tools.
Do not use sudo, apt or global pip. If a system dependency genuinely
requires administration, list the missing item and continue independent work.
Avoid persistent shell changes and remote Git pushes.

1. Inspect the host, existing SDKs, USB devices and permissions.
   Missing tools during inspection are expected.

   ```bash
   cat /etc/os-release
   uname -m
   for tool in git python3 cmake ninja code idf.py eim; do
       command -v "$tool" || true
   done
   code --list-extensions
   lsusb
   ls -l /dev/serial/by-id/ /dev/ttyUSB* /dev/ttyACM* 2>/dev/null
   groups
   ```

2. Follow [Espressif's installation guide][setup]. Use EIM or an official
   stable release checkout with submodules. Pin the release and record
   its commit, tool paths and environment activation command. For a
   traditional checkout, run the following in the SDK root.

   ```bash
   ./install.sh esp32c3
   . ./export.sh
   idf.py --version
   riscv32-esp-elf-gcc --version
   python --version
   cmake --version
   ninja --version
   ```

3. Copy the SDK's hello_world example to scratch. Run
   `idf.py set-target esp32c3` and `idf.py build` there first.
4. If missing, run
   `code --install-extension espressif.esp-idf-extension`.
   Select the same SDK in [VS Code][vscode]. Configure build, clean,
   flash, monitor and menuconfig. Prefer existing clangd with
   `build/compile_commands.json`. Avoid competing language servers.
   Configure OpenOCD only when the debug hardware supports it.
5. Identify CH343 USB-UART versus native USB Serial/JTAG from USB IDs.
   Select the matching console. Verify serial access without root.
   Use a stable device path when available. Never guess among multiple
   connected boards.

## 4. Project implementation

Initialize Git if needed. Use ESP-IDF CMake with `main/app_main.c`,
`main/Kconfig.projbuild`, `sdkconfig.defaults` and small components for
board I/O, BLE service, parser and output controller. Include tests,
scripts and documentation. Track generated dependency locks, exclude
build products, caches, credentials and machine-specific paths.

Expose menuconfig choices for output circuit, pins, device name, pulse
duration, self-test, debug logs and security. Reject conflicting pin
assignments. Default to 300 ms, self-test disabled and OFF on disconnect.

```mermaid
flowchart TD
    Phone["CircuitMagic Remote / Console"] <--> BLE["NimBLE UART service"]
    BLE --> Parser["Validate one command"]
    BLE --> Link["D5 · BLE link"]
    BLE -->|Disconnect| Controller["Output controller"]
    Parser --> Controller
    Controller <--> Timer["Pulse timer"]
    Controller --> Pin["IO04 · sink or release"]
    Controller --> Led["D4 · commanded ON"]
    Controller -->|Report state| BLE
```

### GPIO startup and readback

Initialize output and LEDs before advertising. Use the [GPIO API][gpio].
For native mode keep output disabled while configuring the pad, turn
off internal pulls, preload latch 1 and then enable open-drain mode.
Do not drive push-pull HIGH at any point on the native signal.

Example for native mode with readback, assuming `driver/gpio.h` and
`esp_err.h` are included. Adapt error recovery to keep the line released.

```c
static void native_init(void)
{
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_4, GPIO_MODE_DISABLE));
    ESP_ERROR_CHECK(gpio_set_pull_mode(GPIO_NUM_4, GPIO_FLOATING));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_4, 1));
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_4,
                                       GPIO_MODE_INPUT_OUTPUT_OD));
}

static esp_err_t native_write(bool on)
{
    return gpio_set_level(GPIO_NUM_4, on ? 0 : 1);
}
```

Use `GPIO_MODE_OUTPUT_OD` if input sensing is disabled. With readback,
log `gpio_get_level(GPIO_NUM_4)` separately after the line settles.
A released line may still be LOW if another device asserts it. A floating
input is indeterminate. Readback does not measure voltage or load current.
D4 always represents the command, independent of the sampled level.

Initialize both LEDs LOW. Apply GPIO4 first, update the recorded command
only on success, then update D4. Report LED failures without blocking OFF.
On a GPIO fault, attempt release, log the error and avoid a false success
reply. Never use D4 for advertising or D5 for notification subscription.

## 5. Android and BLE contract

Use CircuitMagic BLE Controller 1.2.1, package `com.circuitmagic.iot`.
Follow the [developer's example][app] for interoperability and the
installed SDK's [NimBLE peripheral example][nimble] for implementation.
Initialize NVS and NimBLE, accept one central and advertise
`C3-OC-Control`. Use scan response space for the name if necessary.

| Nordic UART attribute | UUID | Properties |
|---|---|---|
| Service | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` | Primary |
| RX | `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` | Write with or without response |
| TX | `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` | Read and Notify |

Verify UUID byte order on discovery. In Android, grant Nearby Devices
access, scan, connect and create these Remote buttons. Use text mode.
Check the Console and log actual RX bytes before changing the protocol.

| Button | Text | Byte | Action | TX reply |
|---|---|---|---|---|
| ON | `1` | `31` hex | Sink continuously | `OUT=ON` |
| OFF | `0` | `30` hex | Release | `OUT=OFF` |
| PULSE | `P` | `50` hex | Sink for 300 ms | `OUT=PULSE`, then `OUT=OFF` |
| STATUS | `?` | `3F` hex | No change | Current state |

Accept one ASCII command per complete write, optionally followed by CR,
LF or CRLF. Validate length and content across the entire NimBLE buffer
chain before acting. Reject empty, binary, oversized and multi-command
writes, including `01` and `10`. Never execute a partial prefix.

Terminate replies with CRLF. Notify subscribed clients after transitions
and queries. TX reads return current commanded state. Send `ERR=UNKNOWN`
for malformed input and `ERR=BUSY` for unavailable queue capacity when
possible. Use appropriate ATT errors for rejected write requests.
A transport acknowledgment alone does not confirm the output changed.

### Timing, disconnect and security

- Serialize output updates through a single owner. Keep callbacks short.
  Use a bounded queue with a priority release path that survives saturation.
- Use a local monotonic deadline or [esp_timer][timer]. Repeated P restarts
  the deadline. ON and OFF cancel it. Ignore stale timer events by checking
  the current generation or deadline. Check expiry even under heavy traffic.
- On GAP disconnect, cancel the pulse, release IO04, extinguish both LEDs,
  discard old session commands and restart advertising. Reconnect in OFF.
  BLE loss detection can take a supervision timeout. If a maximum ON
  time is required, implement an independent local deadline.
- Allow unauthenticated development only on an isolated bench. Anyone
  nearby could operate it. Before field use, implement authorization,
  encrypted access, controlled enrollment and bond removal. Document
  pairing limitations and verify app compatibility. BLE is not a safety
  interlock.

## 6. Build, test and deliver

Create Bash scripts for `env.sh` (sourceable), `build.sh`, `flash.sh`,
`monitor.sh`, `flash_monitor.sh` and `clean.sh` under `scripts/`.
Resolve paths relative to the project. Support an explicit serial port.
Use strict error handling in executable scripts without altering the
caller's shell options in the sourced environment script.

For a fresh project, place defaults before selecting the target.
Avoid resetting an existing configuration unnecessarily.

```bash
source scripts/env.sh
idf.py set-target esp32c3
idf.py menuconfig
idf.py build
idf.py size
idf.py size-components
```

Confirm the intended board and authorization to overwrite its firmware.
Keep the external load disconnected. Do not erase the whole flash.
With PORT set to the verified serial device, run
`idf.py -p "${PORT:?Set PORT first}" flash monitor`.

### Acceptance checklist

| Test | Expected result |
|---|---|
| Host parser tests | All four commands and permitted line endings pass |
| Invalid input | Empty, NUL, raw 0x01, `X`, `10`, `01` and overflow leave state unchanged |
| Mock clock and queue | Restart, cancellation, stale events and disconnect under load pass |
| Build matrix | Native, external and LED-only compile with DIO |
| Optional LED self-test | IO04 released throughout, BLE disabled |
| Power-up and advertising | D4 and D5 dark after init, IO04 released |
| Connect | D5 lit, D4 dark, IO04 released |
| ON then OFF | D4 follows ON, IO04 goes LOW then releases |
| PULSE | D4 lit and IO04 LOW for approximately 300 ms, then OFF |
| P then ON | Stays ON beyond old deadline |
| P then OFF | Releases immediately |
| P then P | Releases 300 ms after the second command |
| Query during pulse | Reports PULSE without extending it |
| Disconnect during ON or PULSE | Both LEDs dark, IO04 released after detection |
| Reconnect and reset | No restored ON state or stale commands |
| Scope and stress test | Record glitches, latency, pulse width and heap trend |

Self-test sequence, one second each, repeating until reset or exit,
is both dark → D4 only → D5 only → both lit → both dark.
Keep self-test opt-in and disable it in the normal build.
Verify physical LED identity and boot stability before normal BLE testing.

Write README.md, AGENTS.md and concise Markdown under `docs/` for setup,
wiring, architecture, Android controls, protocol, tests and troubleshooting.
Include Mermaid diagrams, actual commands and tool versions. Maintain
`docs/development_status.md` with project path, SDK tag and commit,
USB identification, effective configuration, build sizes, warnings,
test evidence and remaining actions. Use PASS, FAIL, BLOCKED or NOT TESTED
per check. Never mark hardware tests passed from compilation alone.

If hardware is absent, finish builds, automated tests and documentation.
End with exact commands to resume on the user's machine.

## References

- [OpenLuat board pinout, LEDs and DIO requirement][board]
- [Espressif ESP32-C3 electrical specifications][chip]
- [ESP-IDF setup][setup] and [VS Code extension][vscode]
- [GPIO modes][gpio] and [ESP Timer][timer]
- [NimBLE peripheral example][nimble] and [CircuitMagic guide][app]

[board]: https://docs.openluat.com/esp32/esp32c3/board/
[chip]: https://documentation.espressif.com/esp32-c3_datasheet_en.pdf
[setup]: https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/get-started/
[vscode]: https://github.com/espressif/vscode-esp-idf-extension
[gpio]: https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/peripherals/gpio.html
[timer]: https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/system/esp_timer.html
[nimble]: https://github.com/espressif/esp-idf/tree/master/examples/bluetooth/nimble/bleprph
[app]: https://www.circuitmagic.com/arduino/ble-controller-arduino-esp32-nodemcu-bluetooth-tutorial/
