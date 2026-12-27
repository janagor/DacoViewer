# Local engine quality checks

Run from the root with a local dacoexec prefix on CMAKE_PREFIX_PATH.
The initial Clang 22.1.5 Linux measurements used dacoexec 17f8785
and Catch2 3.12.0. LeakSanitizer cannot attach inside this sandbox.
Use ASAN_OPTIONS=detect_leaks=0 there. ASan and UBSan remain enabled.

```sh
cmake --preset unixlike-clang-debug -B out/build/fuzz \
  -DDACOVIEWER_BUILD_FUZZ_TESTS=ON -DDACOVIEWER_WITH_DACOEXEC=ON \
  -DDACOVIEWER_ENABLE_SANITIZER_ADDRESS=ON -DDACOVIEWER_ENABLE_SANITIZER_UNDEFINED=ON
cmake --build out/build/fuzz
ctest --test-dir out/build/fuzz --output-on-failure
for target in out/build/fuzz/fuzz_test/fuzz_*; do
  "$target" -runs=0 out/build/fuzz/fuzz_test/seeds
  "$target" -seed=281137 -max_len=65536 -timeout=5 -rss_limit_mb=1024 \
      -max_total_time=900 out/build/fuzz/fuzz_test/seeds
done
python3 test/mutation/run.py
cmake --preset unixlike-clang-debug -B out/build/coverage \
  -DDACOVIEWER_WITH_DACOEXEC=ON -DDACOVIEWER_ENABLE_COVERAGE=ON
cmake --build out/build/coverage
ctest --test-dir out/build/coverage
gcovr --config /dev/null --gcov-executable "llvm-cov gcov" --root . \
  --filter src --filter include --txt-metric branch out/build/coverage
```

All initial 19 sanitizer checks passed including 10 seconds per fuzzer.
The independent generated DRL1 vector yields four A bytes and the truncated
copy lacks the last END byte. Use only public synthetic seeds in this directory.

The initial source manifest in [v1.json](mutation/v1.json) records the exact
sites and test names. Five of five mutants were killed. No equivalents,
invalid builds, survivors or timeouts were excluded. The initial branch
counts from gcovr 8.4 include compiler-generated exception paths.

| Source | Branches taken / total |
| --- | --- |
| range.h | 2 / 2 |
| analysis.h | 2 / 8 |
| cursor.cpp | 22 / 32 |
| source.cpp | 12 / 16 |
| analysis.cpp | 60 / 108 |
| drl.cpp | 137 / 223 |
| driver.h | 83 / 173 |
| rle.cpp | 7 / 20 |
| file.cpp | 47 / 74 |
| worker.cpp | 54 / 109 |
| Total | 426 / 765 |

The extended Linux configuration passed CTest on both debug and optimized
Clang and GCC. Qt's offscreen software backend exercised actual QML window
creation and file reopening. The installed application passed the same
walkthrough from outside the source tree. The thread-sanitized rapid reopen
test passed separately. The installed dacoexec consumer passed 60/60 tests
and its standalone native encoder fixture. The cursor, DRL1, probe,
raw DEFLATE and gzip libFuzzer runs each completed 901 seconds without
a reported failure at the respective format integration points.

[The portable corpus](snapshot.cpp) uses four known-answer streams with
one-byte, seven-byte and whole-file reads. The final output byte maps to
different wire bits in each wrapper. Run `ctest -R corpus.v1` from the codec
build tree. Run `dacoviewer --test-viewer` in a GUI test build for a real
worker and file exercise. No Windows, macOS or manual visible-window
qualification is claimed.
The expanded ten-site manifest killed all ten mutants in a separate clean run,
including an early return that discarded a failed step’s delivered bytes.
Deterministic one-bit mutations compare file and memory sources for each
of DRL1, raw DEFLATE, zlib and gzip.

## Browser qualification

