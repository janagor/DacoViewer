# DacoViewer

Inspect compressed files locally in a Qt Quick desktop window. The C++20
engine also builds without Qt. See [building and checks](README_building.md).

```sh
nix develop
cmake --preset unixlike-clang-debug -B out/build/viewer \
  -DDACOVIEWER_BUILD_GUI=ON -DDACOVIEWER_WITH_DACOEXEC=ON \
  -DCMAKE_PREFIX_PATH="$DACOEXEC_PREFIX"
cmake --build out/build/viewer
ctest --test-dir out/build/viewer --output-on-failure
out/build/viewer/dacoviewer
```

Set DACOEXEC_PREFIX to a local installation of dacoexec at
`17f8785bf31492efd719e5484ebb70156cda5133`. Omit the codec option for
DRL1 structure inspection without checksum validation or decoded bytes.

Open a file with Ctrl+O. Expand a DRL1 frame, select a packet and enable
Bits to see which input bits it occupies. Select a preview byte to jump
back to its source. Verify the integrity count before relying on output.
Unknown files open as raw bytes. Enter a decimal offset or a hex offset
beginning with 0x to move the input window, even beyond the analysis cap.

The default analysis budget is 32 MiB of input, 16 MiB per DRL1 frame,
64 MiB total output and a 1 MiB preview. Record retention stops at
100,000 records or the estimated 32 MiB metadata budget. Omitted records
are counted. The file cache holds up to 128 pages of 64 KiB each.

| Format | Selection and validation with dacoexec |
| --- | --- |
| DRL1 | Magic, packet index, frame CRC32 and exact END |
| zlib | Header hint, explicit override, Adler-32 and strict EOF. Preset dictionaries are unsupported. |
| Raw DEFLATE | Explicit only. Structural completion has no integrity checksum. |
| gzip | Magic, optional fields, per-member CRC32 and ISIZE. Concatenation is allowed. Other suffixes fail. |

Decoded data can be provisional until its trailer is checked. An invalid
second gzip member preserves the verified prefix of the first.
