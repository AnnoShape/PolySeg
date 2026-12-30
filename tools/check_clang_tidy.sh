#!/bin/sh
# clang-tidy on the C/C++ sources changed since BASE, with .clang-tidy.
#
# 1. BLOCKING_CHECKS (likely memory errors and undefined behaviour) on the whole
#    changed files: any finding fails the script.
# 2. Every check of .clang-tidy on the changed lines only: printed, never fails,
#    because the existing code predates the configuration.
# A changed header is checked through the .cpp file of the same name.
# Tests are left out: the analyzer needs over ten minutes for a large gtest file,
# and the test-sanitizers job runs them with AddressSanitizer and UBSan.
#
# Usage: tools/check_clang_tidy.sh BUILD_DIR [BASE]
#        tools/check_clang_tidy.sh BUILD_DIR --all   (step 1 on every source)
#   BUILD_DIR holds compile_commands.json (CMAKE_EXPORT_COMPILE_COMMANDS=ON) and
#   the generated Qt headers (build at least the *_autogen targets).
#   BASE: see tools/diff_base.sh.
# Environment: CLANG_TIDY and CLANG_TIDY_DIFF override the commands, JOBS the
#   number of parallel processes (default: nproc).
set -eu

# NewDelete and NewDeleteLeaks are left out: they misread QPointer and the functor
# object of QObject::connect; the test-sanitizers job covers such errors.
BLOCKING_CHECKS='-*,clang-analyzer-core.*,clang-analyzer-cplusplus.*,-clang-analyzer-cplusplus.NewDelete,-clang-analyzer-cplusplus.NewDeleteLeaks,clang-analyzer-deadcode.*,clang-analyzer-unix.*,bugprone-dangling-handle,bugprone-infinite-loop,bugprone-sizeof-expression,bugprone-string-constructor,bugprone-suspicious-memset-usage,bugprone-undefined-memory-manipulation,bugprone-unhandled-self-assignment,bugprone-use-after-move'

if [ $# -lt 1 ]; then
  echo "usage: tools/check_clang_tidy.sh BUILD_DIR [BASE | --all]" >&2
  exit 2
fi
cd "$(git rev-parse --show-toplevel)"
build="$1"
clang_tidy="${CLANG_TIDY:-clang-tidy}"
jobs="${JOBS:-$(nproc)}"

if [ ! -f "$build/compile_commands.json" ]; then
  echo "check_clang_tidy: $build/compile_commands.json not found" >&2
  exit 2
fi

# clang-tidy only prints a message and falls back to its defaults when
# .clang-tidy is invalid, so check for that first.
config="$("$clang_tidy" --verify-config 2>&1)" || { echo "$config" >&2; exit 2; }
if echo "$config" | grep -Eq 'error:|Error parsing|unknown (key|check)'; then
  echo "$config" >&2
  echo "check_clang_tidy: .clang-tidy is invalid" >&2
  exit 2
fi

base=""
if [ "${2:-}" = "--all" ]; then
  sources="$(git ls-files 'src/*.cpp' 'libs/*.cpp')"
else
  base="$(tools/diff_base.sh "${2:-}")"
  echo "Checking C/C++ files changed since $(git rev-parse --short "$base")"
  sources="$(git diff --name-only --diff-filter=ACMR "$base" HEAD -- \
      'src/*.cpp' 'src/*.h' 'libs/*.cpp' 'libs/*.h' \
    | while read -r file; do
        case "$file" in
          *.h) git ls-files "${file%.h}.cpp" "*/$(basename "$file" .h).cpp" ;;
          *) echo "$file" ;;
        esac
      done | sort -u)"
fi
# Only files that are part of the build have compile flags.
files=""
for file in $sources; do
  if grep -Fq "/$file\"" "$build/compile_commands.json"; then
    files="$files $file"
  else
    echo "not in compile_commands.json, skipped: $file"
  fi
done
if [ -z "$files" ]; then
  echo "No compiled C/C++ files changed; nothing to check."
  exit 0
fi

echo "== Blocking checks:$files"
status=0
# shellcheck disable=SC2086 # file names in this repository have no spaces
printf '%s\n' $files | xargs -P "$jobs" -n 1 \
  "$clang_tidy" -p "$build" --quiet --checks="$BLOCKING_CHECKS" --warnings-as-errors='*' \
  || status=$?

if [ -n "$base" ]; then
  tidy_diff="${CLANG_TIDY_DIFF:-}"
  if [ -z "$tidy_diff" ]; then
    tidy_diff="$(command -v clang-tidy-diff || command -v clang-tidy-diff.py \
      || ls /usr/bin/clang-tidy-diff-*.py 2> /dev/null | sort -V | tail -n 1)"
  fi
  echo "== All checks on the changed lines (advisory, does not fail)"
  if [ -n "$tidy_diff" ]; then
    git diff -U0 --no-color "$base" HEAD -- 'src/*' 'libs/*' \
      | "$tidy_diff" -p1 -path "$build" -j "$jobs" -quiet 2>&1 || true
  else
    echo "clang-tidy-diff not found; skipped"
  fi
fi

if [ "$status" -ne 0 ]; then
  echo "check_clang_tidy: blocking findings, see the errors above" >&2
  exit 1
fi
echo "No blocking clang-tidy findings."