With Qt 6.11.0 single-thread, Emscripten 4.0.7 and Python Playwright
1.66.1 on Linux, `python3 test/browser.py` exercised a real Qt picker and
a separate instance of the same worker for the four-format corpus, packet
bit ranges, truncation, applicable checksum failures, expansion limits,
cancellation and subsequent successful opens. Screenshots verify the six
linked byte highlights on selection and playback. A generated 17 MiB
file checks that replay respects the 16 MiB analysis cap. A separate fault-injection
page exercises initial, decoder and subsequent page read errors, unsafe file
sizes, stale callbacks and worker startup failure. Both engines reported zero
requests after startup with the browser context offline.

| Browser | Launcher to worker ready | First DRL1 page | Cancel acknowledgement |
| --- | ---: | ---: | ---: |
| Chromium 161.0.8219.4 | 997 ms | 0.8 ms | 14.3 ms |
| Firefox 162.0.1 | 1,100 ms | Below timer resolution | Below timer resolution |

These are single observations on loopback during concurrent native builds.
Page timing starts at worker
submission. A zlib stream expanding to 33 MiB hit the output limit. For
both engines the worker's linear memory reached 20,185,088 bytes and held
that size across ten subsequent opens. Stack use sampled at stop checks
reached 9,824 bytes, with 67,372 bytes copied from JavaScript into the input
buffers during the expansion case. Stack samples can miss transient peaks.
These counters exclude Qt's separate module and browser-owned memory.
The worker has a 128 MiB linear memory ceiling, a 1 MiB stack and a 256 KiB
Asyncify buffer. Browser process memory exhaustion remains outside the
decoder's recoverable budget errors.

## Linux regression overview

The final Linux checks included 22 core tests per preset, 42 GUI and codec
tests per configuration and 44 ASan/UBSan tests with the five short fuzz
campaigns. TSan also passed the FIFO recovery and interrupted transfer checks.
Native UI smoke tests used the offscreen software renderer. The native
latency estimates measure the worker as described in the
[benchmark report](../benchmarks/README.md).

## Expanded format qualification

The input corpus under [corpus](corpus/) is generated from original
numeric, text and color samples by [generate.py](corpus/generate.py).
The project may redistribute these generated fixtures with the tests.
The script uses Python 3.13 (zipfile, tarfile, gzip, bz2, zlib and lzma),
ImageMagick 7.1.2, zstd 1.5.7, Brotli 1.2.1, FLAC 1.5.0 and 7-Zip
26.01. QOI, ZIP64 end records and the PNG chunk split are constructed
explicitly. Regeneration intentionally creates duplicate ZIP names.
On the recorded toolchain, regeneration reproduced all 57 files byte for
byte. The script and tools are optional when using the checked-in bytes.

The snapshots use [vectors.h](vectors.h). Forty-eight vectors cover all
new families with ordinal selections and explicit raw parameters. They
include both descriptor signatures, gzip and bzip2 TAR wrappers, BigTIFF,
multiple TIFF compression modes, mixed QOI opcodes, Adam7, XZ checks
and filters, and Copy, LZMA and solid LZMA2 folders. The sample generator
also checks the raw LZMA2 property reset using liblzma and decodes the
variable-block 24-bit sample with the FLAC reference tool.
[Reference snapshots](semantic.inc) check the selected ordinal,
verification extent, bit accounting and sample bytes, plus the first node,
units, packets and integrity spans in both native and Wasm builds. The
records combine native captures with hand-calculated expectations.
Direct assertions also check independently constructed files. The fault
tests mutate four deterministic positions in each file and compare the
paged and memory-source results. The expanded libFuzzer target uses both
detection and explicit mode dispatch.

Additional native [acceptance tests](expanded.cpp) check expected outcomes
for bad archive checksums, encryption and split-archive indicators, TAR
links and padding, APNG, TIFF cycles, GIF replay limits, XZ filter and
check IDs, Brotli metadata and trailing data, and truncated FLAC frames.
The 7z encryption case supplies the coder ID with valid header checksums.
The partial 7z volume ends before its directory. ZIP uses the encryption
flag and a nonzero disk number. These cases test rejection only. Complete
multi-volume sets and encrypted payloads remain unqualified.

