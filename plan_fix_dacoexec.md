# dacoexec follow-up

Tested revision `fbec60aa4baa233c13ceff2bb9d66925c0d81ec5` on x86-64 Linux
with GCC 15.3.0. No runtime codec defect was confirmed during DacoViewer
integration. The following build issue reproduces independently of the viewer.

## GCC flags FLAC result access as a possible null dereference

**Status** — Reproduced compiler diagnostic. A runtime null dereference is
unconfirmed and appears unlikely with the current parser invariants.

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
        -isystem out/dacoexec-fbec60a/install/include \
        -c out/flac_step.cpp -o out/flac_step.o
done
```

**Expected** — A translation unit calling the public decoder compiles
cleanly under both settings.

**Observed** — With assertions enabled, GCC diagnoses
`*pcm::measure(format).value_if()` at `flac_decoder.hpp:121`. Without
assertions, GCC diagnoses the three `read_bits(...).value_if()` accesses
at `detail/flac/wire.hpp:141–143`. With `-Wnull-dereference` alone these
are warnings. The viewer's GCC build enables assertions and emits the
first diagnostic.

**Why the runtime risk looks low** — STREAMINFO supplies a 64-bit field
consumed as 20 + 3 + 5 + 36 bits. The parser rejects a zero sample rate
and depths below four bits. Its accepted layouts have 1–8 interleaved
channels, 4–32 bits per sample and fewer than 2³⁶ sample frames. The
largest packed extent is below 2⁴¹ bytes, within the range of
`pcm::measure`. The viewer's FLAC tests, including malformed inputs,
have produced no sanitizer report.

**Suggested change** — Check the reset, bit reads and geometry results
before accessing their values. Propagate any failures using the decoder's
existing result type. Repeat the two compile checks and the FLAC suite,
including bad headers, bad frame checks and mismatched STREAMINFO MD5.
