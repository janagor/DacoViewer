# DacoViewer

Inspect compressed files locally in a Qt Quick desktop window. The C++20
engine also builds without Qt. See [building and checks](README_building.md).

```sh
nix develop
cmake --preset unixlike-clang-debug -B out/build/expanded-viewer \
  -DDACOVIEWER_BUILD_GUI=ON -DDACOVIEWER_WITH_DACOEXEC=ON \
  -DCMAKE_PREFIX_PATH="$DACOEXEC_PREFIX"
cmake --build out/build/expanded-viewer
ctest --test-dir out/build/expanded-viewer --output-on-failure
out/build/expanded-viewer/dacoviewer
```

Set DACOEXEC_PREFIX to a local installation of dacoexec at
`fbec60aa4baa233c13ceff2bb9d66925c0d81ec5`. Omit the codec option for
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
| ZIP / ZIP64 | Detect ordinary and fixed ZIP64 headers. Single disk, Store and DEFLATE, optional descriptors. Verify the selected file against its size and CRC32. |
| TAR / pax | Detect ustar. Select TAR + gzip or TAR + bzip2 explicitly. Regular files and directories only. Plain TAR checks headers. Wrapped archives also check the outer stream. |
| QOI | Detect the signature, inspect opcodes and view RGB or RGBA. No checksum. |
| PNG | Detect static images, including indexed, packed and Adam7. Check chunk CRCs and zlib. APNG is unsupported. |
| GIF | Detect GIF87a and GIF89a. Inspect composited RGBA frames, palettes, delay, interlace and disposal. No checksum. |
| TIFF / BigTIFF | Detect either byte order. Inspect directories and selected pages with raw, PackBits, LZW or DEFLATE compression. Verified bytes cover DEFLATE bands only. There is no whole-image checksum. |
| Zstandard | Detect ordinary and skippable frames, concatenation and optional checksums. External dictionaries are unsupported. |
| LZMA | Choose .lzma explicitly, or Raw LZMA1 and supply dictionary bytes, lc, lp, pb and optional output length. No checksum. |
| LZMA2 / XZ | Raw LZMA2 needs an explicit dictionary size. Detect XZ, including concatenation and optional Delta, ARM or PowerPC filters. Block checks can be absent, CRC32 or CRC64. |
| Brotli | Select one stream explicitly. No signature or checksum. |
| FLAC | Detect native FLAC. View signed PCM extrema by channel, frame checks and the optional STREAMINFO digest. |
| 7z | Detect single-volume Copy, LZMA and LZMA2 with plain or encoded headers. Selected files can share a solid folder. Show packed, folder and file CRCs where supplied. |

### Try the expanded inspector

1. Open [wide.zip](test/corpus/wide.zip). Select the **second** entry named
   `same` and choose **Inspect selection**. Its four decoded bytes spell
   `ABCD`. Expand the entry and Payload to inspect the DEFLATE tokens.
   Archives use entry order, so duplicate names remain distinct. Names
   are escaped and never used as paths. Encrypted and split archives
   are outside the supported profiles.
2. Open [split.png](test/corpus/split.png) and hover over the preview
   to read sampled coordinates and RGBA values. Its zlib stream spans
   two IDAT bodies. Decoded samples retain the image's original depth.
   For TIFF pages and GIF frames use **Inspect selection** to change the
   initial page or frame. With [frames.zst](test/corpus/frames.zst) or
   [streams.xz](test/corpus/streams.xz), choose the second stream and
   **Inspect selection** to verify its four bytes independently of the
   unchecked first stream. Open [sample.flac](test/corpus/sample.flac)
   for the per-channel waveform and select a channel to see signed extrema.
3. Choose **Raw LZMA1**, open [raw1](test/corpus/raw1), set the dictionary
   to 4096 bytes, keep lc 3, lp 0 and pb 2, leave output size blank and
   click **Apply**. The output is `ABCD`. Return to **Detect format** before
   opening an unrelated file. Names and extensions never select a decoder.

ZIP, TIFF and 7z use bounded reads at absolute offsets. Directories and
payloads can lie beyond the input budget. Reading their pages still has
to fit that budget. Wire statistics cover the initial input window.
The other added readers use a snapshot of up to 32 MiB on desktop or
16 MiB in a browser, even with the larger desktop budget enabled.

Raster samples or one GIF canvas are capped at 16 MiB. The viewer keeps
the layout and structural records when a valid image exceeds the raster
or scratch limit. For example, [mixed.tif](test/corpus/mixed.tif) has
three pages. The first opens normally. The second exceeds the raster
limit and the third requires too much scratch. Preview images fit within
112 × 112 pixels. Dictionary and window limits are 16 MiB. Wrapped TAR
temporarily expands up to 32 MiB.
Selecting a Zstandard frame or XZ stream charges both the initial scan
and the selected output to the same output budget. GIF replay, TAR scans
and solid-folder decoding charge skipped data to the work budget. An oversized sample may yield
only metadata or a limit diagnostic. Browser and Linux builds share the
same profiles. Their memory limits can lead to different results.

Decoded data can be provisional until its trailer is checked. An invalid
second gzip member preserves the verified prefix of the first.

Use Statistics to compare wire and delivered entropy. In archives the
wire count covers the container and the decoded count covers the selected
file. Top-level replay and encoder comparisons are limited to the original
raw, DRL1 and DEFLATE-family views. Previous, Next and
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

The worker caps each input pass at 16 MiB and delivered output at 32 MiB.
It keeps a 256 KiB preview and up to 4,096 records within an estimated
2 MiB metadata budget. Comparison experiments and larger desktop budgets
are disabled. Safari and mobile browsers have not been qualified.
