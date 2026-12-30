#!/usr/bin/env python3
"""Completes and checks the DLL imports of a Windows application folder.

  tools/collect_dlls.py <app dir> [--from <dir>]... [--objdump <program>]

Reads the import tables of every .exe and .dll below <app dir>. An imported
DLL must be in the top folder of <app dir> (Windows looks there for the
application and for its plugins), be copied there from the first --from
directory that has it, or be part of Windows (SYSTEM_DLLS). Anything else is
an error: PolySeg would not start on a user's computer. Without --from the
folder is only checked.
"""

import argparse
import pathlib
import re
import shutil
import subprocess
import sys

# DLLs of every supported Windows (10 1809 and later). A new name here must be
# a documented part of Windows, never a redistributable (e.g. vcruntime140).
SYSTEM_DLLS = frozenset(
    """
    advapi32 authz bcrypt cfgmgr32 comctl32 comdlg32 crypt32 d2d1 d3d11 d3d12
    d3d9 dcomp dnsapi dwmapi dwrite dxgi gdi32 imm32 iphlpapi kernel32 mpr
    msvcrt ncrypt netapi32 ntdll ole32 oleaut32 rpcrt4 secur32 setupapi shcore
    shell32 shlwapi user32 userenv uxtheme version windowscodecs winhttp winmm
    winspool.drv ws2_32 wtsapi32
    """.split()
)


def is_system_dll(name):
    name = name.lower()
    # API sets: names the Windows loader itself maps to system DLLs.
    if name.startswith(("api-ms-win-core-", "api-ms-win-shcore-")):
        return True
    return name.removesuffix(".dll") in SYSTEM_DLLS


def parse_imports(objdump_output):
    return re.findall(r"^\s*DLL Name:\s*(\S+)\s*$", objdump_output, re.MULTILINE)


def read_imports(path, objdump):
    result = subprocess.run(
        [objdump, "-p", str(path)], check=True, capture_output=True, text=True, errors="replace"
    )
    return parse_imports(result.stdout)


def find_dll(name, directories):
    """Path of `name` (compared as on Windows, without case) or None."""
    for directory in directories:
        for path in sorted(directory.iterdir()):
            if path.name.lower() == name.lower() and path.is_file():
                return path
    return None


def collect(app_dir, sources, imports_of):
    """Copies missing DLLs into `app_dir`; returns (copied, missing)."""
    pending = sorted(p for p in app_dir.rglob("*") if p.suffix.lower() in (".exe", ".dll"))
    if not pending:
        raise ValueError(f"no .exe or .dll in {app_dir}")
    copied, missing = [], []
    while pending:
        binary = pending.pop()
        for name in imports_of(binary):
            if is_system_dll(name) or find_dll(name, [app_dir]):
                continue
            source = find_dll(name, sources)
            if source is None:
                missing.append((binary.relative_to(app_dir).as_posix(), name))
                continue
            target = app_dir / source.name
            shutil.copyfile(source, target)
            copied.append(source.name)
            pending.append(target)
    return copied, missing


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("app_dir", type=pathlib.Path)
    parser.add_argument("--from", dest="sources", type=pathlib.Path, action="append", default=[])
    parser.add_argument("--objdump", default="x86_64-w64-mingw32-objdump")
    args = parser.parse_args()

    copied, missing = collect(
        args.app_dir, args.sources, lambda path: read_imports(path, args.objdump)
    )
    for name in copied:
        print(f"copied {name}")
    for binary, name in missing:
        print(f"{binary} needs {name}, which is neither packaged nor part of Windows",
              file=sys.stderr)
    if missing:
        return 1
    print(f"DLL check passed: every import in {args.app_dir} is packaged or part of Windows")
    return 0


if __name__ == "__main__":
    sys.exit(main())
