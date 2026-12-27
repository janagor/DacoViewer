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
| QOI | Trace RGB and RGBA pixels, cache history and packets. Compare a verified desktop encoding. No checksum. |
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

## Trace a QOI pixel

Open [mixed.qoi](test/corpus/mixed.qoi) in **Detect format**. The first
pixel is pinned at **Bitstream**. Choose any of the five steps, or play
**This pixel** from left to right. Click the raster to change the pin,
use the arrow keys to move it, or drag a region up to 64 × 64 pixels.
A region uses its upper-left pixel for the explanation. The mouse wheel
zooms, Shift-drag or right-drag pans, and the thumbnail recenters the view.
Drag the divider to adjust the image share. Below 1000 pixels wide the
panes stack and the visualization scrolls.

| Pixel x on row 0 | File bytes, inclusive | Hex | What to look for |
| --- | --- | --- | --- |
| 0 | 14–18 | FF 0A 14 1E 28 | RGBA replaces initial opaque black with (10, 20, 30, 40) and writes slot 12. |
| 1 | 19 | 76 | DIFF adds (+1, −1, 0), retaining alpha. |
| 2 | 20–21 | A3 7A | LUMA adds (+2, +3, +5), producing (13, 22, 35, 40). |
| 3–5 | 22 | C2 | RUN copies that color three times. |
| 6 | 23 | 0C | INDEX reads slot 12 before updating the cache. |

1. Click (6, 0) and choose **Reconstruction**. **Follow source** takes
   you to (0, 0). The return button restores the original pixel and
   step. In **Color cache**, switch between **Before** and **After**,
   hover to read RGBA, or click a slot to inspect its origin without
   moving the pin. **Go to source** follows that origin. R marks a read,
   W a write and × a replacement. A dot marks a populated slot, including
   stored transparent black. The source of a write is the last pixel
   covered by that instruction.
2. Select (4, 0). This is output 2 of 3 for byte 22. In **Bitstream**,
   use + and − to zoom the packet strip. Select a bit to open **File view**.
   QOI reads each byte from most to least significant, shown as file
   bits 7 through 0. Click byte 22 or any of its bits to highlight the
   whole run. The header and end marker have no pixel links. **Pixel**
   playback visits each copy, while **Opcode** visits the RUN once.
   Back, Step, Play/Pause, the slider and speed control use the chosen unit.
3. At **Pixel**, choose combined color or a stored channel. The 5 × 5
   neighborhood and bars follow the pin, and alpha displays in grayscale.
   [sample.qoi](test/corpus/sample.qoi) shows RGB literals with inherited
   alpha. Cache calculations always use all four channels, including
   alpha that an RGB output drops.

On desktop, **Compression** calls the public dacoexec QOI encoder and
checks the new stream with its decoder. The candidate must preserve
dimensions, stored channels, colorspace and every sample. The workspace
mirrors the steps and resolves the same coordinate in the new stream.
**Technical details** compares both file sizes and opcode counts and
reports encoder time. **Decompression** restores the original from memory.
The source file is never written. Browsers support decompression only.
QOI has no checksum. Structural validity and agreement with the decoder
cannot detect every alteration to the original.

### QOI limits and measurements

The worker retains up to 32 MiB of input on desktop or 16 MiB in a
browser and up to 16 MiB of raster per run. It keeps at most one original
and one active desktop candidate. Sparse checkpoints use up to one quarter
of the remaining metadata allowance, capped at 4 MiB. Spacing starts at
512 packets and grows to fit. Without checkpoints a seek replays from
the header. The packet strip holds at most 25 packets. The shared raster
uses 512 × 512 tiles, one request at a time, and up to 4,194,304 viewport
samples. Overview sampling leaves pixel lookups at full resolution.
Malformed streams and images beyond these limits retain the file view
and available structural fields. No interactive trace is published for
an incomplete raster.

Linux x86-64, Intel Core i5-12450H, GCC release, Qt 6.11.0 offscreen
software renderer. Pin latency runs from selecting the final pixel to
the next frame after the reply. Forced replay queries the same pixel
without a tile and with a 2 KiB metadata allowance, too small for a
checkpoint. Times are medians of three processes. Peak RSS is the
largest high-water mark including Qt and the worker.

