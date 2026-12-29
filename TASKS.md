# Tasks

## Proposed

- [ ] ADC run on the real device (`T`, `A`, `R`): tentative, on hold
    2026-12-29; the input needs protection and no extra circuit is wanted.
    Firmware done, BLE 67/67 on Linux (started 2026-12-24)
- [ ] Linux: scans and connects to the board sometimes fail while it is
    advertising; suspect the computer radio, not proven
- [ ] Phone: LED identity (D4/D5) confirmation
- [ ] NEXT, user to decide: ON time limit `OC_MAX_ON_MS` (10 s suggested,
    now unlimited)
- [ ] Flash and BLE-test the build with `R` disabled
- [ ] Decide PULSE-while-ON behaviour (now ends in OFF)
- [ ] Electrical bench: 10 kΩ pull-up, meter/scope on IO04, LED identity
- [ ] LED self-test build on hardware
- [ ] Scope power-up, reset, flashing and disconnect glitches on IO04
- [ ] Field security: authorization, enrollment window, bond removal
- [ ] Root-cause the CH343 >=1 KB write corruption (direct port, cable,
    WCH driver)

## Doing

- [~] README: real-use example, a battery-powered fan switched on/off
    remotely, with a picture and its wiring diagram; drafted, waiting
    for the regulator voltage and the user's review (started 2026-12-29)

## Done

- [x] `R` disabled by default (`OC_RUN_ENABLE`), host-tested (2026-12-29)
- [x] MIT license; device IDs masked for publication (2026-12-29)
- [x] Phone: all app buttons work with the new firmware, user report
    (2026-12-29)
- [x] Send notifications from their own task: a BLE flood held a 300 ms
    press for 2017 ms, now 300-301 ms; `test/ble/ble_flood.py`
    (2026-12-29)
- [x] Fix lost run results: `oc_outbox` with timed retry, and results
    ending as a command arrives; host-tested, deferral seen on board
    (2026-12-29)
- [x] Linux: ESP-IDF v6.1.1 via `sdk/` links, `venv/`, build matrix and
    host tests pass (2026-12-29)
- [x] Hand-off document for the move to Linux: docs/HANDOFF.md
    (2026-12-27)
- [x] `3` command: three momentary presses; flashed, BLE 52/52,
    user-confirmed from the app (2026-12-24)
- [x] Phone Terminal test with CircuitMagic 1.2.1: ON/OFF/STATUS, PULSE
    301–302 ms, disconnect during ON releases (2026-12-24)
- [x] Fix GATT error 19: drop NimBLE GATT service so NUS RX is the
    only writable characteristic (2026-12-24)
- [x] 20-cycle BLE soak (1020/1020, heap flat) and
    development_status.md (2026-12-24)
- [x] Docs: README, AGENTS.md, setup, wiring, architecture, protocol,
    android, testing, troubleshooting (2026-12-24)
- [x] VS Code: espressif.esp-idf-extension 2.3.0 installed, generated
    settings, tasks (2026-12-24)
- [x] Fix dropped state notifications under notify flood (2026-12-24)
- [x] BLE acceptance from macOS: 51/51, three runs (2026-12-24)
- [x] Flashed native build via ROM loader with 256-byte blocks;
    boot log captured (2026-12-24)
- [x] Full 4 MB flash backup before flashing (2026-12-24)
- [-] Flash with `idf.py flash` (2026-12-24): host USB path corrupts
    >=1 KB packets; erased bootloader region was restored
- [x] Build matrix: native, external, LED-only, self-test, encrypted;
    pin-conflict negatives (2026-12-23)
- [x] Firmware: board_io, oc_ctrl task, ble_nus, app_main (2026-12-23)
- [x] Host tests for parser and controller (2026-12-23)
- [x] Install ESP-IDF v6.1.1 inside project (`sdk/`) (2026-12-23)
- [x] Host inspection: macOS 26.3 arm64, CH343 1a86:55d3 at
    /dev/cu.usbmodemXXXXXXXXXX1 (2026-12-23)
