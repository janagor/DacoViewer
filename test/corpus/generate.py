"""Generate small local fixtures using independent command line tools."""
import io
import bz2
import gzip
import lzma
import os
import struct
import subprocess
import tarfile
import tempfile
import zipfile
import zlib
from pathlib import Path


def tool(*args, data=b''):
    return subprocess.run(args, input=data, capture_output=True, check=True).stdout


def chunk(name, body):
    return struct.pack('>I', len(body)) + name + body + struct.pack('>I', zlib.crc32(name + body))


def generate():
    data = b'ABCD'
    with zipfile.ZipFile('two.zip', 'w') as archive:
        archive.writestr(zipfile.ZipInfo('same'), b'first')
        archive.writestr(zipfile.ZipInfo('same'), data, zipfile.ZIP_DEFLATED)
    path = Path('two.zip')
    wire, end = path.read_bytes()[:-22], path.read_bytes()[-22:]
    record = struct.pack('<4sQHHIIQQ', b'PK\x06\x06', 44, 45, 45, 0, 0, 2, 2) + struct.pack('<QQ', *struct.unpack('<II', end[12:20]))
    locator = struct.pack('<4sIQI', b'PK\x06\x07', 0, len(wire), 1)
    Path('wide.zip').write_bytes(wire + record + locator + end[:8] + bytes([255]) * 12 + end[-2:])
    with tarfile.open('sample.tar', 'w', format=tarfile.PAX_FORMAT) as tar:
        info = tarfile.TarInfo('a' * 110)
        info.size = len(data)
        tar.addfile(info, io.BytesIO(data))
    tarbytes = Path('sample.tar').read_bytes()
    with tarfile.open('override.tar', 'w', format=tarfile.PAX_FORMAT) as tar:
        member = tarfile.TarInfo('before')
        member.pax_headers = {'path': 'after', 'size': '4'}
        member.size = 4
        tar.addfile(member, io.BytesIO(data))
    tarbytes = bytearray(Path('override.tar').read_bytes())
    # The pax size overrides this physical size. Recompute the ustar header sum.
    tarbytes[1024+124:1024+136] = b'00000000001\0'
    tarbytes[1024+148:1024+156] = b' ' * 8
    tarbytes[1024+148:1024+156] = b'%06o\0 ' % sum(tarbytes[1024:1536])
    Path('override.tar').write_bytes(tarbytes)
    Path('wrapped.tgz').write_bytes(gzip.compress(tarbytes, mtime=0))
    Path('wrapped.tbz').write_bytes(bz2.compress(tarbytes))
    class Pipe(io.BytesIO):
        def seekable(self):
            return False

        def seek(self, *args):
            raise io.UnsupportedOperation()

    pipe = Pipe()
    with zipfile.ZipFile(pipe, 'w') as archive:
        archive.writestr(zipfile.ZipInfo('name'), data, zipfile.ZIP_DEFLATED)
    signed = pipe.getvalue()
    Path('signed.zip').write_bytes(signed)
    unsigned = signed.replace(b'PK\x07\x08', b'')
    ptr = struct.unpack('<I', unsigned[-6:-2])[0]
    Path('unsigned.zip').write_bytes(unsigned[:-6]+struct.pack('<I', ptr-4)+unsigned[-2:])
    pixels = bytes.fromhex('ff000000ff00')
    z = zlib.compress(b'\0' + pixels)
    Path('split.png').write_bytes(bytes.fromhex('89504e470d0a1a0a') +
        chunk(b'IHDR', struct.pack('>IIBBBBB', 2, 1, 8, 2, 0, 0, 0)) +
        chunk(b'IDAT', z[:1]) + chunk(b'IDAT', z[1:]) + chunk(b'IEND', b''))
    Path('sample.qoi').write_bytes(b'qoif' + struct.pack('>IIBB', 2, 1, 3, 0)
        + b'\xfe' + pixels[:3] + b'\xfe' + pixels[3:] + bytes(7) + b'\1')
    # RGBA (10,20,30,40) hashes to 12. DIFF adds (+1,-1,0), LUMA
    # adds (+2,+3,+5), RUN repeats that pixel three times, INDEX recalls 12.
    Path('mixed.qoi').write_bytes(b'qoif' + struct.pack('>IIBB', 7, 1, 4, 0)
        + bytes.fromhex('ff0a141e28 76 a37a c2 0c') + bytes(7) + b'\1')
    Path('sample.gif').write_bytes(tool('magick', '-size', '2x1', 'xc:red', 'xc:lime', 'gif:-'))
    Path('sample.tif').write_bytes(tool('magick', '-size', '2x1', 'xc:red', 'xc:lime', '-depth', '8', '-type', 'TrueColor', '-compress', 'None', 'tiff:-'))
    for dest, compression in [('wide.tif', 'LZW'), ('packed.tif', 'RLE'), ('flate.tif', 'Zip')]:
        Path(dest).write_bytes(tool('magick', '-size', '2x1', 'xc:red', '-depth', '8', '-type', 'TrueColor',
                                    '-define', 'tiff:endian=msb', '-compress', compression,
                                    'tiff64:-' if dest == 'wide.tif' else 'tiff:-'))
    Path('adam.png').write_bytes(tool('magick', '-size', '2x1', 'xc:red', '-strip', '-interlace', 'PNG', 'PNG24:-'))
    Path('tiles.tif').write_bytes(tool('magick', '-size', '17x2', 'xc:red', '-depth', '8', '-type', 'TrueColor',
                                    '-define', 'tiff:tile-geometry=16x16', '-interlace', 'plane', '-compress', 'None', 'tiff:-'))

    def png(name, color, depth, extra, raw):
        Path(name).write_bytes(bytes.fromhex('89504e470d0a1a0a') +
            chunk(b'IHDR', struct.pack('>IIBBBBB', 2, 1, depth, color, 0, 0, 0)) +
            extra + chunk(b'IDAT', zlib.compress(b'\0' + raw)) + chunk(b'IEND', b''))
    png('palette.png', 3, 1, chunk(b'PLTE', pixels) + chunk(b'tRNS', b'\x11\xff'), b'\x40')
    png('key.png', 2, 16, chunk(b'tRNS', bytes.fromhex('123456789abc')), bytes.fromhex('123456789abcffffffffffff'))
    png('gray.png', 0, 16, chunk(b'tRNS', b'\x12\x34'), bytes.fromhex('1234ffff'))
    Path('sample.zst').write_bytes(tool('zstd', '-q', '-c', data=data))
    Path('sample.br').write_bytes(tool('brotli', '-c', data=data))
    Path('sample.lzma').write_bytes(lzma.compress(data, format=lzma.FORMAT_ALONE))
    Path('sample.xz').write_bytes(lzma.compress(data))
    for label, method in [('raw1', lzma.FILTER_LZMA1), ('raw2', lzma.FILTER_LZMA2)]:
        Path(label).write_bytes(lzma.compress(data, format=lzma.FORMAT_RAW, filters=[dict(id=method, dict_size=4096)]))
    Path('unchecked.xz').write_bytes(lzma.compress(data, check=lzma.CHECK_NONE))
    Path('delta.xz').write_bytes(lzma.compress(data, check=lzma.CHECK_CRC32, filters=[
        dict(id=lzma.FILTER_ARM), dict(id=lzma.FILTER_DELTA, dist=1), dict(id=lzma.FILTER_LZMA2, dict_size=4096)]))
    samples = struct.pack('<hhhh', -32768, 0, 32767, 1)
    Path('sample.flac').write_bytes(tool('flac', '--silent', '--no-padding', '--no-seektable',
        '--force-raw-format', '--endian=little', '--sign=signed', '--channels=1', '--bps=16',
        '--sample-rate=8000', '-c', '-', data=samples))
    Path('stereo.flac').write_bytes(tool('flac', '--silent', '--no-padding', '--no-seektable',
        '--force-raw-format', '--endian=little', '--sign=signed', '--channels=2', '--bps=16',
        '--sample-rate=8000', '-c', '-', data=samples))
    Path('dispose.gif').write_bytes(tool('magick', '-size', '2x1', '-dispose', 'None', 'xc:red',
        '-dispose', 'Previous', 'xc:lime', '-dispose', 'Background', 'xc:none', 'gif:-'))
    Path('frames.zst').write_bytes(tool('zstd', '-q', '--no-check', '-c', data=b'first') +
        bytes.fromhex('502a4d180100000000') + Path('sample.zst').read_bytes())
    Path('streams.xz').write_bytes(lzma.compress(b'first', check=lzma.CHECK_NONE) +
        bytes(4) + Path('sample.xz').read_bytes())
    with tempfile.TemporaryDirectory() as temp:
        dest = Path('sample.7z').resolve()
        plain = Path('copy.7z').resolve()
        large = Path('prefix.7z').resolve()
        os.chdir(temp)
        Path('a').write_bytes(b'first')
        Path('b').write_bytes(data)
        tool('7zz', 'a', '-mtm=off', '-m0=LZMA2:d=12', '-ms=on', '-mhc=on', str(Path('data.7z')), 'a', 'b')
        dest.write_bytes(Path('data.7z').read_bytes())
        tool('7zz', 'a', '-mtm=off', '-m0=Copy', '-ms=off', '-mhc=off', 'copy.7z', 'b')
        plain.write_bytes(Path('copy.7z').read_bytes())
        Path('a').write_bytes(bytes(8 << 20))
        tool('7zz', 'a', '-mtm=off', '-m0=LZMA2:d=12', '-ms=on', '-mhc=on', 'prefix.7z', 'a', 'b')
        large.write_bytes(Path('prefix.7z').read_bytes())


if __name__ == '__main__':
    os.chdir(Path(__file__).parent)
    generate()