| QOI | Peak RSS (KiB) | Pin to frame (ms) | Forced replay (ms) |
| --- | ---: | ---: | ---: |
| 7 × 1 RGBA, mixed | 93544 | 23.48 | 0.16 |
| 2048 × 1024 RGBA, opaque black runs | 178036 | 73.01 | 0.37 |
| 2048 × 1024 RGBA, random literals | 234768 | 77.93 | 24.14 |

To reproduce, build the desktop viewer with codecs and
`-DDACOVIEWER_BUILD_BENCHMARKS=ON`, then run

```sh
python3 benchmarks/qoi.py out/qoi-bench
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
for image in test/corpus/mixed.qoi out/qoi-bench/runs.qoi out/qoi-bench/random.qoi; do
    for attempt in 1 2 3; do
        out/build/expanded-release/dacoviewer --benchmark-qoi "$PWD/$image"
    done
done
```

## Trace a static PNG

A PNG opens in **Decompression** at step 1. The visualization is on
the left and the reconstructed image on the right. **Compression** on
desktop places the source image on the left and the visualization on
the right. Narrow windows stack the panes in the same order. The
numbered buttons, **This pixel** timeline and playback all advance
from 1 to 6. A check mark identifies completed steps and a triangle
marks the current operation.

Open [worked.png](test/corpus/worked.png) and click the bottom-right
pixel (1, 1). Choose **This pixel** and use **Step** to follow its red
byte, or click any numbered operation to jump there.

1. **IDAT** extracts the logical stream from the original chunks. The
   red byte uses logical bits [107, 115), split across physical spans
   [1683, 1688) and [1784, 1787). The ribbon follows transmission order,
   with bit 0 at the least significant end of each byte. Select a bit to
   see both coordinates. Click a **File** link to reveal that physical
   fragment in **File view**. Amber marks its first bit.
2. **Huffman decoding** highlights the fixed code `00111010` in
   turquoise. Click **Root** and step through the eight bits. Each zero
   takes the left branch, each one the right. The leaf is literal 10.
3. **LZ77 expansion** shows how instruction 12 supplies the literal at
   inflated offset 11. A match would copy bytes from history.
4. **Scanline bytes** separates the inflated stream into pass rows.
   Byte 7 is the filter marker. The selected pixel occupies bytes
   11–13. A green fill marks selected bytes. Choose a channel header
   to highlight it throughout the grid, then click a byte for its
   instruction. Click **All** for combined selection or a filter marker
   to select its row. Page through 96-byte windows without moving the
   pin, or press **@11** to return to the red byte.
5. **Unfiltering** combines RGB residuals and leaves alpha out of the
   color. In signed mode each displayed component is 128 plus its signed
   residual, so zero is mid-gray. **Unsigned** shows the raw bytes.
   Select **R** to expand the arithmetic. The left, above and upper-left
   values are 110, 90 and 88. Paeth estimates 112 and chooses 110.
   Adding residual 10 modulo 256 gives red 120 at raster offset 9.
   Click a predictor input to follow it and use the pixel breadcrumb
   to return.
6. **Pixel** interprets stored samples as display color. Click the
   image to see all stored values in the 5 × 5 neighborhood. Choose
   **R**, **G** or **B** to isolate a component, with **Grayscale**
   available for comparing intensities. **A** shows alpha as opaque
   grayscale. Indexed images offer the palette color and the stored
   index. Click a neighbor or use the arrow keys to move with the
   current channel.

The IDAT, Huffman and LZ77 views share a strip of the pixel’s filtered
bytes in hexadecimal. The strip groups bytes by instruction number and
gives the operation, symbols or logical bit range for the current view.
The first channel supplies the detailed trace for the whole pixel.
Click another byte to change the trace while keeping the pixel. The
highlighted byte follows you between views. **Technical details** shows
offsets, conversion, instruction ranges and measured sizes.

