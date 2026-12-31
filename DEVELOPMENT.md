# Development Guide

How to build, test and change PolySeg. The user manual is in [docs/](docs/README.md).

## Coding Conventions

- **Language:** code, comments, documentation and commit messages are in English, without emoji or
  decorative symbols.
- **Style:** C++17 and the [Google C++ Style
  Guide](https://google.github.io/styleguide/cppguide.html) as configured in `.clang-format`:
  opening braces on their own line (Allman), 2 spaces, 100 columns, `int* ptr`.
- **Names:** classes and functions `PascalCase` (`PolygonCanvas`, `FinishCurrentPolygon`), variables
  `snake_case`, member variables with a trailing underscore (`polygons_`). Constants are
  `kMaxHistory` in most files and `POINT_SELECT_TOLERANCE` in older classes; follow the file.
- **Qt:** Qt types and containers, signals and slots in the application (`src/`); standard C++
  without Qt in `libs/`. File access and other slow work must not block the user interface.
- **Structure:** logic that needs no widget goes into `libs/` or into a class that can be tested
  without `MainWindow`.
- **Label format:** `class_id x1 y1 x2 y2 ...` with values from 0 to 1
  ([Label Format](docs/label-format.md)) is a contract. Existing projects must open and save
  unchanged; other formats are optional exports.
- **Tests:** new logic comes with unit tests, a new load or save path with a round-trip test.

## Code Style & Analysis Tools

### clang-format
Automatically format code according to Google C++ Style Guide:

```bash
# Check the C/C++ lines changed since the merge base with origin/master (as CI does)
tools/check_format.sh
# Reformat only the lines changed since origin/master
git diff -U0 origin/master -- '*.cpp' '*.h' | clang-format-diff -p1 -i
```

About half of the existing files predate `.clang-format`, so format changed lines only; do not
reformat whole files in a feature merge request. New files are formatted in full.

Configuration: `.clang-format`. CI (`format-check`) uses clang-format 18 from Ubuntu 24.04.

### clang-tidy
Static analysis for code quality. It needs a build directory with `compile_commands.json` and the
generated Qt headers:

```bash
cmake -S . -B build-tidy -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build-tidy --target PolySeg_lib_autogen
# Files changed since the merge base with origin/master (as CI does)
tools/check_clang_tidy.sh build-tidy
# The blocking checks on every source file
tools/check_clang_tidy.sh build-tidy --all
```

A small set of checks for likely memory errors and undefined behaviour (`BLOCKING_CHECKS` in the
script) runs on the whole changed files of `src/` and `libs/` and fails the CI job `clang-tidy`.
All checks of `.clang-tidy` are reported for the changed lines only and never fail.

Configuration: `.clang-tidy`. CI uses clang-tidy 18 from Ubuntu 24.04. After editing the file run
`clang-tidy --verify-config`: one unknown key makes clang-tidy ignore the whole file.

### Sanitizers
`POLYSEG_SANITIZE` builds everything (application, libraries, tests, spdlog, googletest) with
AddressSanitizer and UndefinedBehaviorSanitizer (GCC or Clang), as the CI job `test-sanitizers`
does:

```bash
cmake -S . -B build-sanitizers -DCMAKE_BUILD_TYPE=Debug -DPOLYSEG_SANITIZE=address,undefined
cmake --build build-sanitizers -j$(nproc)
cd build-sanitizers
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1 ctest --output-on-failure
```

Any report, including a memory leak, fails the test. There is no suppressions file because no Qt
false positive is known; if one appears, add a file under `tests/` and pass it with `LSAN_OPTIONS`.

### cppcheck
Static code analysis tool:

```bash
# Run cppcheck with C++17 standard
cppcheck --std=c++17 --language=c++ \
  -Ilibs -Isrc \
  --exclude-dir=external \
  --exclude-dir=build \
  --exclude-dir=test123 \
  libs/ src/ tests/
```

**Important:** cppcheck requires `--language=c++` flag to properly analyze C++17 namespace syntax.

Configuration files:
- `.cppcheck` - Project-level configuration (for IDE integration)
- `.cppcheckignore` - Paths to exclude from analysis

### IDE Configuration

#### CLion / JetBrains IDEs
1. Go to Settings → Languages & Frameworks → C/C++ → Cppcheck
2. Enable Cppcheck
3. Set options:
   - Language: C++
   - Standard: C++17
   - Include paths: `-Ilibs -Isrc`
   - Exclude directories: external, build, test123

#### VSCode
Install cppcheck extension and configure in `.vscode/settings.json`:

```json
{
  "cppcheck.cppcheckArgs": ["--std=c++17", "--language=c++"],
  "cppcheck.includePaths": ["libs", "src"],
  "cppcheck.excludedPaths": ["external", "build", "test123"]
}
```

## Build Instructions

System packages (Ubuntu/Debian, as in the CI job) and Qt 6.8+: see
[Building from Source](docs/building.md). The unit tests need the googletest submodule.

```bash
# Fetch the googletest submodule (or clone with --recursive)
git submodule update --init

# Configure, build, test
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
cd build && ctest --output-on-failure
```

CMake options: `POLYSEG_BUILD_TESTS` (default `ON`; `OFF` builds only the application, no googletest
needed), `POLYSEG_USE_SYSTEM_SPDLOG` (default `OFF`: the pinned v1.15.3 is fetched; `ON` uses an
installed spdlog if found), `ENABLE_COVERAGE` (default `OFF`, requires tests). Offline: install
`libspdlog-dev` with `-DPOLYSEG_USE_SYSTEM_SPDLOG=ON`, or pass
`-DFETCHCONTENT_SOURCE_DIR_SPDLOG=<local spdlog checkout>`. Configuring with tests on and the
submodule missing stops with an error that names the fix.

## Library Modules

### imgproc (Header-only)
Image processing components:
- `Frame<T>` - Generic frame/image container
- `Kernel<N>` - Convolution kernel
- `Convolution` - Convolution filter application

Pure C++ without Qt dependencies - can be used independently.

### segcore (Static library)
Annotation and project management:
- `AnnotationSet` - Manages polygon annotations with undo/redo
- `Artifact` - Image data container (supports multiple formats)
- `Segment` - Single polygon definition
- `Geometry` - Point-in-polygon, hit testing utilities
- `Project` - Multi-image annotation project management
- `NormalizedFormatSerializer` - Native label format read/write (precision), YOLO box export
- `CocoSerializer` - COCO instance segmentation JSON export

Pure C++ without Qt dependencies - can be used independently.

### edgefit (Static library)
Edge tools on a temperature field:
- `edge_field.h`, `isolines.h` - smoothed field and gradient, isotherms
- `livewire.h`, `canny.h` - snapping, path tracing and polygon fitting; edge map
- `temperature_file.h`, `temperature_stats.h` - matrix parser, statistics per polygon

Pure C++ without Qt dependencies; uses the point types of segcore.

## Testing

```bash
# Run all tests
ctest -j$(nproc) --output-on-failure

# Run specific test
ctest -R segcore_unit_tests --output-on-failure

# Run with verbose output
ctest -VV
```

### CI jobs

`.gitlab-ci.yml` runs on merge requests, on `master`, on branch pushes without an open merge
request and on release tags `v*`:

| Job | What it checks |
|-----|----------------|
| `build-linux` | Debug build with `-DENABLE_COVERAGE=ON`, all tests, lcov report, coverage ratchet |
| `build-linux-release` | Release build (`-O2`, `NDEBUG`) with all tests; `cmake --install` into a staging prefix checked by `tools/check_install.sh` |
| `build-linux-no-tests` | Clone without the googletest submodule: clear configure error with tests on, application builds with `-DPOLYSEG_BUILD_TESTS=OFF` |
| `test-sanitizers` | Debug build with AddressSanitizer and UndefinedBehaviorSanitizer, all tests (see [Sanitizers](#sanitizers)) |
| `clang-tidy` | `tools/check_clang_tidy.sh` on the changed files (see [clang-tidy](#clang-tidy)) |
| `format-check` | `tools/check_format.sh`: clang-format on the C/C++ lines changed since the merge request base (or the merge base with `master`); skipped when no C/C++ file changed |
| `release-appimage` | Tags `v*` only, after the jobs above: Release build on Ubuntu 22.04, `tools/build_appimage.sh`, `--version` smoke test of the AppImage |
| `release-windows` | Tags `v*` only, after the test jobs: cross-compiled Windows package, `tools/build_windows_zip.sh`, `--version` smoke test under Wine ([Windows package](#windows-package)) |
| `publish-release` | Tags `v*` only, after both packages: GitLab Release with the files and the notes from `CHANGELOG.md` ([Cutting a release](#cutting-a-release)) |

`release-appimage-trial` and `release-windows-trial` build the same packages from a branch or merge
request pipeline; they start only when you press play and publish nothing.

### Coverage ratchet

`ENABLE_COVERAGE=ON` instruments every first-party library listed in `POLYSEG_COVERAGE_TARGETS`
(CMakeLists.txt); a new library target is added to that list. CI (`build-linux`) builds with
`-DENABLE_COVERAGE=ON`, runs the `coverage` target and then `tools/check_coverage.py`, which reads
`build/coverage_project.info` and fails the job when line coverage is below a minimum in
`tools/coverage-thresholds.txt`. The file holds one `<scope> <percent>` pair per line: `total` for
all of `src/` and `libs/`, or a path prefix such as `libs/segcore/` or `src/labelstore.` (the
library's `.cpp` and `.h`). The failure message lists the actual and the required value of each
scope.

Check locally (requires lcov):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DENABLE_COVERAGE=ON
cmake --build build -j$(nproc) && cmake --build build --target coverage
python3 tools/check_coverage.py build/coverage_project.info
```

Raising the threshold: the merge request that raises coverage also raises the matching values in
`tools/coverage-thresholds.txt` to the new figure from its pipeline minus 0.5 percentage point
(the margin absorbs small differences between compilers and lcov versions), and updates the
baseline comment. A new library gets its own line in the same way. Lowering a value needs a
justification in the merge request description.

## Windows package

The Windows zip is cross-compiled on Linux with MinGW-w64; no Windows computer or paid CI is
needed. The compiler must match the one Qt was built with: the Qt package `win64_mingw` 6.8.3 comes
from MinGW-w64 GCC 13.1 with POSIX threads, SEH exceptions and `msvcrt`, and Ubuntu 24.04 has GCC
13.2 of the same flavour. Check both again before changing `QT_VERSION` or the Ubuntu release.

On Ubuntu 24.04 (or in an `ubuntu:24.04` container), with a Linux Qt 6.8.3 in `~/Qt`:

```bash
sudo apt install g++-mingw-w64-x86-64-posix cmake ninja-build zip wine wine64
aqt install-qt windows desktop 6.8.3 win64_mingw --modules qtimageformats --archives qtbase \
  --outputdir ~/QtWin
cmake -G Ninja -S . -B build-windows -DCMAKE_BUILD_TYPE=Release -DPOLYSEG_BUILD_TESTS=OFF \
  -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/mingw-w64-x86_64.cmake \
  -DCMAKE_PREFIX_PATH=~/QtWin/6.8.3/mingw_64 -DQT_HOST_PATH=~/Qt/6.8.3/gcc_64
cmake --build build-windows -j$(nproc)
tools/build_windows_zip.sh build-windows ~/QtWin/6.8.3/mingw_64 release
```

`tools/collect_dlls.py` copies the Qt and compiler DLLs by following the import tables and fails
when a needed DLL is neither in the package nor part of Windows. `tools/smoke_test_windows.sh`
starts the unpacked program under Wine.

With `-DPOLYSEG_BUILD_TESTS=ON` the unit tests are built too and can run under Wine. Wine ignores
`QT_*` variables of the host, so set `QT_QPA_PLATFORM=offscreen` and `QT_PLUGIN_PATH` with
`wine reg add 'HKCU\Environment'`, and add the DLL folders with `WINEPATH`. `POLYSEG_TEST_WINE=1`
(also in that registry key) lets `mainwindow_tests` use the registry of the Wine prefix; never set
it on a real Windows account. Tests that need symbolic links or `/bin/sh` are skipped or not built.
Wine is not Windows: a release needs a check on a real computer.

## Cutting a release

The version has one source, `project(PolySeg VERSION X.Y.Z)` in `CMakeLists.txt`.

1. In a merge request, set the version and write the section `## X.Y.Z` in `CHANGELOG.md`; it
   becomes the text of the release page (the test `changelog_has_version` checks that it exists).
   Preview: `tools/publish_gitlab_release.py vX.Y.Z --print-notes`. Add the version with the release
   date at the top of `<releases>` in `resources/linux/io.gitlab.lustachowicz.PolySeg.metainfo.xml`
   (checked by the test `metainfo_has_version`).
2. Start `release-appimage-trial` and `release-windows-trial` in its pipeline and try both packages,
   the zip on a real Windows computer.
3. After the merge, tag the commit on `master` and push the tag:

   ```bash
   git checkout master && git pull
   git tag -a vX.Y.Z -m "PolySeg X.Y.Z"
   git push origin vX.Y.Z
   ```

4. The tag pipeline runs the tests, builds the AppImage and the zip (both jobs fail when the tag
   does not match the CMake version) and then `publish-release`. It uploads the files with their
   `.sha256` files to the generic package registry of the project, downloads them again without
   credentials to compare the checksums, and creates the release. The files do not depend on the
   pipeline or its artifacts. Permanent addresses:
   `https://gitlab.com/lustachowicz/PolySeg/-/releases/vX.Y.Z/downloads/<file>`.
5. Copy the release to GitHub (the mirror copies branches and tags, not releases). The GitHub
   repository must not be archived and must already have the tag:

   ```bash
   tools/publish_github_release.sh --dry-run vX.Y.Z   # downloads and checks, changes nothing
   tools/publish_github_release.sh vX.Y.Z
   ```

If `publish-release` fails before it creates the release, retry the job. An existing release is
never changed: fix the problem and release a new patch version.

## Commit Message Format

Follow Conventional Commits:

```
type(scope): subject

body explaining what changed and why

footer with references
```

- Types: `feat`, `fix`, `refactor`, `docs`, `test`, `chore`, `style`, `ci`
- Scope: optional, for example `canvas`, `mainwindow`, `plugins`, `ui`
- Subject: at most 50 characters, imperative mood, no period at the end
- Body: wrapped at 72 characters; what changed and why, not how. When code is removed, say what
  and why.

Example:
```
refactor(libs): extract imgproc module

Separate image manipulation code into header-only imgproc library
to enable reuse without Qt dependencies.
```

## Merge Requests

Branch from `master` as `<type>/<short-name>` and open a merge request on
[GitLab](https://gitlab.com/lustachowicz/PolySeg/-/merge_requests). Before that, run
`tools/check_format.sh` and the tests. CI must pass, and line coverage must not drop
([Coverage ratchet](#coverage-ratchet)).
