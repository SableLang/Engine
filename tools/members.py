#!/usr/bin/env python3
"""Prints the packages a change can reach, as options for 'sable test'.

    python3 -I tools/members.py origin/master
    -p ecs -p engine-pins

Run from the repository root. A package is reached when a file under its
directory changed since the merge base of HEAD and the given commit (commits,
edits and new files), when its own entry in sable.lock changed, or when
anything it depends on is reached: a package of this workspace, or one of
another repository whose pin moved. A shader of any package reaches 'shaders',
whose tests compile them all. workspace.sb and sable-toolchain reach
every package. Prints an empty line when none is reached.

'sable test --affected' alone is not enough here: it takes a change to any
package.sb or to sable.lock for a change to every test of the workspace, so a
new package or dependency would run the tests of all the others (#6).
"""

import pathlib
import subprocess
import sys
import tomllib

EVERY_PACKAGE = {"workspace.sb", "sable-toolchain"}


def git(*arguments):
    return subprocess.run(
        ["git", *arguments], check=True, stdout=subprocess.PIPE, encoding="utf-8"
    ).stdout


def locked(text):
    """The entries of a lock file, by name. A name locked at two versions has two."""
    entries = {}
    for package in tomllib.loads(text).get("package", []):
        entries.setdefault(package["name"], []).append(package)
    return entries


def main():
    if len(sys.argv) != 2:
        print("usage: members.py <base>", file=sys.stderr)
        return 2

    base = git("merge-base", "HEAD", sys.argv[1]).strip()
    # Without renames, so that a file moved between packages changes both.
    changed = git("diff", "--name-only", "--no-renames", "-z", base).split("\0")
    changed += git("ls-files", "--others", "--exclude-standard", "-z").split("\0")

    members = {manifest.parent.name for manifest in pathlib.Path("packages").glob("*/package.sb")}
    now = locked(pathlib.Path("sable.lock").read_text(encoding="utf-8"))
    missing = members - set(now)
    if missing:
        print(f"sable.lock does not have {', '.join(sorted(missing))}: run 'sable check'", file=sys.stderr)
        return 1

    if EVERY_PACKAGE.intersection(changed):
        reached = set(members)
    else:
        parts = [path.split("/") for path in changed]
        reached = {part[1] for part in parts if part[0] == "packages" and len(part) > 2}
        # The tests of 'shaders' compile the shaders of every package.
        if any(part[0] == "packages" and part[2:3] == ["shaders"] and len(part) > 3 for part in parts):
            reached.add("shaders")
        if "sable.lock" in changed:
            # A base without a lock file has none of the entries.
            exists = git("ls-tree", "--name-only", base, "--", "sable.lock").strip()
            before = locked(git("show", f"{base}:sable.lock")) if exists else {}
            reached |= {name for name in now if now[name] != before.get(name)}

        # "<name> <version>", as sable writes a dependency.
        needs = {
            name: {need.split(" ")[0] for entry in entries for need in entry.get("dependencies", [])}
            for name, entries in now.items()
        }
        while True:
            more = {name for name in now if needs[name] & reached} - reached
            if not more:
                break
            reached |= more

    # A package that was removed has nothing left to test, and those of other
    # repositories are tested there.
    print(" ".join(f"-p {name}" for name in sorted(reached & members)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
