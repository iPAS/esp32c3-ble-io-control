"""Reset the board (RTS->EN, DTR released so GPIO9 stays high) and save
the serial log without ANSI colour codes.

Usage: python scripts/capture_log.py PORT SECONDS OUTFILE [--no-reset]
"""
import re
import sys
import time

import serial

port, secs, out = sys.argv[1], float(sys.argv[2]), sys.argv[3]
s = serial.Serial(port, 115200, timeout=0.1)
s.dtr = False
if "--no-reset" not in sys.argv:
    s.rts = True
    time.sleep(0.2)
    s.rts = False
data = bytearray()
end = time.time() + secs
while time.time() < end:
    data += s.read(4096)
s.close()
text = re.sub(r"\x1b\[[0-9;]*m", "", data.decode("utf-8", "replace"))
with open(out, "w") as f:
    f.write(text)
print(text, end="")
