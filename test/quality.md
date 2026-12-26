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
The expanded nine-site manifest killed all nine mutants in a separate clean run.
