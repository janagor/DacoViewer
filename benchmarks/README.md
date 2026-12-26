# Native worker benchmark

```sh
cmake --preset unixlike-clang-release -B out/build/bench -DDACOVIEWER_BUILD_BENCHMARKS=ON -DBUILD_TESTING=OFF
cmake --build out/build/bench
for size in 64 512; do
  truncate -s ${size}M out/bench-${size}.bin
  out/build/bench/benchmark_native out/bench-${size}.bin
done
```

Measured on Linux x86-64, Intel Core i5-12450H, Clang 22.1.5, RelWithDebInfo,
with concurrent fuzz testing. Both inputs are sparse zero files in raw mode.
The first four metrics are five-run medians. Peak RSS is process-wide.
The page request times a seek to the final byte. Cancellation includes
worker termination. These measurements exclude QML rendering and GUI stalls.

| MiB | First page ms | MiB/s | Seek ms | Cancel ms | Records | First queued bytes | Peak RSS KiB |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 64 | 0.248 | 273 | 0.164 | 0.181 | 1 | 65536 | 12572 |
| 512 | 0.371 | 196 | 0.161 | 0.235 | 1 | 65536 | 12576 |
