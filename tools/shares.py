#!/usr/bin/env python3
"""Divides packages into shares that are about as much work, for several runners.

    python3 -I tools/shares.py 2 -p ecs -p engine -p audio
    ["-p engine", "-p audio -p ecs"]

Run from the repository root. Prints a JSON list of options for 'sable test',
one for each share: as many as asked, or fewer where there is too little work
to divide. How much a package is, its lines of Sable say, tests included.
"""

import json
import pathlib
import sys


# What is worth a runner of its own.
LEAST = 20000


def lines(package):
    files = (path for part in ("src", "tests") for path in pathlib.Path("packages", package, part).glob("**/*.sb"))
    return sum(len(path.read_bytes().splitlines()) for path in files)


def main():
    if len(sys.argv) < 2 or not sys.argv[1].isdigit() or int(sys.argv[1]) < 1 or any(option != "-p" for option in sys.argv[2::2]):
        print("usage: shares.py <count> [-p <package>...]", file=sys.stderr)
        return 2

    sizes = {package: lines(package) for package in sys.argv[3::2]}
    count = min(int(sys.argv[1]), len(sizes), max(1, sum(sizes.values()) // LEAST))
    # The largest first, each to the share with the least so far.
    shares = [(0, index, []) for index in range(count)]
    for size, package in sorted(((size, package) for package, size in sizes.items()), reverse=True):
        total, index, names = min(shares, key=lambda share: share[:2])
        shares[index] = (total + size, index, names + [package])

    print(json.dumps([" ".join(f"-p {name}" for name in sorted(names)) for _, _, names in shares]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
