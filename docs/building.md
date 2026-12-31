# Building from Source

## Requirements

- C++17 compiler (GCC or Clang)
- CMake 3.20 or later
- Qt 6.8 or later (Core, Gui, Widgets, Network, Concurrent) with the Qt Image Formats module, which
  reads TIFF files
- Git (googletest is a submodule; spdlog is downloaded by CMake at configure time, so the first
  configure needs network access unless you follow [Offline Build](#offline-build))

## Ubuntu Packages

These are the packages the CI job (`.gitlab-ci.yml`, Ubuntu 24.04) installs, without the
CI-only tools:

```bash
sudo apt-get install build-essential cmake git ca-certificates python3 python3-venv \
  libgl1-mesa-dev libopengl-dev libegl1 libxkbcommon-dev \
  libfontconfig1 libfreetype6 libglib2.0-0 libdbus-1-3
```

`libgl1-mesa-dev` and `libopengl-dev` provide the OpenGL development libraries (`libGL.so`,
`libOpenGL.so`) that Qt Gui/Widgets link against; without them the application does not link.
Optional: `python3-numpy` and `python3-yaml` for the tests of the example plugins (skipped without
them), `lcov` for the coverage report, `libspdlog-dev` for an offline build (see below).

Qt 6.8+ is usually newer than the distribution packages. Install it with the
[Qt Online Installer](https://www.qt.io/download) (Qt 6.8.3 LTS, Desktop gcc 64-bit, and Qt Image
Formats under Additional Libraries) or with `aqtinstall`:

```bash
aqt install-qt linux desktop 6.8.3 linux_gcc_64 -m qtimageformats -O ~/Qt
```

PolySeg builds without the Qt Image Formats module, but then it cannot open TIFF files, and the TIFF
tests fail.

## Build

```bash
git clone --recursive https://gitlab.com/lustachowicz/PolySeg.git
cd PolySeg
# If you cloned without --recursive:
git submodule update --init external/googletest

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=~/Qt/6.8.3/gcc_64
cmake --build build -j$(nproc)

./build/PolySeg
```

## Build Options

| Option | Default | Effect |
|--------|---------|--------|
| `POLYSEG_BUILD_TESTS` | `ON` | Build the unit tests. `OFF` builds only the application and does not need the googletest submodule. |
| `POLYSEG_USE_SYSTEM_SPDLOG` | `OFF` | `ON`: use an installed spdlog (1.9+, `find_package(spdlog CONFIG)`) when one is found. Otherwise the pinned spdlog v1.15.3 is downloaded with FetchContent. |
| `ENABLE_COVERAGE` | `OFF` | Instrument the build and add the `coverage` target (needs tests and `lcov`). |
| `POLYSEG_SANITIZE` | empty | Sanitizers to build with, for example `address,undefined` ([DEVELOPMENT.md](../DEVELOPMENT.md#sanitizers)). |
| `POLYSEG_BUILD_SCREENSHOTS` | `OFF` | Build `PolySeg_screenshots`, which renders the screenshots of this manual ([tools/screenshots/](../tools/screenshots/README.md)). |

## Offline Build

Configuring downloads spdlog from GitHub by default. On a machine without network access, either:

- install spdlog (`sudo apt-get install libspdlog-dev`) and configure with
  `-DPOLYSEG_USE_SYSTEM_SPDLOG=ON`, or
- copy an spdlog v1.15.3 source tree to the machine and point CMake at it:

```bash
git clone --branch v1.15.3 --depth 1 https://github.com/gabime/spdlog.git   # on a connected machine
cmake -S . -B build -DFETCHCONTENT_SOURCE_DIR_SPDLOG=/path/to/spdlog
```

For googletest, clone with `--recursive` while online, or configure with
`-DPOLYSEG_BUILD_TESTS=OFF`. Release packages are built with the downloaded spdlog v1.15.3, whose
license files `cmake --install` copies; an installed spdlog is covered by its distribution package.

## Tests

The tests need the googletest submodule (see [Build](#build)); configuring with tests on and
the submodule missing stops with an error that names the fix.

```bash
cd build
ctest --output-on-failure
```

The suites (GoogleTest) cover the label store and parser, dataset export and import, segcore
geometry, edgefit (temperature files, isotherms, livewire, statistics), the polygon canvas, the
plugin manager and serve protocol, project configuration, settings tabs and dialogs.

Code style (`tools/check_format.sh` checks the formatting of changed lines, as CI does), static
analysis, the coverage ratchet and commit conventions are described in
[DEVELOPMENT.md](../DEVELOPMENT.md).

## Installing a Source Build

After [building from source](#building-from-source), `cmake --install` copies the application
to a prefix in the standard layout:

```bash
cmake --install build --prefix ~/.local     # or: sudo cmake --install build (prefix /usr/local)
```

| Installed to | Content |
|--------------|---------|
| `bin/PolySeg` | the application |
| `share/applications/polyseg.desktop` | desktop entry |
| `share/metainfo/io.gitlab.lustachowicz.PolySeg.metainfo.xml` | AppStream description for software catalogues |
| `share/icons/hicolor/{scalable,256x256}/apps/` | application icon |
| `share/doc/PolySeg/` | LICENSE, NOTICE, THIRD-PARTY-LICENSES.md, README.md, this manual in `docs/`, `licenses/` (spdlog, {fmt}) |
| `share/PolySeg/examples/plugins/` | example plugins and their `requirements/` |
| `share/PolySeg/palettes/` | the built-in [palettes](thermal-data.md#thermal-palettes) as templates |

The installed binary uses the Qt it was built against (it is not bundled); `PolySeg --version`
prints the version.
