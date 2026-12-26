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
Leading zeros preserve decimal notation. Replay accepts offsets inside the
current analysis budget and stops any active packet playback.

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

Use Statistics to compare wire and delivered entropy. Previous, Next and
Play step through retained packets. Enter an offset and choose Replay here
to retain later detail. The 512 MiB checkbox explicitly increases the input
and output caps. Compare runs four sequential DRL1 and zlib experiments
for local files up to 1 MiB and retains only round-trip-checked wire bytes.
Selecting an experiment opens its encoding. Reopen returns to the original.
Partial framing counts include only the retained fields. Unknown bits
may contain more framing or packet data.

See [dependency setup](README_dependencies.md), [design](README_design.md)
and [quality checks](test/quality.md). The Linux install expects the same
Qt runtime, platform plugin and QML imports available at build time.
Windows and macOS have unverified build presets.

## Browser

Follow the [WebAssembly build and local serving instructions](README_building.md#webassembly-engine)
to run the same Qt Quick inspector in Chromium or Firefox. After startup,
choose a local file with Open. The dedicated worker reads 64 KiB slices
on demand. There is no upload or local application database. Closing the
tab releases the session. A dedicated worker, WebAssembly, FileReaderSync
and the graphics features required by Qt Quick are necessary.

The worker processes up to 16 MiB of input and 32 MiB of delivered output.
It keeps a 256 KiB preview and up to 4,096 records within an estimated
2 MiB metadata budget. Comparison experiments and larger desktop budgets
are disabled. Safari and mobile browsers have not been qualified.
