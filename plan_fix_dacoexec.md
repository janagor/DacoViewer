# dacoexec follow-up

## FLAC result access under GCC

**Resolved in** `3f6c735b0a4b9898bdbc324ff3d38d5e64e54b3f`. The decoder
checks STREAMINFO reads and PCM geometry before consuming their results.
On x86-64 Linux, GCC 15.3.0 accepted both checks below against a fresh
installation of that revision. All 86 strict consumer checks passed.
No runtime fault was reproduced.

**Original revision** `fbec60aa4baa233c13ceff2bb9d66925c0d81ec5` produced
the diagnostic independently of the viewer.

Using the [native installation](README_dependencies.md), save this as
`out/flac_step.cpp` in DacoViewer.

```cpp
#include <dacoexec/flac_decoder.hpp>
auto step(dacoexec::flac::decoder &reader, std::span<const std::byte> in,
          std::span<std::byte> out, bool final, unsigned work)
{
    return reader.step(in, final, out, work);
}
```

```sh
for flags in -D_GLIBCXX_ASSERTIONS -U_GLIBCXX_ASSERTIONS
do
    g++ -std=c++20 -O2 "$flags" -Werror=null-dereference \
        -isystem out/dacoexec-3f6c735/install/include \
        -c out/flac_step.cpp -o out/flac_step.o
done
```

**Expected** — A translation unit calling the public decoder compiles
cleanly under both settings.

**Observed on the original revision** — With assertions enabled, GCC diagnosed
`*pcm::measure(format).value_if()` at `flac_decoder.hpp:121`. Without
assertions, GCC diagnosed the three `read_bits(...).value_if()` accesses
at `detail/flac/wire.hpp:141–143`. With `-Wnull-dereference` alone these
were warnings. The original viewer build enabled assertions and emitted
the first diagnostic.

**Why the runtime risk looks low** — STREAMINFO supplies a 64-bit field
consumed as 20 + 3 + 5 + 36 bits. The parser rejects a zero sample rate
and depths below four bits. Its accepted layouts have 1–8 interleaved
channels, 4–32 bits per sample and fewer than 2³⁶ sample frames. The
largest packed extent is below 2⁴¹ bytes, within the range of
`pcm::measure`. The viewer's FLAC tests, including malformed inputs,
have produced no sanitizer report.