The [sparse source](sparse.h) places ZIP64 and BigTIFF directories and
payloads above 4 GiB. Native and wasm32 tests use fragmented reads with a
128 KiB budget and check exact field and child trace offsets. The browser
picker test inserts the same virtual hole into a BigTIFF File in the
worker. Physical multi-gigabyte files remain unqualified.
Image tests check that PNG, GIF and QOI preserve their metadata beyond
the raster budget. The mixed TIFF checks a small first page, an oversized
second page and a third page that exceeds only the workspace allowance.
Other cases cover a final global pax record and Brotli’s reserved window
extension.

[trace.png](corpus/trace.png) delivers 8 MiB of RGBA. Its nested zlib
trace processes another 8 MiB plus 1,024 filter bytes. This fits the
browser work budget. A native check with a 16 MiB work budget verifies
that the image remains available when the trace exceeds that budget.
The ZIP tests inject cancellation, pending reads and I/O errors at the
start of the second entry’s nested DEFLATE slice and retry the selection.
The Qt test verifies that a literal `%1%2` entry name leaves the value
and bit ranges intact. Truncated and invalid FLAC headers must produce
no inferred PCM layout. A changing FLAC source presents 12-bit STREAMINFO
once and reverts to 16 bits on later reads. Both the normal build and
the sanitizer run compare its result against a fixed 12-bit snapshot.
ZIP tests with 10 and 11 record slots check the child trace limit message.

Local checks used dacoexec `3f6c735b0a4b9898bdbc324ff3d38d5e64e54b3f`,
Qt 6.11.0, Clang 22.1.5, GCC 15.3 and Emscripten 4.0.7. Follow the
[dependency instructions](../README_dependencies.md) before configuring.
Use the README GUI commands with both `unixlike-clang-debug` and
`unixlike-gcc-release` and separate build directories. Run the sanitizer
commands above and the following targeted thread checks.

```sh
cmake --preset unixlike-clang-debug -B out/build/expanded-thread \
  -DDACOVIEWER_WITH_DACOEXEC=ON -DCMAKE_PREFIX_PATH="$DACOEXEC_PREFIX" \
  -DDACOVIEWER_ENABLE_SANITIZER_THREAD=ON
cmake --build out/build/expanded-thread
ctest --test-dir out/build/expanded-thread --output-on-failure -R 'rapid|interrupt|FIFO|Expanded'
```

The two core presets each passed 22 checks. Both codec-enabled Qt builds
passed 85 checks, including the offscreen viewer and model tests. ASan
and UBSan with fuzz smoke tests passed 88 checks. The four targeted
TSan checks passed. QML lint, QDoc and an
offscreen launch of the installed binary passed. GCC reported LP64 cast
warnings. The [FLAC diagnostic](../plan_fix_dacoexec.md) is resolved.
GCC compiled the standalone probe with assertions enabled and disabled.
The dependency's 86 strict consumer checks and encoder smoke test passed.

The [browser test](browser.py) ran the worker corpus offline in each
browser. Append `firefox` or `chromium` after the build directory to run
one engine at a time. The test also checked the Qt file picker, switched
between both ZIP64 entries, applied raw LZMA settings, selected manual
wrappers, cancelled a solid 7z decode with an 8 MiB prefix, matched
DEFLATE records and decoded bytes, and measured the rendered PNG, QOI
and waveform colors. The failure test makes FileReaderSync fail once on
the six-byte DEFLATE slice at offset 73 in wide.zip. Both archive entries
and the selected output remain available. Retrying through Qt restores
the packet trace. No post-start requests were recorded. The expansion
test reached a worker heap of 29,360,128 bytes with a sampled stack of
10,208 bytes and 67,570 input bytes copied.
Ten further small reopens left the heap size unchanged. Larger inputs may
require more storage than these fixtures. Timings are individual
observations during concurrent native builds and tests.

| Browser | Startup | First page on a repeated open | Cancel response |
| --- | --- | --- | --- |
| Firefox 162.0.1 | 785 ms | 1 ms | <1 ms |
| Chromium 161.0.8219.4 | 733 ms | 0.5 ms | 12.1 ms |

Linux visible-window interaction, other native platforms, mobile browsers
and cross-version compatibility outside the recorded toolchains remain
unverified.
