#!/usr/bin/env python3
"""Builds and tests the renderer without any optional package, and each optional package without the others.

    python3 -I tools/check-alone.py [<name>...]
    python3 -I tools/check-alone.py --list [-p <package>]...

Run from the repository root. Each run is a workspace of its own under
target/alone, with copies of the packages it is about and of what those declare
that they need, and nothing else. So what reaches for a package that is not
declared, or for a file of one, fails there, which 'sable tree' does not see.

core      every package of the kinds "core" and "testing": the renderer with
          no optional package. A sample is in no run: it is there to join them.
server    every package that may not name a GPU type, together.
<name>    a feature or a bridge, with what it needs. There is one for each in
          layout.toml that has a package, so a new one is run without being
          named here.

A package's tests may use another feature that the package does not need, as a
dev-dependency. That one is left out as well, and so are the test files that
import it, by themselves or through a helper; they run in the whole workspace.
It fails when none is left. Tests tagged "nightly" are left out.

--list prints the runs as JSON, for a matrix of CI, and needs no toolchain.
With packages, as tools/members.py names those a change reaches, only the runs
about one of them.

Exit status 1 when anything failed, 0 otherwise.
"""

import json
import pathlib
import re
import shutil
import subprocess
import sys
import time
import tomllib

ROOT = pathlib.Path("target/alone")
MODULE = re.compile(r"^module\s+([\w.]+)", re.MULTILINE)
IMPORT = re.compile(r"^[ \t]*(?:@?\w+[ \t]+)*import[ \t]+([\w.]+)", re.MULTILINE)
OPTIONAL = {"feature", "bridge"}


class Packages:
    """The packages of the workspace, as 'sable tree --json' resolves them."""

    def __init__(self, layout, members):
        self.layout = layout
        self.members = {member["name"]: member for member in members}
        self.owners = {module["name"]: name for name, member in self.members.items() for module in member["modules"]}

    def needs(self, name, dev=False):
        """What a package of this workspace declares of it."""
        found = [need["name"] for need in self.members[name]["dependencies"] if (need["kind"] == "dev") == dev]
        return [need for need in found if need in self.members]

    def reached(self, names):
        """These packages and all that they need, without what only tests need."""
        found, ahead = set(), list(names)
        while ahead:
            name = ahead.pop()
            if name not in found:
                found.add(name)
                ahead += self.needs(name)
        return found

    def is_optional(self, name):
        return self.layout[name]["kind"] in OPTIONAL


def runs_of(layout, names):
    """What there is to run: by name, the packages it is about."""
    runs = {"core": [name for name in names if layout[name]["kind"] not in {*OPTIONAL, "sample"}]}
    runs["server"] = [name for name in names if layout[name]["kind"] not in ("testing", "sample") and not layout[name].get("gpu")]
    runs.update({name: [name] for name in names if layout[name]["kind"] in OPTIONAL})
    return runs


def without(packages, name, kept):
    """The test files of a package that need a package which is not kept."""
    files = {}
    for path in sorted(pathlib.Path("packages", name, "tests").rglob("*.sb")):
        text = path.read_text(encoding="utf-8")
        module = MODULE.search(text)
        files[path] = (module[1] if module else path.stem, set(IMPORT.findall(text)))
    missing = {module for module, owner in packages.owners.items() if owner not in kept}
    dropped = set()
    while True:
        more = {path for path, (_, imports) in files.items() if path not in dropped and imports & missing}
        if not more:
            return dropped, len(files)
        dropped |= more
        missing |= {files[path][0] for path in more}


def lay_out(packages, about):
    """Makes the workspace of a run, and says what is wrong with it."""
    if ROOT.joinpath("packages").exists():
        shutil.rmtree(ROOT / "packages")
    ROOT.mkdir(parents=True, exist_ok=True)
    for name in ("workspace.sb", "sable-toolchain", "sable.lock"):
        shutil.copy(name, ROOT / name)

    own = packages.reached(about)
    # Of what only tests need, what is optional itself or needs something that is stays out.
    dev = {need for name in about for need in packages.needs(name, dev=True)}
    kept = own | {
        name for need in dev for name in packages.reached([need])
        if all(one in own or not packages.is_optional(one) for one in packages.reached([need]))
    }
    problems = []
    for name in sorted(kept):
        source, to = pathlib.Path("packages", name), ROOT / "packages" / name
        shutil.copytree(source, to, ignore=shutil.ignore_patterns("benches", "target"))
        # What isn't about this run is there to be built, not tested.
        if name not in about and to.joinpath("tests").exists():
            shutil.rmtree(to / "tests")
        manifest = to / "package.sb"
        lines = manifest.read_text(encoding="utf-8").splitlines(keepends=True)
        gone = [need for need in packages.needs(name, dev=True) if need not in kept]
        manifest.write_text(
            "".join(line for line in lines if not any(f'.path("{need}"' in line for need in gone)), encoding="utf-8"
        )
        if name in about:
            dropped, count = without(packages, name, kept)
            for path in dropped:
                ROOT.joinpath(path).unlink()
            if dropped:
                print(f"  {name}: {len(dropped)} of {count} test files need {', '.join(gone)}, and are left out")
            if count and len(dropped) == count:
                problems.append(f"{name}: has no test that runs without {', '.join(gone)}")
    print(f"  {len(kept)} package(s): {' '.join(sorted(kept))}", flush=True)
    return problems


def run(packages, name, about):
    print(f"## {name}", flush=True)
    start = time.monotonic()
    problems = lay_out(packages, about)
    if not problems:
        options = [option for one in about for option in ("-p", one)]
        for command in (["build", *options], ["test", *options, "--filter", "!tag:nightly"]):
            if subprocess.run(["sable", *command], cwd=ROOT, stdin=subprocess.DEVNULL).returncode != 0:
                problems.append(f"{name}: 'sable {command[0]}' failed with only what it declares")
                break
    for problem in problems:
        print(problem)
    print(f"  {time.monotonic() - start:.0f} s", flush=True)
    return problems


def main():
    layout = tomllib.loads(pathlib.Path("layout.toml").read_text(encoding="utf-8"))
    names = sorted(manifest.parent.name for manifest in pathlib.Path("packages").glob("*/package.sb"))
    unknown = [name for name in names if name not in layout]
    if unknown:
        print(f"not in layout.toml: {', '.join(unknown)}", file=sys.stderr)
        return 1
    runs = runs_of(layout, names)

    asked = sys.argv[1:]
    if asked[:1] == ["--list"]:
        reached = {name for name in asked[1:] if name != "-p"}
        print(json.dumps([name for name, about in runs.items() if not reached or reached.intersection(about)]))
        return 0
    wrong = [name for name in asked if name not in runs]
    if wrong:
        print(f"no such run: {', '.join(wrong)}; there are {', '.join(runs)}", file=sys.stderr)
        return 1

    tree = subprocess.run(["sable", "tree", "--json", "--locked"], stdout=subprocess.PIPE, encoding="utf-8")
    if tree.returncode != 0:
        return tree.returncode
    packages = Packages(layout, json.loads(tree.stdout)["members"])
    problems = [problem for name in asked or runs for problem in run(packages, name, runs[name])]
    print()
    for problem in problems:
        print(problem)
    if problems:
        return 1
    print(f"{len(asked or runs)} run(s) build and pass with only what they declare")
    return 0


if __name__ == "__main__":
    sys.exit(main())
