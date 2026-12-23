#!/usr/bin/env python3
"""Fail when line coverage drops below the thresholds stored in the repo.

Reads an lcov tracefile (.info) directly instead of parsing the text output
of `lcov --summary`, so it does not depend on the lcov version (1.x or 2.x).

Usage:
  check_coverage.py TRACEFILE [--thresholds FILE] [--base-dir DIR]

Exit codes: 0 all thresholds met, 1 a threshold is not met or a scope has
no coverage data, 2 invalid input (missing tracefile, bad threshold file).
"""

import argparse
import os
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_THRESHOLDS = os.path.join(SCRIPT_DIR, "coverage-thresholds.txt")
DEFAULT_BASE_DIR = os.path.dirname(SCRIPT_DIR)


def parse_tracefile(path):
  """Returns {source path: (lines found, lines hit)} from an lcov tracefile.

  Records for the same source file are merged line by line, as lcov does.
  """
  lines_by_file = {}
  totals_by_file = {}
  current = None
  record_lines = None
  record_totals = [0, 0]
  with open(path, encoding="utf-8", errors="replace") as handle:
    for raw in handle:
      line = raw.strip()
      if line.startswith("SF:"):
        current = line[3:]
        record_lines = lines_by_file.setdefault(current, {})
        record_totals = [0, 0]
      elif current is None:
        continue
      elif line.startswith("DA:"):
        # DA:<line>,<count>[,<checksum>]; count may be "-" in some versions.
        fields = line[3:].split(",")
        if len(fields) < 2:
          continue
        try:
          number = int(fields[0])
          count = int(float(fields[1]))
        except ValueError:
          continue
        record_lines[number] = record_lines.get(number, 0) + max(count, 0)
      elif line.startswith("LF:"):
        record_totals[0] = int(line[3:] or 0)
      elif line.startswith("LH:"):
        record_totals[1] = int(line[3:] or 0)
      elif line == "end_of_record":
        if not record_lines:
          # No DA lines: fall back to the LF/LH summary of the record.
          old = totals_by_file.get(current, (0, 0))
          totals_by_file[current] = (max(old[0], record_totals[0]),
                                     max(old[1], record_totals[1]))
        current = None

  result = {}
  for name in set(lines_by_file) | set(totals_by_file):
    data = lines_by_file.get(name, {})
    if data:
      result[name] = (len(data), sum(1 for c in data.values() if c > 0))
    else:
      result[name] = totals_by_file.get(name, (0, 0))
  return result


def parse_thresholds(path):
  """Returns [(scope, minimum percent)] in file order."""
  thresholds = []
  with open(path, encoding="utf-8") as handle:
    for number, raw in enumerate(handle, start=1):
      line = raw.split("#", 1)[0].strip()
      if not line:
        continue
      fields = line.split()
      if len(fields) != 2:
        raise ValueError(f"{path}:{number}: expected '<scope> <percent>'")
      try:
        minimum = float(fields[1])
      except ValueError:
        raise ValueError(f"{path}:{number}: '{fields[1]}' is not a number")
      if not 0.0 <= minimum <= 100.0:
        raise ValueError(f"{path}:{number}: {minimum} is outside [0, 100]")
      thresholds.append((fields[0], minimum))
  if not thresholds:
    raise ValueError(f"{path}: no thresholds defined")
  return thresholds


def relative_path(name, base_dir):
  absolute = os.path.normpath(name)
  base = os.path.normpath(base_dir)
  if absolute == base or absolute.startswith(base + os.sep):
    return os.path.relpath(absolute, base).replace(os.sep, "/")
  return name.replace(os.sep, "/")


def main():
  parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
  parser.add_argument("tracefile", help="lcov tracefile, e.g. coverage_project.info")
  parser.add_argument("--thresholds", default=DEFAULT_THRESHOLDS,
                      help="threshold file (default: %(default)s)")
  parser.add_argument("--base-dir", default=DEFAULT_BASE_DIR,
                      help="repository root used for path prefixes (default: %(default)s)")
  args = parser.parse_args()

  try:
    thresholds = parse_thresholds(args.thresholds)
  except (OSError, ValueError) as error:
    print(f"check_coverage: {error}", file=sys.stderr)
    return 2
  try:
    files = parse_tracefile(args.tracefile)
  except OSError as error:
    print(f"check_coverage: cannot read tracefile: {error}", file=sys.stderr)
    return 2

  files = {relative_path(name, args.base_dir): data for name, data in files.items()}

  failed = False
  if not files:
    print(f"check_coverage: no line coverage data found in {args.tracefile}")
  shown = relative_path(os.path.abspath(args.thresholds), args.base_dir)
  print(f"Line coverage thresholds from {shown}:")
  for scope, minimum in thresholds:
    selected = [data for name, data in files.items()
                if scope == "total" or name.startswith(scope)]
    found = sum(data[0] for data in selected)
    hit = sum(data[1] for data in selected)
    if found == 0:
      print(f"  FAIL {scope}: no data found (required {minimum:.1f}%)")
      failed = True
      continue
    actual = 100.0 * hit / found
    status = "ok  " if actual >= minimum else "FAIL"
    print(f"  {status} {scope}: {actual:.2f}% ({hit} of {found} lines), "
          f"required {minimum:.1f}%")
    if actual < minimum:
      failed = True

  if failed:
    print("Coverage is below the required minimum. Add tests, or justify lowering "
          "the value in tools/coverage-thresholds.txt in the merge request.")
    return 1
  return 0


if __name__ == "__main__":
  sys.exit(main())
