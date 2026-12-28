# Architecture

```mermaid
flowchart TD
    Phone["CircuitMagic Remote / Console"] <--> BLE["ble_nus<br/>NimBLE host task"]
    BLE --> Parser["oc_proto_parse<br/>one command per write"]
    Parser -->|"bounded queue<br/>full → ERR=BUSY"| Task["oc_ctrl task<br/>single owner"]
    BLE -->|"link session<br/>atomic + notify bit"| Task
    BLE --> Link["D5 · BLE link"]
    Task --> Core["oc_ctrl_core<br/>state machine + deadline"]
    Core --> Pin["IO04 · sink / release"]
    Core --> Led["D4 · commanded state"]
    Task -->|"reply (essential flag)"| BLE
```

## Components

| Component | Role | ESP-IDF dependency |
|---|---|---|
| `oc_proto` | Validates a whole write, maps replies to text | none |
| `oc_ctrl` core | OFF/ON/PULSE state, deadline, sessions, faults | none |
| `oc_ctrl` task | FreeRTOS owner of the core, queue, readback log | FreeRTOS, esp_timer |
| `board_io` | Pad setup per output circuit, LEDs, pin checks | GPIO driver |
| `ble_nus` | GATT service, advertising, GAP events, D5 | NimBLE |
| `main` | Init order, self-test, heap log | all |

## Start-up order

1. `board_io_init`: IO04 released (or input), D4 and D5 LOW.
2. NVS, then the `oc_ctrl` task (forces release again).
3. NimBLE: GATT registered, then advertising on host sync.

`CONFIG_OC_SELF_TEST` stops after step 1 and cycles the LEDs instead.

## Single owner

Only the `oc_ctrl` task touches IO04 and D4.
It sleeps on a task notification with a timeout equal to the next deadline.

- **Commands** arrive through a FreeRTOS queue (default 8 entries).
  BLE callbacks never block; a full queue answers `ERR=BUSY`.
- **Link changes** are an atomic session id plus a notification bit.
  A notification cannot be lost when the queue is full, so a disconnect
  always reaches the owner.
  Each wake-up handles the link first, then the deadline, then the queue.
- **Stale commands**: every command carries the session id it arrived on.
  After a disconnect, commands still queued from that session are dropped.

## Timing

- `CONFIG_FREERTOS_HZ=1000` gives a 1 ms tick.
- PULSE arms a local deadline from `esp_timer_get_time()` (monotonic µs).
  A repeated `P` restarts it; `1` and `0` cancel it.
- The core checks the deadline before executing **every** command, so a
  stream of commands cannot postpone expiry.
  Old deadlines are replaced, not queued, so there are no stale timer
  events to filter.
- `CONFIG_OC_MAX_ON_MS` (0 = off) adds an independent deadline to ON and
  clamps PULSE.
  It releases the output even if the BLE link never drops.
- BLE loss is only detected after the supervision timeout, which the
  central chooses (typically up to several seconds).

Measured on the board: device-side pulse width 301 ms; release 301 ms after
a second `P` (see development_status.md).

## Faults

- Output write fails: try to release, record OFF, reply `ERR=IO`.
  No false success reply is sent.
- D4 write fails: count and log it, but never block the output path.
- Readback (`CONFIG_OC_OUTPUT_READBACK`) samples the pad 2 ms after each
  transition and only logs it.
  A released line with no pull-up floats and can read 0.
  Readback does not measure voltage or current.

## Notifications under load

NimBLE has a small mbuf pool (12 blocks by default).
Query and error replies leave 4 blocks spare.
An essential reply that still cannot be queued waits in `oc_outbox` and is
retried every 20 ms until it is sent or the link drops.
Run results and faults are kept word for word (the newest one);
a missed state change is sent as the state current at that moment.
`BLE_GAP_EVENT_NOTIFY_TX` cannot trigger the retry: NimBLE raises it when a
send is attempted, not when its buffer is free again.
