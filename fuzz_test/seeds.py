"""Public, hand-built viewer fixtures. Generator version 1."""
from pathlib import Path
import zlib

root = Path("seeds")
root.mkdir(exist_ok=True)
crc = zlib.crc32(b"AAAA")
assert crc == 0x9B0D08F1
packet = (b"DRL1" + bytes(4) + bytes.fromhex("010400000002000000")
          + crc.to_bytes(4, "little") + b"\x81A\xff" + bytes(12))
(root / "repeat").write_bytes(packet)
(root / "truncated").write_bytes(packet[:-1])
(root / "blocks").write_bytes(bytes.fromhex("72040c0800"))
(root / "zlib").write_bytes(zlib.compress(b"AAAA"))
import gzip
member = gzip.compress(b"AAAA", mtime=0)
(root / "gzip").write_bytes(member)
(root / "members").write_bytes(member + member)
(root / "bad-member").write_bytes(member + member[:-1])
for vector in (Path(__file__).parent.parent / "test" / "corpus").iterdir():
    if vector.is_file() and vector.suffix != ".py":
        (root / vector.name).write_bytes(vector.read_bytes())
