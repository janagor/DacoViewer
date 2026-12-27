# Building DacoViewer

Use CMake 3.29 or newer and Ninja. The development shell is available with
`nix develop` or `nix develop .#gcc`. Linux was tested with Clang 22.1.5
and Qt 6.11.0. Tests use Catch2 3 from an install or a pinned download.
Use `-DBUILD_TESTING=OFF` for the dependency-free library.

```sh
cmake --preset unixlike-clang-debug -DDACOVIEWER_FORMATTING=ON
cmake --build out/build/unixlike-clang-debug
ctest --preset test-unixlike-clang-debug
cmake --build out/build/unixlike-clang-debug --target check-format
clang-tidy -p out/build/unixlike-clang-debug src/core/*.cpp
cmake --preset unixlike-clang-debug -B out/build/viewer -DDACOVIEWER_BUILD_GUI=ON
cmake --build out/build/viewer
ctest --test-dir out/build/viewer --output-on-failure
cmake --build out/build/viewer --target all_qmllint
qmlformat qml/Main.qml | diff -u qml/Main.qml -
qdoc -outputdir out/doc-formats dacoviewer.qdocconf
```

Treat missing imports, unresolved names and invalid properties as failures.
On split SDKs set QML_IMPORT_PATH to the directory containing QtQuick.

## WebAssembly engine

Pin Qt 6.11.0 wasm_singlethread and matching host tools. Qt 6.11 uses
[Emscripten 4.0.7](https://doc.qt.io/qt-6.11/wasm.html). Activate that SDK,
set QT_WASM and QT_HOST_PATH to the respective kit roots, then configure a
separate dacoexec prefix. The native package rejects 32-bit consumers.

```sh
emcmake cmake -S "$DACOEXEC_SRC" -B out/dacoexec-3f6c735/wasm -G Ninja \
  -Ddacoexec_INSTALL=ON -Ddacoexec_BUILD_TESTS=OFF -Ddacoexec_BUILD_CLI=OFF \
  -Ddacoexec_BUILD_EXECUTION=OFF -Ddacoexec_BUILD_BENCHMARKS=OFF -Ddacoexec_BUILD_FUZZ_TESTS=OFF
cmake --install out/dacoexec-3f6c735/wasm --prefix "$PWD/out/dacoexec-3f6c735/wasm-install"
cmake -S . -B out/build/wasm -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$QT_WASM/lib/cmake/Qt6/qt.toolchain.cmake" \
  -DQT_HOST_PATH="$QT_HOST_PATH" -DDACOVIEWER_WITH_DACOEXEC=ON \
  -Ddacoexec_DIR="$PWD/out/dacoexec-3f6c735/wasm-install/lib/cmake/dacoexec"
cmake --build out/build/wasm
node out/build/wasm/snapshot_wasm.js
```

Serve the generated directory on loopback and open
[the Qt launcher](http://127.0.0.1:8000/dacoviewer.html).

```sh
python3 -m http.server 8000 --bind 127.0.0.1 --directory out/build/wasm
```

For headless qualification, install Python Playwright 1.66.1 and its browser
binaries. The test starts its own loopback server and blocks requests after
startup. See [measurements](test/quality.md).

```sh
python3 -m playwright install chromium firefox
python3 test/browser.py out/build/wasm
```

## Troubleshooting

- If CMake cannot resolve `dacoexec::dacoexec`, follow the
  [local package steps](README_dependencies.md#optional-codec-package).
  Configure in separate build trees for native and Wasm targets.
- If the native application cannot load QtQuick or a platform plugin,
  start it inside the development shell. On split SDKs, set
  `QML_IMPORT_PATH` to the Qt QML directory and `QT_PLUGIN_PATH` to the
  matching plugin root. `QT_DEBUG_PLUGINS=1` prints plugin lookup details.
- QDoc requires an empty output directory. For a repeat run, use
  `qdoc -outputdir "$(mktemp -d)" dacoviewer.qdocconf`.
- If the browser says “Worker unavailable”, check that the server serves
  `analysis-worker.js`, `analyzer.js` and `analyzer.wasm` next to the Qt
  launcher. Reload after correcting the server or browser configuration.
