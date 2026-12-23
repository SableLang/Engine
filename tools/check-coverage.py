#!/usr/bin/env python3
"""Fails when the tests cover too little of any package.

    sable test --coverage
    python3 -I tools/check-coverage.py [LCOV]

Run from the repository root. Reads the LCOV file 'sable test --coverage'
writes (target/coverage/lcov.info unless another is named), adds up the lines
and branches of each package's files, and compares each package with the
thresholds of AGENTS.md: 85% of lines and 70% of branches. Each is held to
them alone, so that a well tested package does not hide another. Exit status 1
when one is below a threshold, 0 otherwise.

What a generator wrote (target/generated/) is left out: it is of no package's
files, much of it is of the tests' own types, and a generator is held to its
snapshots.

'sable test --coverage' writes no report when no package it tested has code.
That passes only while no package has any: once one does, a missing report is
a failure.
"""

import pathlib
import re
import sys

# What is counted: its name, LCOV's records for found and hit, the threshold.
THRESHOLDS = [("lines", "LF", "LH", 85), ("branches", "BRF", "BRH", 70)]


def has_code(path):
    """Whether a source file has more than its module line and comments."""
    lines = (line.strip() for line in path.read_text(encoding="utf-8").splitlines())
    return any(line and not line.startswith(("//", "module ")) for line in lines)


def main():
    path = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "target/coverage/lcov.info")
    if not path.is_file():
        code = [source for source in sorted(pathlib.Path("packages").glob("*/src/**/*.sb")) if has_code(source)]
        if code:
            print(f"no coverage report at {path}, though {code[0].as_posix()} has code: run 'sable test --coverage' first")
            return 1
        print("no package has code to cover yet")
        return 0

    packages = {}
    totals = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        record, _, value = line.partition(":")
        if record == "SF":
            source = value.replace("\\", "/")
            if re.search(r"(?:^|/)target/generated/", source):
                totals = {}
                continue
            found = re.search(r"(?:^|/)packages/([^/]+)/", source)
            if not found:
                print(f"{value} is in no package")
                return 1
            totals = packages.setdefault(found.group(1), {})
        elif record in ("LF", "LH", "BRF", "BRH"):
            totals[record] = totals.get(record, 0) + int(value)

    failed = False
    for package, totals in sorted(packages.items()):
        for name, found_record, hit_record, threshold in THRESHOLDS:
            found, hit = totals.get(found_record, 0), totals.get(hit_record, 0)
            if found == 0:
                print(f"{package}: {name}: none to cover")
                continue
            # Whole numbers, so that nothing just below a threshold rounds up to it.
            enough = hit * 100 >= threshold * found
            failed = failed or not enough
            print(
                f"{package}: {name}: {hit * 100 / found:.2f}% ({hit} of {found}), "
                f"{'at least' if enough else 'BELOW'} {threshold}%"
            )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
