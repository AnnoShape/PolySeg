# Development Guide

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
Static analysis for code quality:

```bash
# Analyze C++ files (requires C++17)
clang-tidy -checks=* libs/imgproc/convolution.h -- -std=c++17 -Ilibs
```

Configuration: `.clang-tidy`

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

System packages (Ubuntu/Debian, as in the CI job) and Qt 6.8+: see README.md, "Building from
Source". The unit tests need the googletest submodule.

```bash
# Fetch the googletest submodule (or clone with --recursive)
git submodule update --init

# Configure, build, test
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
cd build && ctest --output-on-failure
```

CMake options: `POLYSEG_BUILD_TESTS` (default `ON`; `OFF` builds only the application, no
googletest needed), `POLYSEG_USE_SYSTEM_SPDLOG` (default `OFF`: the pinned v1.15.3 is fetched;
`ON` uses an installed spdlog if found), `ENABLE_COVERAGE` (default `OFF`, requires tests).
Offline: install `libspdlog-dev` with `-DPOLYSEG_USE_SYSTEM_SPDLOG=ON`, or pass `-DFETCHCONTENT_SOURCE_DIR_SPDLOG=<local spdlog checkout>`.
Configuring with tests on and the submodule missing stops with an error that names the fix.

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
| `format-check` | `tools/check_format.sh`: clang-format on the C/C++ lines changed since the merge request base (or the merge base with `master`); skipped when no C/C++ file changed |
| `release-appimage` | Tags `v*` only, after the jobs above: Release build on Ubuntu 22.04, `tools/build_appimage.sh`, `--version` smoke test of the AppImage; the AppImage and its SHA-256 are kept as job artifacts (README, [Cutting a release](README.md#cutting-a-release)) |

### Coverage ratchet

`ENABLE_COVERAGE=ON` instruments every first-party library listed in `POLYSEG_COVERAGE_TARGETS`
(CMakeLists.txt); a new library target is added to that list. CI (`build-linux`) builds with `-DENABLE_COVERAGE=ON`, runs the `coverage` target and then
`tools/check_coverage.py`, which reads `build/coverage_project.info` and fails the job when line
coverage is below a minimum in `tools/coverage-thresholds.txt`. The file holds one
`<scope> <percent>` pair per line: `total` for all of `src/` and `libs/`, or a path prefix such
as `libs/segcore/` or `src/labelstore.` (the library's `.cpp` and `.h`). The failure message lists the actual and the required value of each scope.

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

## Commit Message Format

Follow Conventional Commits:

```
type(scope): subject

body explaining why

footer with references
```

Types: feat, fix, refactor, docs, test, chore, style

Example:
```
refactor(libs): extract image processing to imgproc module

Separate image manipulation code into header-only imgproc library
to enable reuse without Qt dependencies.
```
