#!/usr/bin/env python3
"""Check that relative links in Markdown files point to existing files.

Usage: check_markdown_links.py <repo_root> <file.md> [<file.md> ...]

Inline links and images ([text](target), ![alt](target)) and reference
definitions ([label]: target) are checked. External links (http, https,
mailto) and pure #anchors are ignored; a #fragment is stripped before the
path is resolved relative to the Markdown file. Fenced code blocks and
inline code spans are skipped. Exits 1 if any link is dead.
"""

import os
import re
import sys

INLINE_LINK = re.compile(r"!?\[[^\]]*\]\(\s*<?([^)\s>]+)>?(?:\s+\"[^\"]*\")?\s*\)")
REFERENCE_DEF = re.compile(r"^\s{0,3}\[[^\]]+\]:\s*<?(\S+?)>?(?:\s+.*)?$")
CODE_SPAN = re.compile(r"`[^`]*`")
EXTERNAL = re.compile(r"^(?:[a-zA-Z][a-zA-Z0-9+.-]*:|//)")


def iter_links(text):
    in_fence = False
    fence = ""
    for line_no, line in enumerate(text.splitlines(), start=1):
        stripped = line.lstrip()
        if stripped.startswith("```") or stripped.startswith("~~~"):
            marker = stripped[:3]
            if not in_fence:
                in_fence, fence = True, marker
            elif marker == fence:
                in_fence = False
            continue
        if in_fence:
            continue
        line = CODE_SPAN.sub("", line)
        for match in INLINE_LINK.finditer(line):
            yield line_no, match.group(1)
        match = REFERENCE_DEF.match(line)
        if match:
            yield line_no, match.group(1)


def check_file(repo_root, md_path):
    errors = []
    full_path = os.path.join(repo_root, md_path)
    with open(full_path, encoding="utf-8") as handle:
        text = handle.read()
    base_dir = os.path.dirname(full_path)
    for line_no, target in iter_links(text):
        if target.startswith("#") or EXTERNAL.match(target):
            continue
        path = target.split("#", 1)[0].split("?", 1)[0]
        if not path:
            continue
        if path.startswith("/"):
            resolved = os.path.join(repo_root, path.lstrip("/"))
        else:
            resolved = os.path.join(base_dir, path)
        if not os.path.exists(resolved):
            errors.append(f"{md_path}:{line_no}: dead link '{target}'")
    return errors


def main(argv):
    if len(argv) < 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    repo_root = argv[1]
    errors = []
    for md_path in argv[2:]:
        if not os.path.isfile(os.path.join(repo_root, md_path)):
            errors.append(f"{md_path}: file not found")
            continue
        errors.extend(check_file(repo_root, md_path))
    for error in errors:
        print(error)
    if errors:
        return 1
    print(f"OK: {len(argv) - 2} Markdown file(s), no dead relative links")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
