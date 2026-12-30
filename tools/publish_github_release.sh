#!/usr/bin/env bash
# Copies a GitLab release of PolySeg to GitHub (DEVELOPMENT.md, "Cutting a
# release"). The mirror pushes branches and tags only, not releases.
#   tools/publish_github_release.sh [--dry-run] <tag>
# Downloads the files of the GitLab release, checks each one against its
# .sha256 file and creates the GitHub release of the same tag with the same
# notes and files. The tag must already be on GitHub and name the same commit.
# --dry-run downloads and checks everything but changes nothing on GitHub.
# Needs curl, python3 and an authenticated gh with write access.
set -euo pipefail

gitlab_api=${POLYSEG_GITLAB_API:-https://gitlab.com/api/v4}
gitlab_project=lustachowicz%2FPolySeg
github_repo=lstachowicz/PolySeg

dry_run=0
if [ "${1:-}" = "--dry-run" ]; then
  dry_run=1
  shift
fi
if [ $# -ne 1 ] || [[ ! "$1" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
  echo "usage: $0 [--dry-run] vX.Y.Z" >&2
  exit 2
fi
tag=$1

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/files"

echo "Reading GitLab release $tag"
curl -fsSL --retry 3 -o "$work/release.json" "$gitlab_api/projects/$gitlab_project/releases/$tag"

# Writes notes.md, commit and links ("name<TAB>url" lines). File names become
# local paths and gh arguments, so only plain names are accepted.
python3 -I - "$work" "$gitlab_api" <<'PY'
import json, pathlib, re, sys

work, api = pathlib.Path(sys.argv[1]), sys.argv[2]
release = json.loads((work / "release.json").read_text(encoding="utf-8"))
lines = []
for link in release["assets"]["links"]:
    name, url = link["name"], link["url"]
    if not re.fullmatch(r"PolySeg-[A-Za-z0-9._-]+", name):
        sys.exit(f"unexpected file name in the release: {name!r}")
    if not url.startswith(api + "/projects/") or re.search(r"\s", url):
        sys.exit(f"unexpected address of {name}: {url!r}")
    lines.append(f"{name}\t{url}\n")
if not lines:
    sys.exit("the GitLab release has no files")
(work / "links").write_text("".join(lines), encoding="utf-8")
(work / "notes.md").write_text(release["description"] + "\n", encoding="utf-8")
(work / "commit").write_text(release["commit"]["id"] + "\n", encoding="utf-8")
PY

while IFS=$'\t' read -r name url; do
  echo "Downloading $name"
  curl -fsSL --retry 3 -o "$work/files/$name" "$url"
done < "$work/links"

cd "$work/files"
files=()
for file in *; do
  files+=("$file")
  case "$file" in *.sha256) continue ;; esac
  if [ ! -f "$file.sha256" ]; then
    echo "$file has no .sha256 file in the release" >&2
    exit 1
  fi
  # The checksum file must name this file, not another one that happens to match.
  if [ "$(awk '{print $2}' "$file.sha256")" != "$file" ]; then
    echo "$file.sha256 does not name $file" >&2
    exit 1
  fi
  sha256sum --check --strict "$file.sha256"
done

problems=0
problem() {
  echo "GitHub: $1" >&2
  problems=1
}
if [ "$(gh api "repos/$github_repo" --jq .archived)" != "false" ]; then
  problem "$github_repo is archived (read-only); unarchive it first"
fi
github_commit=$(gh api "repos/$github_repo/commits/$tag" --jq .sha 2> /dev/null) || github_commit=""
if [ -z "$github_commit" ]; then
  problem "tag $tag does not exist; push or mirror it first"
elif [ "$github_commit" != "$(cat "$work/commit")" ]; then
  problem "tag $tag is commit $github_commit, on GitLab $(cat "$work/commit")"
fi
if gh release view "$tag" --repo "$github_repo" > /dev/null 2>&1; then
  problem "release $tag already exists; it is not changed"
fi

if [ "$dry_run" -eq 1 ]; then
  echo "Dry run: would create release $tag of $github_repo with:"
  printf '  %s\n' "${files[@]}"
  exit "$problems"
fi
if [ "$problems" -ne 0 ]; then
  exit 1
fi
gh release create "$tag" --repo "$github_repo" --verify-tag \
  --title "PolySeg ${tag#v}" --notes-file "$work/notes.md" "${files[@]}"
