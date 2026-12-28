"""BLE protocol acceptance test against the real board.

Acts as the central (instead of the Android app) and checks the Nordic
UART contract, timing and disconnect behaviour.  The serial console is
read at the same time (without resetting the board) so device-side
timestamps and GPIO readback can be checked.

This is protocol evidence only: it does not observe the LEDs or measure
IO04 electrically.

Usage:
    venv/bin/python test/ble/ble_acceptance.py [--port /dev/cu.X]
        [--log docs/evidence/ble_acceptance.log]
"""
import argparse
import asyncio
import contextlib
import re
import sys
import threading
import time

import serial
from bleak import BleakClient, BleakScanner
from bleak.exc import BleakError

NAME = "C3-OC-Control"
SVC = "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"
PULSE_MS = 300


# ---- Serial log reader ------------------------------------------------

class SerialLog:
    def __init__(self, port):
        self.lines = []
        self._stop = False
        s = serial.Serial()
        s.port, s.baudrate, s.timeout = port, 115200, 0.1
        s.dtr = False  # keep GPIO9 high
        s.rts = False  # keep EN high: do not reset the board
        s.open()
        self._s = s
        self._t = threading.Thread(target=self._run, daemon=True)
        self._t.start()

    def _run(self):
        buf = b""
        while not self._stop:
            buf += self._s.read(1024)
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                text = re.sub(r"\x1b\[[0-9;]*m", "",
                              line.decode("utf-8", "replace")).rstrip()
                self.lines.append((time.monotonic(), text))

    def mark(self):
        return len(self.lines)

    def since(self, mark):
        return [t for _, t in self.lines[mark:]]

    def close(self):
        self._stop = True
        self._t.join()
        self._s.close()


def device_ms(line):
    m = re.match(r"[IWE] \((\d+)\)", line)
    return int(m.group(1)) if m else None


# ---- Test harness -----------------------------------------------------

results = []


def record(name, ok, detail=""):
    results.append((name, ok, detail))
    print(f"{'PASS' if ok else 'FAIL'}  {name}  {detail}", flush=True)


class Central:
    def __init__(self, client):
        self.c = client
        self.notes = []  # (monotonic, text)
        self.event = asyncio.Event()

    def _on_notify(self, _h, data):
        self.notes.append((time.monotonic(), data.decode("latin-1")))
        self.event.set()

    async def subscribe(self):
        await self.c.start_notify(TX, self._on_notify)

    async def send(self, data, response=True):
        """Returns None on success or the error text."""
        try:
            await self.c.write_gatt_char(RX, data, response=response)
            return None
        except (BleakError, Exception) as e:  # noqa: BLE001
            return str(e)

    async def wait_notes(self, n, timeout=2.0):
        end = time.monotonic() + timeout
        while len(self.notes) < n and time.monotonic() < end:
            self.event.clear()
            try:
                await asyncio.wait_for(self.event.wait(),
                                       end - time.monotonic())
            except asyncio.TimeoutError:
                break
        return [t for _, t in self.notes[:n]]

    def clear(self):
        self.notes.clear()

    async def settle(self, quiet=0.3):
        """Wait until nothing arrives for `quiet` s, then clear.

        A reply may come just before or just after the write response, and
        BlueZ also reports a TX read as a notification, so counting notes
        does not tell whether the last reply has arrived.
        """
        n = -1
        while n != len(self.notes):
            n = len(self.notes)
            await asyncio.sleep(quiet)
        self.clear()

    async def read_state(self):
        return (await self.c.read_gatt_char(TX)).decode("latin-1")


async def find_device():
    print(f"Scanning for {NAME} ...", flush=True)
    dev = await BleakScanner.find_device_by_name(NAME, timeout=15.0)
    if not dev:
        raise SystemExit(f"{NAME} not found")
    return dev


@contextlib.asynccontextmanager
async def connected(tries=4):
    """Connected client.  Scans and connects can fail on a busy computer
    radio, so retry, and print every retry."""
    for i in range(1, tries + 1):
        client = None
        try:
            client = BleakClient(await find_device(), timeout=12)
            await client.connect()
            break
        except (SystemExit, BleakError, asyncio.TimeoutError) as e:
            print(f"RETRY connection attempt {i}/{tries} failed: {e!r}",
                  flush=True)
            if i == tries:
                raise RuntimeError("could not connect") from e
            await asyncio.sleep(1)
    try:
        yield client
    finally:
        await client.disconnect()


