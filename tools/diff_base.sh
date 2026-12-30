#!/bin/sh
# Print the commit that the changes of this branch are compared with. Shared by
# check_format.sh and check_clang_tidy.sh; run it from the repository root.
#
# Usage: tools/diff_base.sh [BASE]
#   BASE defaults to $CI_MERGE_REQUEST_DIFF_BASE_SHA (merge request
#   pipelines), else to the merge base of HEAD and origin/$CI_DEFAULT_BRANCH
#   (origin/master outside CI), fetched when missing.
set -eu

base="${1:-${CI_MERGE_REQUEST_DIFF_BASE_SHA:-}}"
if [ -z "$base" ]; then
  branch="${CI_DEFAULT_BRANCH:-master}"
  if ! git rev-parse --verify --quiet "origin/$branch" > /dev/null; then
    git fetch --no-tags origin "+refs/heads/$branch:refs/remotes/origin/$branch" >&2
  fi
  # A shallow clone may not reach the merge base: deepen until it does.
  while ! base="$(git merge-base "origin/$branch" HEAD 2> /dev/null)"; do
    if [ "$(git rev-parse --is-shallow-repository)" != "true" ]; then
      echo "diff_base: no merge base between HEAD and origin/$branch" >&2
      exit 2
    fi
    git fetch --no-tags --deepen=200 origin HEAD \
      "+refs/heads/$branch:refs/remotes/origin/$branch" >&2
  done
elif ! git cat-file -e "$base^{commit}" 2> /dev/null; then
  git fetch --no-tags origin "$base" >&2
fi
echo "$base"
