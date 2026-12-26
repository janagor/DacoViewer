# Dependencies

The engine builds with CMake 3.29 and a C++20 compiler. Native scheduling
uses standard threads. Tests require Catch2 3. The application requires
Qt Quick, QML and Quick Controls from Qt 6.8 or newer, plus Qt Test for
model checks. Linux validation used Qt 6.11.0, GCC 15.3 and Clang 22.1.5.

## Optional codec package

The supported local revision is
`fbec60aa4baa233c13ceff2bb9d66925c0d81ec5`. Set DACOEXEC_SRC to an existing
checkout. Version 0.0.2 alone does not identify the API.

```sh
mkdir -p out
export DACOEXEC_PREFIX="$PWD/out/dacoexec/install"
git -C "$DACOEXEC_SRC" rev-parse HEAD >out/dacoexec-revision.txt
cmake -S "$DACOEXEC_SRC" -B out/dacoexec/core -G Ninja \
  -Ddacoexec_INSTALL=ON -Ddacoexec_BUILD_TESTS=OFF -Ddacoexec_BUILD_CLI=OFF \
  -Ddacoexec_BUILD_EXECUTION=OFF -Ddacoexec_BUILD_BENCHMARKS=OFF -Ddacoexec_BUILD_FUZZ_TESTS=OFF
cmake --install out/dacoexec/core --prefix "$DACOEXEC_PREFIX"
cmake -S "$DACOEXEC_SRC/test/cmake/strict" -B out/dacoexec/probe -G Ninja \
  -DCMAKE_PREFIX_PATH="$DACOEXEC_PREFIX"
cmake --build out/dacoexec/probe
ctest --test-dir out/dacoexec/probe --output-on-failure --no-tests=error
clang++ -std=c++20 -I"$DACOEXEC_PREFIX/include" "$DACOEXEC_SRC/test/mutation/encoder.cpp" \
  -o out/dacoexec/encoder
out/dacoexec/encoder
```

The package is discovered privately. No dacoexec sources or fixture files
are bundled. No license was identified in the tested checkout. Obtain
permission before redistribution and review Qt licensing for your build.
