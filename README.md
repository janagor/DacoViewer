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
`3f6c735b0a4b9898bdbc324ff3d38d5e64e54b3f`. Omit the codec option for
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

## Trace a static PNG

Open [worked.png](test/corpus/worked.png). Click the bottom-right pixel
and choose **R**. The first coordinate is (0, 0). At (1, 1) the left,
above and upper-left red values are 110, 90 and 88. **Filter** shows how
Paeth estimates 112 and chooses 110. Adding the residual 10 gives red 120.
Click a predictor input to follow it and use the pixel breadcrumb to return.

**Row bytes** shows the filter marker at inflated byte 7 and the residual
at 11. The reconstructed raster offset is 9. **LZ77** identifies literal
12. **Huffman / block** shows its fixed code and searchable alphabets.
**IDAT** locates logical bits [107, 115) in two physical spans, [1683, 1688)
and [1784, 1787). The ribbon follows transmission order, with bit 0 at the
least significant end of each byte. Click a fragment to reveal it in the
file. In **File view**, click a bit or tree packet to navigate back to
the samples. A checksum or header describes its enclosing scope.

Try [overlap.png](test/corpus/overlap.png) to follow a match one byte at a
time. The history shows up to 32 KiB of earlier filtered bytes. An arrow
connects distinct source and destination pixels. When the source is a
filter marker, the inspector shows its byte offset and **Follow marker**
opens that scanline. A shared instruction can produce many residuals
or a single byte containing several samples. Its bit length belongs to the
instruction as a whole. Stored blocks point directly to the selected
payload byte. The original file cannot reveal discarded encoder choices.

- Hover for the full-resolution sample. Click to pin, then use the arrow
  keys. Drag a rectangle for separate scanline intervals up to 64 × 64.
  Escape clears a hover or dependency before releasing the selection.
- Wheel to zoom, Shift-drag or right-drag to pan, and click the thumbnail
  to move the viewport. The views share a transform. On narrow windows
  switch between **Residuals** and **Raster**. Following a dependency or
  stepping to a sample outside the viewport brings that destination into
  view. Panning alone leaves the selection where it was.
- A solid outline marks the selection. Dashed outlines show predictor
  inputs. Blue and amber show negative and positive signed residuals.
  **Unsigned** displays magnitudes from 0 to 255. Alpha is inspected like
  any other channel. Display colors use integer scaling to RGBA8 without
  color management. The stored sample and any transparency key retain
  their original precision.
- In **LZ77**, green marks the current instruction’s output. The raster
  highlights each pixel with at least one affected byte. The residual
  pane highlights only the displayed channel and byte. A match can end
  partway through a pixel, so these highlights can differ.
- Use [packed.png](test/corpus/packed.png) to inspect a packed byte before
  extracting a sample, [grayalpha.png](test/corpus/grayalpha.png) to
  switch between high and low bytes and [passes.png](test/corpus/passes.png)
  for Adam7. Predictors use the previous row of the same pass. A filter
  marker highlights only the horizontal positions in its pass row. Its
  Pixel and Filter panels give the scanline, filter type and inflated
  marker offset. Reverse navigation to a shared sample byte starts at
  its first sample. The **↩ Pixel**
  button returns to the pinned coordinate and channel after following
  dependencies, including a jump through **File view**.
- **Play**, **Back**, **Step** and the timeline use one cursor. **This pixel**
  follows the six stages. Pixel and row steps follow the scan order.
  Token and block steps follow the recorded stream. An empty block
  retains its boundaries and construction in **Huffman / block**, with
  no pixel highlight. Animation is explanatory. The byte counts and filter
  and block distributions are final totals after validation.

### Compare filters on desktop

Choose a fixed filter and click **Experiment**. The worker calls the
public dacoexec PNG encoder with a 32 KiB IDAT target, decodes the result,
then checks the layout, samples, palette, transparency and interlace.
A failed candidate is discarded. Switching runs returns to the pinned
coordinate, channel and byte even when viewing a dependency such as a
filter marker. The new run has its own token and bit positions
and plays from samples toward bits. **Inspect file** restores the
original. No file is written. Ancillary metadata other than transparency
is omitted. Compare both whole PNG size and IDAT body size. Timing
covers the encoder call only.

**Adaptive estimate** scores all five predictors on the active scanline.
Use row steps to compare rows. The score sums absolute signed residuals,
breaking ties in PNG filter-number order. A smaller score does not
guarantee smaller compressed output. The public writer supports one
filter per run. Adaptive output and browser encoding are unavailable.

### PNG limits and measurements

The worker retains one original and at most one candidate. Raster and
decoder scratch each have a 16 MiB ceiling. Inflated rows count against
the remaining output allowance. The IDAT segment map and chunk tree
share the metadata budget. If the complete map cannot fit, navigation
falls back to the file view. The interactive trace reserves up to one
quarter of the remaining metadata allowance, capped at 8 MiB. A miss can
replay the bounded zlib stream, retaining one block and at most 25
neighboring tokens. At actual size and above, the viewer assembles
full-resolution tiles of up to 512 × 512 samples, one reply at a time.
The viewport holds up to 4,194,304 samples, with coarser sampling for
zoomed-out overviews. Coordinates always resolve against the full raster.
The scanline window holds 96 bytes. If raster or work limits
prevent selection, the inspector still shows available chunks and file
bytes. CRC or Adler-32 failures leave any delivered bytes provisional.

Linux x86-64, Intel Core i5-12450H, GCC release, Qt 6.11.0 offscreen
software renderer. Times below are medians of three processes. Peak RSS
is the largest process high-water mark including Qt and the worker.
Pin latency ends at the next rendered frame after the worker reply.
Replay forces a trace miss at the final pixel. Cancellation includes
joining the worker after receiving the initial file page.

| PNG | Peak RSS (KiB) | Pin to frame (ms) | Replay (ms) | Cancel (ms) |
| --- | ---: | ---: | ---: | ---: |
| 2 × 2 RGB worked example | 100876 | 40.37 | 0.25 | 0.09 |
| 2048 × 1024 RGBA random, stored | 180012 | 58.30 | 35.24 | 3.37 |
| 2048 × 1024 RGBA zeros, dynamic | 170932 | 49.15 | 58.18 | 2.94 |

Build with GUI, codecs and `-DDACOVIEWER_BUILD_BENCHMARKS=ON`, then run

```sh
python3 benchmarks/png.py out/random.png
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
for image in test/corpus/worked.png out/random.png test/corpus/trace.png; do
    out/build/expanded-viewer/dacoviewer --benchmark-png "$PWD/$image"
done
```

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
