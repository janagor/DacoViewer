"""PNG known answers. Generate from this directory using Python and zlib."""
from pathlib import Path
import struct
import zlib


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def write(name, width, height, depth, color, rows, *, level=6, split=0, adam=False, corrupt=False):
    header = struct.pack(">IIBBBBB", width, height, depth, color, 0, 0, adam)
    payload = bytearray(zlib.compress(rows, level))
    if corrupt:
        payload[-1] ^= 1
    step = split or len(payload)
    chunks = [chunk(b"IDAT", payload[i:i+step]) for i in range(0, len(payload), step)]
    Path(name + ".png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                                  + b"".join(chunks) + chunk(b"IEND", b""))


# Top red samples 88,90 and left red 110. Paeth predicts 110.
worked = bytes([0,88,0,1,90,4,5,4,22,10,10,10,2,3])
for name, split in (("worked", 1), ("worked2", 4), ("worked3", 0)):
    write(name, 2, 2, 8, 2, worked, split=split)
write("adler", 2, 2, 8, 2, worked, corrupt=True)
write("stored", 2, 2, 8, 2, worked, level=0, split=3)
write("overlap", 40, 4, 8, 6, bytes(4 * 161), split=1)
write("filters", 3, 5, 8, 0, bytes.fromhex("00 000000 01 fa0cff 02 06faff 03 0a0500 04 000000"))
write("grayalpha", 2, 1, 16, 4, bytes.fromhex("00 12340000 1235ffff"))
write("packed", 3, 2, 2, 0, bytes.fromhex("00 1b 02 03"))
write("nibbles", 3, 1, 4, 0, bytes.fromhex("00 12 3f"))
write("passes", 5, 5, 1, 0, bytes.fromhex("00 80 00 80 00 c0 00 80 02 00 00 e0 00 c0 02 00 02 00 00 f8 02 00"), adam=True)

# Suggested palette on truecolor input, retained independently of sample data.
rgb = Path("worked3.png").read_bytes()
Path("suggested.png").write_bytes(rgb[:33] + chunk(b"PLTE", b"\x10\x20\x30") + rgb[33:])

# Paeth p=6 is equally close to 9 and 3. Prefer left, then above over corner.
write("ties", 4, 2, 8, 0, bytes.fromhex("00 03 00 03 09 04 06 01 f6 02"))

# A non-final payload followed by an empty final stored block.
z = bytearray(zlib.compress(worked, 0))
z[2] &= 0xfe
z[-4:-4] = bytes.fromhex("01 0000 ffff")
assert zlib.decompress(z) == worked
Path("empty-block.png").write_bytes(rgb[:33] + chunk(b"IDAT", z) + chunk(b"IEND", b""))
