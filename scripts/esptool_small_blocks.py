"""Run esptool with small flash-data packets.

Workaround for a host USB path (observed: macOS 26 AppleUSBCDC + CH343
1a86:55d3 behind a USB hub) that corrupts host-to-board packets of 1 KB
or more: the ROM loader answers 0x0105 "format of the received message
is invalid" and the stub upload fails with checksum 0x0107.

Usage: python esptool_small_blocks.py [esptool args...]
Env:   OC_FLASH_BLOCK  data block size in bytes (default 0x100)
"""
import os
import sys

import esptool.loader as loader

loader.ESPLoader.FLASH_WRITE_SIZE = int(os.environ.get("OC_FLASH_BLOCK", "0x100"), 0)

import esptool  # noqa: E402  (after the patch)

sys.argv = ["esptool"] + sys.argv[1:]
esptool._main()