Structural fields such as end-of-block codes have their own highlights
and no pixel. Panning or opening details preserves the selected ribbon
bit and tree path. Clicking a mapped input bit returns to the affected
samples. A checksum or header describes its enclosing scope. Both
block strips let you select a completed block.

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
  to move the viewport. The raster and residual share a transform.
  Following a dependency or stepping outside the viewport brings the
  destination into view. Panning alone leaves the selection where it was.
- A solid outline marks the selection. Dashed outlines show predictor
  inputs. In a single channel, blue and amber show negative and positive
  signed residuals. **Unsigned** displays values from 0 to 255 as
  grayscale. Choose **A** to inspect alpha residuals. Display colors use
  integer scaling to RGBA8 without color management. The stored sample
  and any transparency key retain their original precision.
- In **LZ77**, green marks the current instruction’s output. The raster
  highlights each pixel with at least one affected byte, including
  partial-pixel matches and all samples sharing a packed byte.
  The overview plots mean filtered byte values in up to 128 bins.
  Pink marks the source and green marks the output cursor. Click the
  overview or a history byte to navigate. **Follow source** takes one
  dependency step. **Animate copy** starts at the first output byte
  and advances in production order, including overlapping reads. In
  Compression, **Animate match** compares the repeated input bytes with
  the earlier sequence and shows the recorded length and distance.
- Use [packed.png](test/corpus/packed.png) to inspect a packed byte before
  extracting a sample, [grayalpha.png](test/corpus/grayalpha.png) to
  switch between **High** and **Low** while filtering or unfiltering, and
  [passes.png](test/corpus/passes.png) for Adam7. Predictors use the
  previous row of the same pass. A filter marker highlights only the
  horizontal positions in its pass row. The pixel and filter views give
  the scanline, filter type and marker offset. For packed samples the
  filter and producer refer to the entire packed byte. Selecting it in
  the strip keeps the chosen sample. Reverse navigation from elsewhere
  starts at the first sample.
  The **↩ Pixel** button returns to the pinned coordinate and channel
  after following dependencies, including a jump through **File view**.
- **Play**, **Back**, **Step** and the timeline use one cursor. **This pixel**
  plays from IDAT to Pixel for the original, and from Pixel to IDAT
  for the verified candidate. Pixel and row steps follow scan order while token
  and block steps follow the stream. All four keep the chosen view.
  Use the speed selector for both playback and copy animation. An empty block
  retains its boundaries and construction in the Huffman view, with
  no pixel highlight. Animation is explanatory. The byte counts and filter
  and block distributions are final totals after validation.

### Explore a Huffman tree

Choose **Literal / length**, **Distance** or **Code lengths**. The first
two describe instructions, the third describes the construction of
dynamic tables. A literal has no distance code. Stored blocks have
direct payload bytes. **Technical details** includes extra bits, the
searchable code table and **Construction** events.

- **Fit tree** (F) shows all visible branches. Depth spacing fits
  independently so the full 288-leaf fixed alphabet stays readable
  below 5% horizontal zoom. Zoom with the wheel at the pointer or use
  **−** and **+** up to 600%. Counts, symbol labels, edge bits and full
  codes appear as space allows. Drag to pan or click and drag the
  minimap that appears when navigating away from fit.
- Click a node to browse its prefix in amber. **Trace** returns to the
  selected instruction. **Focus** (S) frames the current path.
  Double-click a branch to fold or unfold it, or a leaf to zoom in.
- Click any bit, **Previous bit** or **Next bit** to position the
  indicator. **Play** beside the code pauses the main timeline and
  follows the current path at the selected speed. Press **Pause** to
  stop partway. Browsing leaves the pinned sample unchanged.
- Enable **Move** to drag a branch and its descendants horizontally.
  Middle-drag always pans. Manual moves can cross branches or overlap
  nodes. Layout edits last while browsing the same run, block and
  alphabet in this stage. **Reset** (R) clears edits and refits the tree.
- Drag the divider or tab to it and use the arrow keys. **Expand**
  keeps a small image, **Full view** hides it. Use **Restore**,
  **Exit full view** or Escape to return to the previous split.

