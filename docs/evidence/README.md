# Test evidence

Raw logs and results; [../development_status.md](../development_status.md)
says what each one shows.

Two things were changed for publication:

- The board's Bluetooth address and USB serial number are masked
  (`02:00:00:00:00:…`, `XXXXXXXXXX`).
- Commit IDs in the logs are from the private history.
  The table gives the matching public commit.
  `-dirty` means the build also held changes that were not yet committed.

| ID in the logs | Public commit | Subject |
|---|---|---|
| `2df9f11` | `4c4168e` | Add ESP-IDF firmware, scripts and build matrix |
| `4fade3e` | `203ea87` | Keep a run result that ends as a command arrives |
| `6550ef8` | `a9ba322` | Flash via ROM loader with 256-byte packets on macOS |
| `a24b6aa` | `2d5e6d6` | Record development status and hardware evidence |
| `aa48c1e` | `dc5eca8` | Record Linux flash and BLE results, and a flood stall |
| `add6406` | `830f322` | Record Android disconnect-during-ON result |
