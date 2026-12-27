"""Generate a high-entropy 8 MiB packed raster with reproducible stored blocks."""
import random
import struct
import sys
import zlib
from pathlib import Path


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


rng = random.Random(42)
header = struct.pack(">IIBBBBB", 2048, 1024, 8, 6, 0, 0, 0)
rows = b"".join(b"\0" + rng.randbytes(8192) for _ in range(1024))
Path(sys.argv[1]).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                             + chunk(b"IDAT", zlib.compress(rows, 0)) + chunk(b"IEND", b""))