The model accepts at most 288 symbols and paths up to 15 bits. Tests
cover sparse and single-symbol alphabets, all 575 nodes in the fixed
tree, dynamic tables, empty and stored blocks, and unavailable codes.
Rendered checks exercise 700 × 660 and 1300 × 820 at 1× and 1.5×
scale on desktop, plus 1400 × 920 in Chromium and Firefox.

### Compare filters on desktop

Click **Compression** to generate a verified in-memory candidate.
The initial filter is Paeth. Choose **None**, **Sub**, **Up**, **Average**
or **Paeth** and click **Encode** to run again. A pending choice leaves
the active trace unchanged until you click **Encode**.
The worker calls the public dacoexec PNG encoder with a 32 KiB IDAT target, decodes the
result, then checks the layout, samples, palette, transparency and
interlace. A failed candidate is discarded and the original restored.
No file is written. Ancillary metadata other than transparency is
omitted. Compare both whole PNG size and IDAT body size. Timing covers
the encoder call only.

Switching modes pauses playback and keeps the current operation, pixel,
channel or byte, viewport and tree split. A marker or empty block uses
the return pixel when available. Step 5 **Unfiltering** becomes step 2
**Filtering**. With the example red byte and Paeth, (120 − 110) modulo
256 gives residual 10. **Scanline bytes** assembles markers and residuals
in scan order. **LZ77 matching** shows the recorded match or literal.
In **Huffman encoding**, click **Symbol** and step through its assigned
code in transmission order. **IDAT** locates the encoded bits in the
candidate chunks. **Decompression** restores the original file and
recomputes the trace against its own instructions and bit positions.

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
replay the bounded zlib stream. It keeps one block with at most 25
tokens for browsing and a window of up to 65 producer records for
pixels crossing block boundaries. At actual size and above, the viewer
assembles tiles of up to 512 × 512 samples, one reply at a time.
The viewport holds up to 4,194,304 samples, with coarser sampling for
zoomed-out overviews. Coordinates always resolve against the full raster.
The scanline window holds 96 bytes. The tree shows at most 31 nodes.
The ribbon shows the block prefix, selected instruction or stored byte,
end code and final padding as separate windows. The chunk strip shows
up to 25 nearby chunks, falling back to the exact linked chunks if
the tree omitted them. If raster or work limits
prevent selection, the inspector still shows available chunks and file
bytes. CRC or Adler-32 failures leave any delivered bytes provisional.

Linux x86-64, Intel Core i5-12450H, GCC release, Qt 6.11.0 offscreen
software renderer. Times below are medians of three processes. Peak RSS
is the largest process high-water mark including Qt and the worker.
Pin latency ends at the next rendered frame after the worker reply.
Replay forces a trace miss at the final pixel. Cancellation includes
joining the worker after receiving the initial file page.

The first two measurement columns compare the previous inspector with
the six-stage workspace at the default window size. Replay and cancellation
times are for the six-stage build.

| PNG | Peak RSS, previous → new (KiB) | Pin to frame, previous → new (ms) | Replay (ms) | Cancel (ms) |
| --- | ---: | ---: | ---: | ---: |
| 2 × 2 RGB worked example | 100876 → 102116 | 40.37 → 43.50 | 0.16 | 0.05 |
| 2048 × 1024 RGBA random, stored | 180012 → 186596 | 58.30 → 77.72 | 30.83 | 2.27 |
| 2048 × 1024 RGBA zeros, dynamic | 170932 → 178688 | 49.15 → 65.79 | 51.35 | 2.50 |

On the two larger fixtures the redesigned workspace used 6.4–7.6 MiB
more peak memory and took 16.6–19.4 ms longer to display a pin. The
raster now has half the workspace and can request more visible samples.
These end-to-end measurements include tile assembly, the neighborhood
and the rendered frame. They do not isolate the cost of each change.

Build with GUI, codecs and `-DDACOVIEWER_BUILD_BENCHMARKS=ON`, then run

```sh
python3 benchmarks/png.py out/random.png
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
for image in test/corpus/worked.png out/random.png test/corpus/trace.png; do
    for attempt in 1 2 3; do
        out/build/expanded-release/dacoviewer --benchmark-png "$PWD/$image"
    done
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
