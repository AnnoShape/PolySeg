#!/usr/bin/env python3
"""Creates the GitLab Release of a tag (CI job publish-release).

  tools/publish_gitlab_release.py <tag> <file>...
  tools/publish_gitlab_release.py <tag> --print-notes

Uploads the files to the generic package registry of the project (package
"polyseg", version of the tag), downloads each one again without credentials
and compares the SHA-256, then creates the release with the section of
CHANGELOG.md for this version as its notes and one link per file. For every
file <name> the file <name>.sha256 (sha256sum format) must be given too.

Runs in a GitLab CI job: CI_API_V4_URL, CI_PROJECT_ID and CI_JOB_TOKEN come
from the environment. A release that already exists is never changed. Without
one the job can be retried: the registry serves the newest upload of a file.
"""

import argparse
import hashlib
import json
import os
import pathlib
import re
import sys
import urllib.error
import urllib.parse
import urllib.request

PACKAGE = "polyseg"
TIMEOUT_S = 600


class ReleaseError(Exception):
    pass


def version_of(tag):
    match = re.fullmatch(r"v(\d+\.\d+\.\d+)", tag)
    if not match:
        raise ReleaseError(f"tag {tag!r} is not vX.Y.Z")
    return match.group(1)


def changelog_section(text, version):
    """Body of the "## <version>" section, without its heading."""
    body, inside = [], False
    for line in text.splitlines():
        if line.startswith("## "):
            if inside:
                break
            words = line[3:].split()
            inside = bool(words) and words[0].strip("[]") == version
        elif inside:
            body.append(line)
    notes = "\n".join(body).strip()
    if not notes:
        raise ReleaseError(f'CHANGELOG.md has no text under "## {version}"')
    return notes


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_assets(paths):
    """{file name: content}; checks every file against its .sha256 file."""
    assets = {}
    for path in paths:
        if path.name in assets:
            raise ReleaseError(f"{path.name} is given twice")
        assets[path.name] = path.read_bytes()
    for name, data in assets.items():
        if name.endswith(".sha256"):
            if name.removesuffix(".sha256") not in assets:
                raise ReleaseError(f"{name} has no matching file")
            continue
        checksum = assets.get(name + ".sha256")
        if checksum is None:
            raise ReleaseError(f"{name}.sha256 is missing")
        if checksum.decode("ascii").split() != [sha256(data), name]:
            raise ReleaseError(f"{name}.sha256 does not match {name}")
    return assets


class GitLab:
    def __init__(self, api_url, project_id, job_token):
        self.project_url = f"{api_url}/projects/{urllib.parse.quote(project_id, safe='')}"
        self.job_token = job_token

    def request(self, method, url, body=None, content_type=None, authenticated=True):
        request = urllib.request.Request(url, data=body, method=method)
        if authenticated:
            request.add_header("JOB-TOKEN", self.job_token)
        if content_type:
            request.add_header("Content-Type", content_type)
        with urllib.request.urlopen(request, timeout=TIMEOUT_S) as response:
            return response.read()

    def release_exists(self, tag):
        try:
            self.request("GET", f"{self.project_url}/releases/{urllib.parse.quote(tag)}")
            return True
        except urllib.error.HTTPError as error:
            if error.code == 404:
                return False
            raise

    def file_url(self, version, name):
        return f"{self.project_url}/packages/generic/{PACKAGE}/{version}/{name}"

    def upload(self, version, name, data):
        url = self.file_url(version, name)
        self.request("PUT", url, data, "application/octet-stream")
        # As a visitor does it: no token (it must not follow a redirect to the
        # object storage either), so this also proves that the link is public.
        if sha256(self.request("GET", url, authenticated=False)) != sha256(data):
            raise ReleaseError(f"{name}: the registry returned different content")

    def create_release(self, tag, version, notes, names):
        payload = {
            "tag_name": tag,
            "name": f"PolySeg {version}",
            "description": notes,
            "assets": {
                "links": [
                    {
                        "name": name,
                        "url": self.file_url(version, name),
                        "direct_asset_path": f"/{name}",
                        "link_type": "other" if name.endswith(".sha256") else "package",
                    }
                    for name in names
                ]
            },
        }
        self.request("POST", f"{self.project_url}/releases", json.dumps(payload).encode(),
                     "application/json")


def publish(gitlab, tag, notes, assets):
    version = version_of(tag)
    if gitlab.release_exists(tag):
        raise ReleaseError(f"release {tag} already exists; it is not changed")
    for name, data in assets.items():
        gitlab.upload(version, name, data)
        print(f"uploaded {name} ({len(data)} bytes, sha256 {sha256(data)})")
    gitlab.create_release(tag, version, notes, list(assets))
    print(f"created release {tag}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("tag")
    parser.add_argument("files", nargs="*", type=pathlib.Path)
    parser.add_argument("--print-notes", action="store_true",
                        help="print the release notes and exit")
    args = parser.parse_args()
    try:
        changelog = pathlib.Path(__file__).resolve().parent.parent / "CHANGELOG.md"
        notes = changelog_section(changelog.read_text(encoding="utf-8"), version_of(args.tag))
        if args.print_notes:
            print(notes)
            return 0
        if not args.files:
            raise ReleaseError("no files given")
        assets = read_assets(args.files)
        gitlab = GitLab(os.environ["CI_API_V4_URL"], os.environ["CI_PROJECT_ID"],
                        os.environ["CI_JOB_TOKEN"])
        publish(gitlab, args.tag, notes, assets)
    except urllib.error.HTTPError as error:
        detail = error.read(2000).decode("utf-8", "replace")
        print(f"GitLab answered {error.code} to {error.url}: {detail}", file=sys.stderr)
        return 1
    except KeyError as error:
        print(f"{error.args[0]} is not set (this script runs in a GitLab CI job)", file=sys.stderr)
        return 1
    except (ReleaseError, OSError, UnicodeDecodeError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
