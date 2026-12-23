"""Stream the serial console to stdout and a file, line-buffered.
Opening the port resets the board on macOS (CH343 auto-reset).

Usage: python scripts/live_log.py PORT OUTFILE [SECONDS]
"""
import re
import sys
import time

import serial

port, out = sys.argv[1], sys.argv[2]
secs = float(sys.argv[3]) if len(sys.argv) > 3 else 1e9
s = serial.Serial()
s.port, s.baudrate, s.timeout = port, 115200, 0.2
s.dtr = False
s.rts = False
s.open()
end = time.time() + secs
buf = b""
with open(out, "w", buffering=1) as f:
    while time.time() < end:
        buf += s.read(1024)
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            text = re.sub(r"\x1b\[[0-9;]*m", "", line.decode("utf-8", "replace")).rstrip()
            stamp = time.strftime("%H:%M:%S")
            f.write(f"{stamp} {text}\n")
