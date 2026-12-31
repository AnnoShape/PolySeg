#!/usr/bin/env bash
# Starts PolySeg.exe of an unpacked Windows package under Wine and checks the
# version it prints (CI job release-windows). Wine is not Windows: this shows
# that the program and its Qt platform plugins load with the packaged DLLs,
# nothing about dialogs, fonts or Windows security features.
#   tools/smoke_test_windows.sh <application folder> <expected version>
set -euo pipefail

if [ $# -ne 2 ]; then
  echo "usage: $0 <application folder> <expected version>" >&2
  exit 2
fi
app=$(realpath "$1")
version=$2

work=$(mktemp -d)
export WINEPREFIX="$work/prefix" WINEDEBUG=-all LC_ALL=C.UTF-8
unset DISPLAY WAYLAND_DISPLAY
trap 'wineserver -k 2> /dev/null || true; rm -rf "$work"' EXIT
timeout 300 wineboot --init > /dev/null 2>&1
# Wine does not pass QT_* variables of the host on, so they go into its registry.
set_variable() {
  wine reg add 'HKCU\Environment' /f /v "$1" /d "$2" > /dev/null
}
# Without it a GUI program without a console shows the version in a message box.
set_variable QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES 1

for platform in windows offscreen; do
  set_variable QT_QPA_PLATFORM "$platform"
  (cd "$app" && timeout 120 wine ./PolySeg.exe --version) > "$work/output.txt" 2> "$work/errors.txt" || {
    echo "PolySeg.exe --version failed with the Qt platform $platform" >&2
    cat "$work/output.txt" "$work/errors.txt" >&2
    exit 1
  }
  if ! tr -d '\r' < "$work/output.txt" | grep -Ex "PolySeg ${version//./\\.}( \([0-9a-f]+\))?"; then
    echo "unexpected output with the Qt platform $platform:" >&2
    cat "$work/output.txt" "$work/errors.txt" >&2
    exit 1
  fi
done
echo "smoke test under $(wine --version 2> /dev/null | tail -1) passed"
