#!/usr/bin/env python3
"""Fails when a type declared in another type's file is used from elsewhere.

    python3 -I tools/check-type-files.py [ROOT]

AGENTS.md: one public type per file, named after it. A private type that
serves only the type of its file may stay in that file; the moment it is
used elsewhere it gets its own file. This checks the second half: for every
top-level type in a package's src/ that is not the one its file is named
after, it looks for the type's name in every other .sb file of that package,
comments left out, and lists each file that names it. Each package is checked
alone, since two packages may each have a type of one name. Exit status 1 when
there is any, 0 when there is none.

What it cannot see is a use that never names the type: another file passing
`.Class` where a function of the type's file takes the enum, or matching on
a property whose type it is. Those are found by reading.
"""

import pathlib
import re
import sys

DECLARATION = re.compile(
    r"^(?:[a-z]+ )*(?:struct|class|enum|protocol|typealias|union|actor) ([A-Z][A-Za-z0-9_]*)"
)


def code_of(path):
    """The file's text with its line comments blanked out, line by line."""
    lines = []
    for line in path.read_text(encoding="utf-8").splitlines():
        at = line.find("//")
        lines.append(line if at < 0 else line[:at])
    return lines


def check(root, package):
    """Prints each misplaced type of one package, and returns how many."""
    code = {
        path: code_of(path)
        for path in sorted(package.rglob("*.sb"))
        if "target" not in path.relative_to(package).parts
    }

    failures = 0
    for home, lines in code.items():
        if home.relative_to(package).parts[0] != "src":
            continue
        for number, line in enumerate(lines, start=1):
            found = DECLARATION.match(line)
            if not found or found.group(1) == home.stem:
                continue
            name = found.group(1)
            word = re.compile(r"\b" + re.escape(name) + r"\b")
            users = [
                path.relative_to(root).as_posix()
                for path in code
                if path != home and any(word.search(other) for other in code[path])
            ]
            if users:
                failures += 1
                print(
                    f"{home.relative_to(root).as_posix()}:{number}: '{name}' is used from "
                    f"{', '.join(users)}; give it a file of its own, {name}.sb"
                )
    return failures


def main():
    root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".").resolve()
    manifests = sorted(root.glob("packages/*/package.sb"))
    if not manifests:
        print(f"no packages under {root}")
        return 1

    failures = sum(check(root, manifest.parent) for manifest in manifests)
    if failures:
        print(f"{failures} type(s) declared in another type's file are used elsewhere")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
