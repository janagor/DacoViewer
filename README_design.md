# Architecture

The C++20 engine takes a fixed-size source via `dacoviewer::analyze`. Memory,
native files and checked slices implement the same positional read interface.
A caller owns its source for the entire call. Native file reads validate
size and modification time. A same-size edit with an unchanged timestamp
can evade detection. Reopen after editing a file externally.

Nodes have session-local IDs, parent IDs, half-open wire bit intervals and
half-open decoded byte intervals. The first consumed bit of each wire byte
is ordinal zero. The order field distinguishes LSB and MSB traversal.
Selection uses physical bit masks. DRL1 packet intervals are proposed until
verified. DEFLATE events describe actual expansion including history
references. Exact placement and integrity are independent.

Only the native worker accesses files and codecs. It retains one coalesced
open request, four page requests and up to four replies. It publishes the
first page, then transfers records in batches of at most 256 after analysis.
The consumer assembles these into one immutable snapshot before exposing
the tree. Qt indexes that snapshot on the GUI thread.
Opening a new file revokes old messages by generation. File pages are
64 KiB with a 128-page native cache and eight display pages. Input rows
use a 64 MiB sliding window with explicit offset navigation.

The default preview is 1 MiB. Histograms include delivered bytes beyond that
preview. Ratios divide counted wire bytes by delivered bytes. Displayed
framing and packet categories exclude parent scopes and history references.
Omitted or unparsed regions remain unknown. Replay repeats the bounded
analysis from the beginning with a later retention threshold. DRL1 stores
sparse frame boundaries every 64 frames, up to 4096 entries.

The [worker benchmark](benchmarks/README.md) measures latency and process
memory separately from policy limits. Metadata accounting estimates per-node
storage including index overhead. It is not a process memory ceiling.

## Selection and child decoders

The descriptor registry in `src/formats/analysis.cpp` supplies stable mode
numbers and names. Detect mode tries leading signatures before the
embedded ustar marker, then the zlib hint and finally raw bytes.
An explicit format bypasses the probes.
Only a codec-enabled build registers the new readers.

ZIP, TIFF and 7z share a worker-side cache of eight 16 KiB pages between
the decoder and wire field readers. Each page fill, including a reread
after eviction, consumes the range read budget. File extents, source
offsets and wire spans use 64-bit arithmetic on both platforms. A
selected ZIP DEFLATE trace reads only its bounded payload slice. Wire
statistics use a separate pass over the configured input prefix.

The other added readers copy up to 32 MiB on desktop and 16 MiB on
WebAssembly for wire metadata. The worker allocates decoder objects
and queried scratch on the heap. It inspects image headers and TIFF
directories before enforcing the selected raster and workspace limits.
An image decoder may temporarily retain 16 MiB of sample data and
16 MiB of scratch. GIF can reserve two 16 MiB canvases for disposal.
The returned snapshot retains only the configured byte prefix and a
small RGBA thumbnail. FLAC uses one input snapshot for STREAMINFO and
frame decoding so a later source read cannot change the sample width.
A waveform uses at most 112 min/max bins per channel. Rendering clamps
each amplitude to the declared signed sample range before mapping it to
a row. Raw sample bytes remain available in the decoded view.

An inspectable unit stores a one-based ordinal. Choosing it starts a
new generation against the same source, repeats the index and decodes
the chosen entry or page. A GIF selection scans the animation to verify
the trailer. Later 7z entries can require a complete solid-folder pass.
The public 7z reader exposes the folder size and coder chain but no exact
packed offsets per file. Its file node encloses the archive. Wrapped
TAR entries also share a compressed range. The gzip or bzip2 reader first
decodes and validates the wrapper under a 32 MiB expansion ceiling. The
plain TAR reader then indexes these bytes. Each field describes its
logical offset and preserves the physical enclosing source. Original
header path and size, individual pax records and effective entry values
remain separate. Work never extracts files or follows archive links.

The Qt summary retains the requested archive ordinal even when decoding
fails. The tree restores that unit when the new snapshot contains it.
Each reset allocates a fresh range of model identities. The row number
and snapshot-local node number alone cannot identify a current click.

The input cursor tracks the bytes consumed and logical bit position of
the decoder. For a selected ZIP file, TIFF page or 7z folder, these are
payload-relative counters. For wrapped TAR they describe the compressed
stream. The summary reports the inner TAR scan length separately. GIF
reservation and decoding counters cover all replayed frames. Delivery
and the plain histogram cover the selected canvas alone.

Zstandard and XZ record cumulative output offsets on decoder frame
transitions. Structural readers independently walk the wire layout and
publish a selectable unit only when its end agrees with the decoder.
Skippable Zstandard frames and XZ padding carry no selection number.
At most 65,536 transition records fit within the metadata allowance.
Selection repeats the bounded scan and runs a fresh decoder on the chosen
slice with the remaining output allowance. This isolates verification of a
later checksummed stream even when the initial stream lacks a checksum.
The first pass contributes only index data, input progress and diagnostics
to a selection. An unavailable unit leaves the decoded view empty.

