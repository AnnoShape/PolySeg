#!/bin/sh
# Fail when the C/C++ lines changed since BASE are not formatted with the
# repository .clang-format (the equivalent of clang-format --dry-run --Werror
# restricted to the changed lines).
#
# Only changed lines are checked because about half of the existing files
# predate .clang-format; whole-file checks would fail on untouched code.
# A new file is checked in full, since every line of it is changed.
#
# Usage: tools/check_format.sh [BASE]
#   BASE defaults to $CI_MERGE_REQUEST_DIFF_BASE_SHA (merge request
#   pipelines), else to the merge base of HEAD and origin/$CI_DEFAULT_BRANCH
#   (origin/master outside CI), fetched when missing.
# Environment: CLANG_FORMAT_DIFF overrides the clang-format-diff command,
#   CLANG_FORMAT the clang-format binary it calls.
set -eu

cd "$(git rev-parse --show-toplevel)"

base="${1:-${CI_MERGE_REQUEST_DIFF_BASE_SHA:-}}"
if [ -z "$base" ]; then
  branch="${CI_DEFAULT_BRANCH:-master}"
  if ! git rev-parse --verify --quiet "origin/$branch" > /dev/null; then
    git fetch --no-tags origin "+refs/heads/$branch:refs/remotes/origin/$branch"
  fi
  # A shallow clone may not reach the merge base: deepen until it does.
  while ! base="$(git merge-base "origin/$branch" HEAD 2> /dev/null)"; do
    if [ "$(git rev-parse --is-shallow-repository)" != "true" ]; then
      echo "check_format: no merge base between HEAD and origin/$branch" >&2
      exit 2
    fi
    git fetch --no-tags --deepen=200 origin HEAD \
      "+refs/heads/$branch:refs/remotes/origin/$branch"
  done
elif ! git cat-file -e "$base^{commit}" 2> /dev/null; then
  git fetch --no-tags origin "$base"
fi

echo "Checking C/C++ lines changed since $(git rev-parse --short "$base")"

files="$(git diff --name-only --diff-filter=ACMR "$base" HEAD -- \
  '*.cpp' '*.cc' '*.cxx' '*.h' '*.hpp' ':!external/' ':!build/')"
if [ -z "$files" ]; then
  echo "No C/C++ files changed; nothing to check."
  exit 0
fi
echo "$files"

if [ -n "${CLANG_FORMAT_DIFF:-}" ]; then
  format_diff="$CLANG_FORMAT_DIFF"
elif command -v clang-format-diff > /dev/null; then
  format_diff="clang-format-diff"
else
  format_diff="$(ls /usr/bin/clang-format-diff-* 2> /dev/null | sort -V | tail -n 1)"
fi
if [ -z "$format_diff" ]; then
  echo "check_format: clang-format-diff not found" >&2
  exit 2
fi
clang_format="${CLANG_FORMAT:-clang-format}"
"$clang_format" --version

status=0
# shellcheck disable=SC2086 # file names in this repository have no spaces
output="$(git diff -U0 --no-color "$base" HEAD -- $files \
  | $format_diff -p1 -style=file -binary "$clang_format")" || status=$?
if [ -n "$output" ]; then
  echo "$output"
  echo "Formatting differs from .clang-format in the lines above." \
       "Fix with: git diff -U0 $base -- <files> | clang-format-diff -p1 -i" >&2
  exit 1
fi
if [ "$status" -ne 0 ]; then
  echo "check_format: $format_diff failed with status $status" >&2
  exit 2
fi
echo "Formatting of the changed lines matches .clang-format."
