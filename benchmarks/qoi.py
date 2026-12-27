"""Generate 2048 × 1024 RGBA streams for --benchmark-qoi."""
import random
import struct
import sys
from pathlib import Path

output = Path(sys.argv[1])
output.mkdir(parents=True, exist_ok=True)
width, height = 2048, 1024
header = struct.pack(">4sIIBB", b"qoif", width, height, 4, 0)
marker = bytes(7) + b"\x01"
count = width * height
runs, tail = divmod(count, 62)
packets = b"\xfd" * runs + (bytes([0xbf + tail]) if tail else b"")
(output / "runs.qoi").write_bytes(header + packets + marker)
random_pixels = random.Random(42).randbytes(4 * count)
packets = bytearray(count * 5)
packets[::5] = b"\xff" * count
for channel in range(4):
    packets[1+channel::5] = random_pixels[channel::4]
(output / "random.qoi").write_bytes(header + packets + marker)
