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
qdoc dacoviewer.qdocconf
```

Treat missing imports, unresolved names and invalid properties as failures.
On split SDKs set QML_IMPORT_PATH to the directory containing QtQuick.
