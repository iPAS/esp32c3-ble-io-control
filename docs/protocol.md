# BLE protocol

## Advertising

- Name `C3-OC-Control` (menuconfig `OC_DEVICE_NAME`) in the scan response.
- Flags plus the complete 128-bit NUS service UUID in the advertisement.
- One central at a time; advertising resumes after disconnect.

## Nordic UART Service

| Attribute | UUID | Properties |
|---|---|---|
| Service | `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` | Primary |
| RX (phone → board) | `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` | Write, Write without response |
| TX (board → phone) | `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` | Read, Notify |

UUID byte order was verified by discovery from macOS CoreBluetooth
(see development_status.md).

## Commands

One ASCII command per complete write, optionally followed by CR, LF or CRLF.

| Button | Text | Byte | Action | TX notification |
|---|---|---|---|---|
| ON | `1` | `31` | Sink continuously | `OUT=ON` |
| OFF | `0` | `30` | Release | `OUT=OFF` |
| PULSE | `P` | `50` | Sink 300 ms | `OUT=PULSE`, then `OUT=OFF` |
| PULSE ×3 | `3` | `33` | 3 presses: 300 ms sink, 300 ms release, … | `OUT=PULSE`, then `OUT=OFF` after the last |
| STATUS | `?` | `3F` | No change | Current state |

Press and gap lengths are `OC_PULSE_MS` and `OC_PULSE_GAP_MS`.
During a `3` burst, STATUS and TX read report `OUT=PULSE`, including in
the gaps.
`0`, `1`, `P`, another `3` or a disconnect cancels the burst at once.

All replies end in CRLF.
Reading TX returns the current commanded state (`OUT=ON`, `OUT=OFF` or
`OUT=PULSE`).

## Rejected input

The whole buffer chain is checked before anything runs.
A prefix is never executed.

| Input | Notification | ATT error (write request only) |
|---|---|---|
| Empty, or longer than 3 bytes (`1\r\n0`, overflow) | `ERR=UNKNOWN` | `0x0D` Invalid Attribute Value Length |
| Unknown byte, NUL, binary, `10`, `01`, `p`, `2`, `3P`, `1\n\r` | `ERR=UNKNOWN` | `0x13` Value Not Allowed |
| Queue full | `ERR=BUSY` | `0x11` Insufficient Resources |
| GPIO fault | `ERR=IO` (output released) | none (reported asynchronously) |

Write without response cannot carry an ATT error, so only the
notification arrives.
macOS shows `0x13` as "Peer failed to respond to ATT value indication";
Android reports GATT status 19.

A transport acknowledgment does not confirm the output changed.
Wait for the `OUT=…` notification.

## Disconnect

On GAP disconnect the board cancels any pulse, releases IO04, turns off D4
and D5, drops queued commands from that session and advertises again.
The next connection starts in OFF.

## Security

| Menuconfig | Behaviour |
|---|---|
| `OC_SECURITY_OPEN` (default) | No pairing. Anyone in range can operate the output. **Bench only.** |
| `OC_SECURITY_ENCRYPTED` | RX/TX need an encrypted link: LE Secure Connections, Just Works, bonding stored in NVS. `OC_CLEAR_BONDS_ON_BOOT` deletes all bonds. |

Just Works encrypts the link but does not authenticate the phone.
Any device that pairs while the board is reachable is accepted.
Before field use you still need:

- authorization (passkey or out-of-band pairing, or an application-level
  secret);
- a controlled enrollment window, for example a button held at boot;
- a bond-removal procedure;
- a check that CircuitMagic BLE Controller copes with pairing.
  This has not been tested (development_status.md).

BLE is not a safety interlock.
Use `OC_MAX_ON_MS` and hardware protection where a stuck output matters.
