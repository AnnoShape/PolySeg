#!/usr/bin/env python3
"""Checks that the newest release in the AppStream file is the given version.

  tools/check_metainfo_version.py <metainfo.xml> <X.Y.Z>
"""
import sys
import xml.etree.ElementTree as ElementTree


def main():
    if len(sys.argv) != 3:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    path, expected = sys.argv[1:]
    release = ElementTree.parse(path).find("releases/release")
    found = None if release is None else release.get("version")
    if found != expected:
        print(f"{path}: first release is {found}, expected {expected}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
