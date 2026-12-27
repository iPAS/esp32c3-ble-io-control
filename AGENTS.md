# Agent notes

Guidance for coding agents working in this repository.

Start with [docs/HANDOFF.md](docs/HANDOFF.md).

## Environment

- Always `source scripts/env.sh` first.
  It activates the in-project ESP-IDF v6.1.1 (`sdk/esp-idf`) and tools
  (`sdk/.espressif`) and pins Python 3.12 via `sdk/pybin`.
- Never use sudo, apt, Homebrew installs or global pip.
  Python tools for tests live in `venv/` (not `.venv`).
- Do not commit `sdk/`, `build*/`, `sdkconfig`, `backups/`, `venv/` or
  `.vscode/settings.json`.

## Hardware safety

- Confirm with the user before flashing or resetting a board.
  Never erase the whole flash and never touch eFuses.
- Flash with `scripts/flash.sh`.
  On the original macOS host, `idf.py flash` erased a region and then
  failed on 1 KB packets, leaving the board unbootable until reflashed;
  `flash.sh` uses 256-byte blocks there (and with `OC_SAFE_FLASH=1`
  anywhere).
  See docs/troubleshooting.md and docs/HANDOFF.md section 6.
- Opening the serial port resets the board (CH343 auto-reset).
- IO04 must never be driven push-pull HIGH in native mode.
  `board_io.c` sequences the pad by hand for this reason; do not replace
  it with `gpio_set_direction()` or `gpio_config()`.

## Code rules

- All output changes go through the `oc_ctrl` owner task.
  BLE callbacks only parse, enqueue and publish link changes.
- `oc_proto` and `oc_ctrl_core` stay free of ESP-IDF headers so the
  host tests can build them.
- Derive output polarity from the Kconfig output-circuit choice only.
- NUS RX must stay the only writable GATT characteristic
  (CircuitMagic writes to the first one it finds).

## Checks before committing

```bash
cmake -S test/host -B test/host/build && cmake --build test/host/build
ctest --test-dir test/host/build --output-on-failure
./scripts/build_matrix.sh                     # all variants, 0 warnings
venv/bin/python test/ble/ble_acceptance.py --port "$PORT"   # board needed
```

Update `docs/development_status.md` with evidence.
Never mark a hardware check PASS from compilation alone.