async def run(port, logfile, repeat=1, with_run=False):
    slog = SerialLog(port) if port else None
    try:
        for i in range(repeat):
            if repeat > 1:
                print(f"--- cycle {i + 1}/{repeat}", flush=True)
            await suite(slog, with_run)
    except Exception as e:  # noqa: BLE001
        record("suite completed", False, repr(e))
    if slog:
        slog.close()
        with open(logfile, "w") as f:
            f.write("\n".join(t for _, t in slog.lines) + "\n")
    failed = [r for r in results if not r[1]]
    print(f"\n{len(results) - len(failed)}/{len(results)} passed")
    return 1 if failed else 0


async def suite(slog, with_run=False):
    # ---- Session 1: protocol ------------------------------------------
    async with connected() as client:
        record("advertises name", True, f"{client.name} {client.address}")
        svc = client.services.get_service(SVC)
        record("NUS service discovered", svc is not None)
        rx = client.services.get_characteristic(RX)
        tx = client.services.get_characteristic(TX)
        record("RX properties", rx is not None and
               {"write", "write-without-response"} <= set(rx.properties),
               str(rx.properties if rx else None))
        record("TX properties", tx is not None and
               {"read", "notify"} <= set(tx.properties),
               str(tx.properties if tx else None))

        c = Central(client)
        record("TX read before subscribe", await c.read_state() == "OUT=OFF\r\n")
        await c.subscribe()
        await asyncio.sleep(0.3)

        async def expect(data, want, name, response=True, settle=1.0):
            c.clear()
            err = await c.send(data, response)
            got = await c.wait_notes(len(want), timeout=settle + 1)
            await asyncio.sleep(0.1)
            extra = [t for _, t in c.notes[len(want):]]
            ok = got == want and not extra
            record(name, ok, f"sent={data!r} got={got + extra} err={err}")
            return err

        await expect(b"?", ["OUT=OFF\r\n"], "STATUS when OFF")
        await expect(b"1", ["OUT=ON\r\n"], "ON")
        record("TX read reports ON", await c.read_state() == "OUT=ON\r\n")
        await expect(b"0", ["OUT=OFF\r\n"], "OFF")

        for data, name in [(b"1\r", "ON + CR"), (b"0\n", "OFF + LF"),
                           (b"?\r\n", "STATUS + CRLF"),
                           (b"1\r\n", "ON + CRLF"), (b"0", "OFF bare")]:
            want = {"1": "OUT=ON\r\n", "0": "OUT=OFF\r\n",
                    "?": "OUT=OFF\r\n"}[chr(data[0])]
            await expect(data, [want], f"line ending: {name}")

        for data, name in [(b"1", "ON (write without response)"),
                           (b"0", "OFF (write without response)")]:
            want = "OUT=ON\r\n" if data == b"1" else "OUT=OFF\r\n"
            await expect(data, [want], name, response=False)

        # Invalid input: ERR=UNKNOWN, ATT error, state unchanged.
        await c.send(b"1")
        await c.settle()
        for data, name in [(b"\x00", "NUL"), (b"\x01", "raw 0x01"),
                           (b"X", "X"), (b"10", "10"), (b"01", "01"),
                           (b"p", "lowercase p"), (b"1\n\r", "LFCR"),
                           (b"1\r\n0", "two commands"),
                           (b"1" * 20, "20-byte overflow"),
                           (b"\xff\xfe", "binary")]:
            err = await expect(data, ["ERR=UNKNOWN\r\n"], f"reject {name}")
            record(f"reject {name}: ATT error returned", err is not None,
                   (err or "")[:60])
        record("state unchanged after invalid input (ON)",
               await c.read_state() == "OUT=ON\r\n")
        err = await c.send(b"")
        await asyncio.sleep(0.5)
        record("reject empty write", err is not None or
               any("ERR=UNKNOWN" in t for _, t in c.notes),
               f"err={err} notes={[t for _, t in c.notes]}")
        record("state unchanged after empty write",
               await c.read_state() == "OUT=ON\r\n")
        await expect(b"0", ["OUT=OFF\r\n"], "OFF after invalid inputs")

        # ---- Timing --------------------------------------------------
        m = slog.mark() if slog else 0
        c.clear()
        t0 = time.monotonic()
        await c.send(b"P")
        got = await c.wait_notes(2, timeout=2)
        dt = (c.notes[1][0] - t0) * 1000 if len(c.notes) > 1 else -1
        record("PULSE replies PULSE then OFF",
               got == ["OUT=PULSE\r\n", "OUT=OFF\r\n"],
               f"got={got} host-observed {dt:.0f} ms")
        await asyncio.sleep(0.3)
        if slog:
            lines = slog.since(m)
            ts = [device_ms(l) for l in lines if "state -> " in l]
            width = ts[1] - ts[0] if len(ts) >= 2 else None
            record("device-side pulse width ~300 ms",
                   width is not None and abs(width - PULSE_MS) <= 5,
                   f"{width} ms")
            rb = [l for l in lines if "readback" in l]
            record("readback LOW while sinking",
                   any("level=0 (commanded PULSE)" in l for l in rb),
                   "; ".join(l.split(": ", 1)[-1] for l in rb))

        c.clear()
        await c.send(b"P")
        await asyncio.sleep(0.1)
        await c.send(b"1")
        await asyncio.sleep(PULSE_MS / 1000 + 0.4)
        texts = [t for _, t in c.notes]
        record("P then ON stays ON past old deadline",
               texts == ["OUT=PULSE\r\n", "OUT=ON\r\n"] and
               await c.read_state() == "OUT=ON\r\n", str(texts))
        await c.send(b"0")
        await c.settle()

        await c.send(b"P")
        await asyncio.sleep(0.05)
        await c.send(b"0")
        await asyncio.sleep(PULSE_MS / 1000 + 0.3)
        texts = [t for _, t in c.notes]
        record("P then OFF releases immediately, no late OFF",
               texts == ["OUT=PULSE\r\n", "OUT=OFF\r\n"], str(texts))

        m = slog.mark() if slog else 0
        c.clear()
        await c.send(b"P")
        await asyncio.sleep(0.2)
        await c.send(b"P")
        await c.wait_notes(3, timeout=2)
        texts = [t for _, t in c.notes]
        ok = texts == ["OUT=PULSE\r\n", "OUT=PULSE\r\n", "OUT=OFF\r\n"]
        detail = str(texts)
        if slog:
            await asyncio.sleep(0.2)
            ts = [(device_ms(l), l.rsplit("-> ", 1)[-1])
                  for l in slog.since(m) if "state -> " in l]
            # second PULSE is a transition too (generation bump)
            if len(ts) >= 3:
                width = ts[-1][0] - ts[1][0]
                ok = ok and abs(width - PULSE_MS) <= 5
                detail += f" release {width} ms after 2nd P"
        record("P then P restarts deadline", ok, detail)

        c.clear()
        t0 = time.monotonic()
        await c.send(b"P")
        await asyncio.sleep(0.15)
        await c.send(b"?")
        await c.wait_notes(3, timeout=2)
        texts = [t for _, t in c.notes]
        dt = (c.notes[-1][0] - t0) * 1000 if c.notes else -1
        record("query during pulse reports PULSE, no extension",
               texts == ["OUT=PULSE\r\n", "OUT=PULSE\r\n", "OUT=OFF\r\n"]
               and dt < PULSE_MS + 150, f"{texts} OFF at ~{dt:.0f} ms")

        # ---- '3': three presses ---------------------------------------
        await c.settle()  # also lets the serial log catch up
        m = slog.mark() if slog else 0
        c.clear()
        await c.send(b"3")
        await c.wait_notes(2, timeout=4)
        texts = [t for _, t in c.notes]
        ok = texts == ["OUT=PULSE\r\n", "OUT=OFF\r\n"]
        detail = str(texts)
        if slog:
            await asyncio.sleep(0.2)
            edges = [(device_ms(l), "out=asserted" in l)
                     for l in slog.since(m) if "state -> " in l]
            levels = [lv for _, lv in edges]
            ok = ok and levels == [True, False, True, False, True, False]
            detail += f" levels={levels}"
            if len(edges) == 6:
                d = [edges[i + 1][0] - edges[i][0] for i in range(5)]
                ok = ok and all(abs(x - PULSE_MS) <= 5 for x in d)
                detail += f" edges(ms)={d}"
        record("'3' gives three presses, replies PULSE then OFF", ok, detail)

        # ---- Threshold, ADC, run ---------------------------------------
        c.clear()
        await c.send(b"T")
        got = await c.wait_notes(1)
        m_thr = re.fullmatch(r"THR=(\d+)\r\n", got[0] if got else "")
        record("T reports threshold", m_thr is not None, str(got))
        old_thr = int(m_thr.group(1)) if m_thr else 1000
        await expect(b"T1250", ["THR=1250\r\n"], "T1250 sets threshold")
        await expect(b"T", ["THR=1250\r\n"], "T reports new threshold")
        for bad in (b"T0", b"T60001", b"T12a", b"T-5", b"t100", b"T1.2"):
            await expect(bad, ["ERR=UNKNOWN\r\n"], f"reject {bad!r}")
        await expect(b"T", ["THR=1250\r\n"], "threshold unchanged by rejects")

        c.clear()
        await c.send(b"A")
        got = await c.wait_notes(1)
        m_adc = re.fullmatch(r"ADC=(\d+)\r\n", got[0] if got else "")
        record("A reports a reading", m_adc is not None, str(got))

        if with_run:
            # Unreachable threshold: the run must end on its own (LIMIT/WRAP/
            # TIME) with the output released; replies stay <= 20 bytes.
            await expect(b"T60000", ["THR=60000\r\n"], "T60000")
            c.clear()
            t0 = time.monotonic()
            await c.send(b"R")
            final = None
            end = t0 + 120
            while time.monotonic() < end and final is None:
                await asyncio.sleep(0.5)
                for _, t in c.notes:
                    if re.match(r"(DONE|WRAP|LIMIT|TIME) N=\d+ \d+mV\r\n", t):
                        final = t
            texts = [t for _, t in c.notes]
            record("R runs and ends with a final reply",
                   final is not None and texts[0].startswith("RUN ") and
                   await c.read_state() == "OUT=OFF\r\n" and
                   all(len(t) <= 20 for t in texts),
                   f"{texts[0] if texts else None} ... {final!r} "
                   f"{len(texts)} msgs in {time.monotonic() - t0:.1f} s")

            c.clear()
            await c.send(b"R")
            await c.wait_notes(1)
            await asyncio.sleep(0.1)
            await c.send(b"?")
            await asyncio.sleep(0.3)
            await c.send(b"0")
            await asyncio.sleep(0.5)
            texts = [t for _, t in c.notes]
            record("? during run reports RUN; 0 cancels it",
                   "OUT=RUN\r\n" in texts and "OUT=OFF\r\n" in texts and
                   await c.read_state() == "OUT=OFF\r\n", str(texts))
        else:
            await expect(b"R", ["ERR=UNKNOWN\r\n"], "R rejected when disabled")
            record("R when disabled leaves the output OFF",
                   await c.read_state() == "OUT=OFF\r\n")
        await expect(f"T{old_thr}".encode(), [f"THR={old_thr}\r\n"],
                     "restore threshold")

        # ---- Flood: queue saturation ---------------------------------
        c.clear()
        await c.send(b"P")
        for _ in range(60):
            await c.send(b"?", response=False)
        await asyncio.sleep(1.0)
        texts = [t for _, t in c.notes]
        record("flood: pulse still expires, firmware responsive",
               "OUT=OFF\r\n" in texts and
               await c.read_state() == "OUT=OFF\r\n",
               f"{len(texts)} notes, {texts.count('ERR=BUSY' + chr(13) + chr(10))} BUSY")

        # ---- Disconnect during ON ------------------------------------
        await c.send(b"1")
        await c.wait_notes(len(c.notes) + 1)
        m = slog.mark() if slog else 0
    await asyncio.sleep(1.0)
    if slog:
        lines = slog.since(m)
        record("disconnect during ON releases output",
               any("ended: release" in l for l in lines) and
               any("state -> OFF" in l for l in lines),
               " | ".join(l.split(": ", 1)[-1] for l in lines
                          if any(k in l for k in
                                 ("disconnected", "release", "state ->",
                                  "readback", "advertising"))))

    # ---- Session 2: reconnect in OFF, disconnect during pulse ---------
    async with connected() as client:
        c = Central(client)
        record("reconnect: TX read reports OFF",
               await c.read_state() == "OUT=OFF\r\n")
        await c.subscribe()
        await asyncio.sleep(0.2)
        await c.send(b"P")
        m = slog.mark() if slog else 0
    await asyncio.sleep(1.0)
    if slog:
        lines = slog.since(m)
        record("disconnect during PULSE releases output",
               any("state -> OFF" in l for l in lines),
               " | ".join(l.split(": ", 1)[-1] for l in lines
                          if "state ->" in l or "disconnected" in l))


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port")
    ap.add_argument("--log", default="docs/evidence/ble_acceptance_serial.log")
    ap.add_argument("--repeat", type=int, default=1,
                    help="run the suite N times on one serial session (soak)")
    ap.add_argument("--run", action="store_true",
                    help="firmware has OC_RUN_ENABLE: test R itself")
    a = ap.parse_args()
    sys.exit(asyncio.run(run(a.port, a.log, a.repeat, a.run)))