One level of nested DEFLATE inspection is available for selected compressed
ZIP files and PNG IDAT sequences. Child output consumes the remaining
analysis allowance after the selected bytes or raster have been delivered.
The 16 MiB image limit applies to raster storage. Filtered IDAT bytes
can use the remaining work allowance, including the filter byte on each
row. When the child exceeds its budget the parent still opens with a
trace limit message. A pending read, I/O failure or cancellation propagates
to the inspection while retaining the parent index for an unchanged source.
In the browser, a child read failure returns that snapshot to Qt and
keeps the file available for another **Inspect selection** attempt.
A failed initial read or page request still closes the file session.
Child records use at most half the remaining slots before translation.
With zero or one remaining slot, ZIP reports the missing child trace.
PNG can replay the selected instruction independently of tree retention.
Split fields become physical fragments, omitting any exact output claim
for an individual fragment. PNG filtered scanline
bytes have no direct output link to the reconstructed samples.
Nested framing totals use traced leaves, with sequence and membership
retained across physical fragments. QOI opcodes contribute their own
packet spans. Other unproven fields stay uncategorized.

Protocol version 2 compares registry sizes at startup. Every open carries
the selection and raw decoder parameters. Wire offsets remain binary 64-bit values. The optional raw output length
crosses the JavaScript boundary as two 32-bit words.
Thumbnail dimensions and byte counts are checked on receipt. The worker
retains a single active request and a coalesced pending request.

### PNG coordinates and worker ownership

The decoder validates the PNG before publishing a pixel workspace. An
IDAT source reads across successive nonempty bodies using their logical
bit starts. The public zlib observer records output intervals and symbol
spans before nested translation splits wire records across physical
chunks. Each fragment has the original sequence and the enclosing chunk
as parent when that record fits. The map reserves space for the nonempty
body ranges, logical starts and temporary parent IDs before the chunk tree
is populated. Reverse navigation uses the worker map even if the tree
omits the clicked fragment. The independent index maps a filtered interval
to one token. Only the complete set of fragments establishes the exact
instruction.

At most seven pass descriptors map image coordinates to scanlines. The
worker unfilters the inflated buffer in place and compares each sample
with the canonical decoder raster. Keeping the original pass padding
allows exact residual recovery by subtraction. Predictor lookup and
adaptive estimates operate on bytes. Palette lookup, transparency and
display scaling happen after extraction.

The PNG inspector keeps one semantic stage across modes. In Compression
the step index equals the stage index. In Decompression the step index
is five minus the stage index. The split measures the image pane in both
layouts. Switching runs pauses playback, clears stream-specific views
and retains the viewport and selected sample. A native worker keeps the
original data through superseded requests, including an interrupted
restoration. A failed encode triggers restoration with a diagnostic.

The source generation remains stable across runs. Each run has a
fresh worker generation and each query a fresh serial number. Replies
must match all three. PNG message version 3 uses binary 64-bit fields
inside the version 2 worker envelope. Credit limits each transfer to a
64 KiB fragment, with an aggregate 3 MiB reply ceiling. New queries
replace queued work. File pages remain available while a PNG query is
pending. The Wasm bridge can queue four pages and one PNG fragment.
The native worker uses a separate stop source for queries, and the Wasm
worker yields between bounded steps.

A replay targeting a block retains its beginning and services subsequent
tiles for the same block. The token window for a byte-targeted replay
may begin mid-block, so a block lookup needs its own replay.
A second window keeps up to 65 producer records, including up to 32
preceding instructions. It spans block boundaries and covers the browsing
window and up to seven more instructions on either side for RGBA16.
No extra block tables are needed. A pixel reply carries one to eight
filtered bytes, each with a predictor, result and producer. Stored
extents use the exact eight payload bits for each byte.

Each viewport is assembled from sequential 512 × 512 tiles. At most one
40 MiB display buffer and one 40 MiB staging buffer hold the ten-byte
samples. A sample includes RGBA8, four residual slots in stored channel
order for the chosen byte position, a pass ID and coverage flags.
A newer request discards any unfinished frame. Both image panes share
the completed buffer. The residual surface exists only during filtering
or unfiltering.
The session stores the return coordinate, optional channel, byte and
region. For a combined selection, a concrete first-channel byte supplies
the detailed instruction and file links. All stored bytes remain selected
in the scan grid. Channel refinement preserves the region and row page. A
stage change reuses the pending sample request. Leaving a separately
paged row window resets the page and supersedes any obsolete reply.
Each accepted reply carries a full-resolution 5 × 5 neighborhood and
stored channels independent of the viewport. Scan bytes carry pass and
line numbers. The worker maps the block prefix, end code and padding
separately so these structural bits never acquire an output dependency.
Physical positions are formatted from 64-bit offsets before reaching QML.
Only the active visualization and expanded technical details are loaded.
Keyboard, pointer and channel controls use the latest requested sample,
including its byte and group dimensions. The details panel updates only
when the matching worker response is complete. A filter marker uses the
first pass coordinate to position the row highlight and has no sample
arithmetic, raster offset or color of its own.
