# Wiring

## Board map

LuatOS CORE ESP32-C3, component side up, USB-C at the bottom.
Verify your revision against the
[OpenLuat board manual](https://docs.openluat.com/esp32/esp32c3/board/).

| Function | Pin | Configuration |
|---|---|---|
| Control terminal | IO04 / GPIO4, header pin 28 | Open-drain, active LOW |
| D4, right of USB-C | GPIO12 | Push-pull, active HIGH, commanded state |
| D5, left of USB-C | GPIO13 | Push-pull, active HIGH, BLE link |
| BOOT | GPIO9 | Reserved for flashing |
| USB D− / D+ | GPIO18 / GPIO19 | Reserved |
| UART0 RX / TX | GPIO20 / GPIO21 | Console via CH343 |

### Header pins

Chip side up, antenna at the top, USB-C at the bottom.
Turning the board over swaps left and right, so go by the names printed on
the back.

```text
                      antenna
                 +---------------+
      GND    1 --|               |-- 17  GND
     IO00    2 --|               |-- 18  3.3V
     IO01    3 --|               |-- 19  IO02
     IO12    4 --|               |-- 20  IO03  <-- level input (ADC)
     IO18    5 --|               |-- 21  IO10
     IO19    6 --|               |-- 22  IO06
      GND    7 --|               |-- 23  IO07
      RX0    8 --|               |-- 24  IO11
      TX0    9 --|               |-- 25  GND   <-- target ground
     IO13   10 --|               |-- 26  3.3V
       NC   11 --| [RST]  [BOOT] |-- 27  IO05
 RESET/EN   12 --|               |-- 28  IO04  <-- button output
     3.3V   13 --|               |-- 29  IO08
      GND   14 --|               |-- 30  IO09 (BOOT)
      PWB   15 --|               |-- 31  5V
       5V   16 --|  D5     D4    |-- 32  GND
                 +----|USB-C|----+
```

| Board pin | Connects to | Limit |
|---|---|---|
| 28, IO04 | Target's button line | 3.3 V maximum |
| 20, IO03 | Point to measure | 3.3 V maximum, accurate up to ~2.5 V |
| 25, GND | Target's ground | Any GND pin works |

> [!CAUTION]
> Pin 26, next to GND 25, is **3.3 V**, and pins 16 and 31 are **5 V**.
> 5 V on IO03 or IO04 can damage the chip.
> Measure the target's voltages before connecting either pin.

Source: the board manual linked above, pinout picture V4.22110201.

Flash runs in **DIO** mode, which leaves GPIO12/13 free for the LEDs.
The firmware refuses to compile if QIO/QOUT is combined with GPIO12/13,
or if any configured pin is 9, 11 or 14–21.

## Level input (ADC) for `R`

> [!WARNING]
> **On hold since 2026-12-29: leave IO03 unconnected.**
> The input needs over-voltage protection, and no extra circuit is wanted
> for now.
> `R` is therefore disabled by default (`OC_RUN_ENABLE`).
> If enabled with IO03 open, it presses the button repeatedly, up to
> `OC_RUN_MAX_PRESSES` (20) times.

| Function | Pin | Notes |
|---|---|---|
| Level input | GPIO3 (default, `OC_ADC_GPIO`) | ADC1, 12 dB attenuation, ~0–2500 mV usable |
| Reference | GND | Same ground as the target |

> [!CAUTION]
> Never let the ADC pin go above **3.3 V** or below 0 V.
> For a higher level use a resistor divider and set `OC_ADC_SCALE_NUM` /
> `OC_ADC_SCALE_DEN` so readings are in the target's millivolts.
> Keep the pin's top level below ~2.5 V for accuracy.

Only GPIO0 to GPIO5 reach the ADC; this is fixed in the chip.

| Pin | Board pin | ADC | Use as level input |
|---|---|---|---|
| IO03 | 20 | ADC1 | Default, best choice |
| IO00 | 2 | ADC1 | Good alternative |
| IO01 | 3 | ADC1 | Good alternative |
| IO02 | 19 | ADC1 | Avoid: boot strapping pin |
| IO04 | 28 | ADC1 | Taken by the button output |
| IO05 | 27 | ADC2 | Not supported by this firmware (ADC1 only) |
| IO08 | 29 | None | Not possible |

A 100 nF capacitor from the ADC pin to GND reduces noise.

### Input range

| Voltage at the pin | Result |
|---|---|
| 0 to 2.5 V | Accurate, error within ±35 mV |
| 2.5 to 3.3 V | Safe, but inaccurate; readings stop rising |
| Above 3.3 V or below 0 V | **Can damage the chip** |

The firmware uses the widest of the four ranges in the
[ESP32-C3 datasheet](https://documentation.espressif.com/esp32-c3_datasheet_en.pdf):
0 dB to 0.75 V, 2.5 dB to 1.05 V, 6 dB to 1.3 V and **12 dB to 2.5 V**.

### Divider for higher voltages

R1 goes from the target to the ADC pin, R2 from the ADC pin to GND.

| Target maximum | R1 | R2 | `OC_ADC_SCALE_NUM/DEN` |
|---|---|---|---|
| 2.5 V | none | none | 1/1 |
| 5 V | 10 kΩ | 10 kΩ | 2/1 |
| 7.5 V | 10 kΩ | 4.7 kΩ | 147/47, needs a wider Kconfig range (now 1-100) |
| 12 V | 39 kΩ | 10 kΩ | 49/10 |
| 24 V | 91 kΩ | 10 kΩ | 101/10, needs a wider Kconfig range |

A divider only scales the voltage.
It is not full protection against spikes, a wrong connection or a missing
ground.
Set the `T` threshold below the highest voltage that can be measured.

## Output circuits

Select exactly one in `idf.py menuconfig` → *OC Controller* →
*Output circuit*.
Polarity follows from the choice.

| Build option | GPIO4 mode | ON latch | OFF latch |
|---|---|---|---|
| Native, default | Open-drain (+ input for readback) | 0 | 1, released |
| External NPN / N-MOSFET | Push-pull | 1 | 0 |
| LED-only test | Input, no pulls | High-Z | High-Z |

In native mode the pad is configured in this order: output disabled,
pulls off, latch 1, open-drain on, output on.
It is never driven push-pull HIGH.
Firmware cannot control the pin before it runs: during reset and in the
ROM bootloader GPIO4 is an input.

For the external mode, check base or gate drive and device ratings.
Fit an external pull-down that keeps the transistor off through reset.
Never put that pull-down on a native open-drain signal.
**Never switch modes while equipment is connected.**

## Bench wiring before connecting a target

1. Disconnect external equipment and power the board over USB.
2. Connect a 10 kΩ resistor from the board's **3.3 V** to IO04.
   Connect a meter or scope between IO04 and board GND.
3. Expect about 3.3 V released and near 0 V sinking.
   The resistor limits current to about 0.33 mA.
   Never short IO04 to 3.3 V.
4. Scope power-up, reset, flashing and BLE disconnect.
   Record any unintended LOW pulses.

```mermaid
flowchart LR
    V33["3.3 V"] --- R["10 kΩ"] --- IO4["IO04"]
    IO4 --- M["Meter / scope +"]
    GND["GND"] --- Mn["Meter / scope −"]
```

## Before connecting real equipment

Establish for the target circuit:

- open-switch voltage and ground reference;
- pull-up resistance or sink current, and its LOW threshold;
- power sequencing, and whether it drives the line while the ESP32 is
  unpowered.

Use the target's own compatible pull-up where one exists.
Do not add a 3.3 V pull-up to another voltage domain.

> [!CAUTION]
> **Never connect 5 V, 12 V or 24 V pull-ups directly to IO04.**
> Use a suitably rated transistor or isolation stage instead.
> If the switch floats or belongs to a scanned matrix, work out the
> required contact interface before choosing a driver.
> See the [ESP32-C3 datasheet](https://documentation.espressif.com/esp32-c3_datasheet_en.pdf)
> for DC limits.
