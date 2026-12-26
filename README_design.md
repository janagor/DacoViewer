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
first page and one final immutable analysis snapshot, followed by requested
pages. This implementation streams file and codec I/O but publishes metadata
as one bounded snapshot. Qt indexes that snapshot on the GUI thread.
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
