"""BLE flood test: a stuck link must not delay the release of IO04.

Sends bursts of unacknowledged writes, which can exhaust the controller's
receive buffers, and checks from the serial log that

  - every press still ends on time;
  - the output is released promptly on a disconnect during ON;
  - the board answers normally afterwards.

Disconnect IO04 from any target first: the output is switched many times.

Usage: venv/bin/python test/ble/ble_flood.py --port PORT [--burst 60]
           [--seconds 20] [--log FILE]
"""
import argparse
import asyncio
import re
import sys
import time

import ble_acceptance as b

LATE_MS = 20          # allowed error of a 300 ms press
EXTRA_MS = 1000       # allowed extra release delay on a loaded disconnect
EDGE = re.compile(r"\((\d+)\) oc_ctrl: state -> (\w+)")


async def limit(aw, t=5):
    return await asyncio.wait_for(aw, t)


async def flood(client, n):
    """False if the link stopped accepting writes."""
    for _ in range(n):
        try:
            await limit(client.write_gatt_char(b.RX, b"?", response=False), 4)
        except Exception:  # noqa: BLE001
            return False
    return True


async def try_send(c, data):
    try:
        return await limit(c.send(data)) is None
    except asyncio.TimeoutError:
        return False


def press_widths(lines):
    """Device-side width of each press; restarted presses are skipped."""
    widths, start = [], None
    for line in lines:
        for ms, state in EDGE.findall(line):
            if state == "PULSE":
                start = int(ms) if start is None else -1
            else:
                if start not in (None, -1):
                    widths.append(int(ms) - start)
                start = None
    return widths


async def suite(log, burst, seconds):
    async with b.connected() as cl:
        c = b.Central(cl)
        await limit(c.subscribe())
        await asyncio.sleep(0.3)
        m, end, rounds, stuck = log.mark(), time.monotonic() + seconds, 0, 0
        while time.monotonic() < end:
            rounds += 1
            try:
                await limit(cl.write_gatt_char(b.RX, b"P", response=False), 4)
            except Exception:  # noqa: BLE001
                pass
            stuck += not await flood(cl, burst)
            await asyncio.sleep(0.8)
        await asyncio.sleep(1)
        w = press_widths(log.since(m))
        late = [x for x in w if abs(x - b.PULSE_MS) > LATE_MS]
        b.record("presses end on time during the flood",
                 len(w) >= rounds // 2 and not late,
                 f"{len(w)} presses in {rounds} rounds, widths "
                 f"{min(w, default=None)}..{max(w, default=None)} ms, "
                 f"{len(late)} late, link stuck {stuck}x")
        b.record("answers after the flood", await try_send(c, b"?"))

    # BlueZ itself waits about 2 s before it drops a link, so compare a
    # disconnect under load with a quiet one.
    quiet = await release_delay(log, 0)
    loaded = await release_delay(log, burst)
    b.record("disconnect during ON and flood releases output",
             None not in (quiet, loaded) and loaded - quiet <= EXTRA_MS,
             f"after the disconnect call: quiet {quiet} ms, flood {loaded} ms")


async def release_delay(log, burst):
    """ms from the central's disconnect call to the release, or None."""
    await asyncio.sleep(1)
    async with b.connected() as cl:
        c = b.Central(cl)
        await limit(c.subscribe())
        await asyncio.sleep(0.3)
        if not await try_send(c, b"1"):
            return None
        await asyncio.sleep(0.3)
        m = log.mark()
        await flood(cl, burst)
        t0 = time.monotonic()
    await asyncio.sleep(3)
    t = [ts for ts, line in log.lines[m:] if "state -> OFF" in line]
    return round((t[0] - t0) * 1000) if t else None


async def run(port, burst, seconds, path):
    log = b.SerialLog(port)
    try:
        await suite(log, burst, seconds)
    except Exception as e:  # noqa: BLE001
        b.record("test completed", False, repr(e))
    log.close()
    with open(path, "w") as f:
        f.write("\n".join(t for _, t in log.lines) + "\n")
    bad = [r for r in b.results if not r[1]]
    print(f"\n{len(b.results) - len(bad)}/{len(b.results)} passed")
    return 1 if bad else 0


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", required=True)
    ap.add_argument("--burst", type=int, default=60)
    ap.add_argument("--seconds", type=float, default=20)
    ap.add_argument("--log", default="ble_flood.log")
    a = ap.parse_args()
    sys.exit(asyncio.run(run(a.port, a.burst, a.seconds, a.log)))
