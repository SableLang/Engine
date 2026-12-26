#!/usr/bin/env python3
"""Fails when the packages do not keep to layout.toml, the decision of #2.

    python3 -I tools/check-layout.py

Run from the repository root. Two things are checked.

The layout itself: a core package needs core ones only; a feature names the
features it is built on as such; only a bridge joins packages; nothing needs a
bridge or the host; a package that may not name a GPU type needs none that
may; and nothing needs itself, however far round.

The packages, as 'sable tree --json --locked' resolves them: each is in the
layout, and depends on nothing the layout does not allow it. A package that
may not name a GPU type does not import Platform.Graphics or a module of it
under src/, and one that may not name a native file names none of the types of
Sable.IO that are one. Sable.IO itself may be imported: a VirtualFileSystem is
its FileSystem, and fails with its IoError. Dev-dependencies are left out, and so are packages of the kinds
"testing" and "sample".

The shaders, packages/<name>/shaders/**/*.rvn, also of a package that has no
package.sb yet: each is in the Raven package named after its own (PostEffects
for post-effects, and Renderer.Material for a subfolder), and imports only
from those of packages its own may depend on.

Exit status 1 when anything is wrong, 0 otherwise.
"""

import json
import pathlib
import re
import subprocess
import sys
import tomllib

KINDS = {"core", "feature", "bridge", "host", "testing", "sample"}
KEYS = {"kind", "issues", "needs", "features", "joins", "uses", "gpu", "files"}
GPU_IMPORT = re.compile(r"^\s*(?:[a-z]+\s+)*import\s+Platform\.Graphics\b")
# What takes or gives a path of the disk. File, Directory and the like are
# common words, so they count only where a member of theirs is used, and not
# where they are a member (ContentError.File) themselves.
NATIVE_FILE = re.compile(
    r"\b(?:FilePath|DiskFileSystem|FolderFileSystem|MappedFile|FileHandle|AsyncFileHandle|FileWatcher|FileLogSink"
    r"|KnownFolder|DirectoryWalk|DriveInfo|TempDirectory|TempFile)\b"
    r"|(?<![.\w])(?:File|Directory|Temp|Glob)\s*\."
)
RAVEN_PACKAGE = re.compile(r"^package\s+([\w.]+)", re.MULTILINE)
RAVEN_IMPORT = re.compile(r"^import\s+([\w.]+)", re.MULTILINE)
# A string first, so that '//' within one starts no comment.
STRING_OR_COMMENT = re.compile(r'"(?:\\.|[^"\\])*"|//.*')


def allowed(entry):
    """The packages of this workspace an entry may depend on."""
    return [*entry.get("needs", []), *entry.get("features", []), *entry.get("joins", [])]


def check_layout(layout):
    """What is wrong with the layout, whatever packages there are."""
    problems = []
    for name, entry in layout.items():
        kind = entry.get("kind")
        if kind not in KINDS:
            problems.append(f"{name}: '{kind}' is no kind of package")
        for key in sorted(set(entry) - KEYS):
            problems.append(f"{name}: '{key}' is no key of an entry")
        for need in allowed(entry):
            if need not in layout:
                problems.append(f"{name}: names '{need}', which is not in the layout")
    if problems:
        return problems

    for name, entry in layout.items():
        kind = entry["kind"]
        for need in entry.get("needs", []):
            if layout[need]["kind"] != "core":
                problems.append(f"{name}: needs '{need}', which is a {layout[need]['kind']} and not core")
        for need in entry.get("features", []):
            if layout[need]["kind"] != "feature":
                problems.append(f"{name}: names '{need}' as a feature, which is a {layout[need]['kind']}")
        if entry.get("features") and kind != "feature":
            problems.append(f"{name}: is a {kind}, and only a feature is built on features")
        if (kind == "bridge") != (len(entry.get("joins", [])) >= 2):
            problems.append(f"{name}: a bridge, and nothing else, joins two packages or more")
        for need in entry.get("joins", []):
            if layout[need]["kind"] not in ("core", "feature"):
                problems.append(f"{name}: joins '{need}', which is a {layout[need]['kind']}")
        for need in allowed(entry):
            if layout[need].get("gpu") and not entry.get("gpu"):
                problems.append(f"{name}: may not name a GPU type, and needs '{need}', which may")

        reached = set()
        ahead = allowed(entry)
        while ahead:
            need = ahead.pop()
            if need not in reached:
                reached.add(need)
                ahead += allowed(layout[need])
        if name in reached:
            problems.append(f"{name}: needs itself, through what it needs")
    return problems


def check_packages(layout, members):
    """What the packages there are do that the layout does not allow."""
    problems = []
    for member in members:
        name = member["name"]
        entry = layout.get(name)
        if entry is None:
            problems.append(f"{name}: is not in layout.toml: #2 decides what is a package")
            continue
        if entry["kind"] in ("testing", "sample"):
            continue

        may = {*allowed(entry), *entry.get("uses", [])}
        for dependency in member["dependencies"]:
            if dependency["kind"] != "dev" and dependency["name"] not in may:
                problems.append(f"{name}: depends on '{dependency['name']}', which layout.toml does not allow it")

        directory = pathlib.Path(member["directory"])
        for source in sorted(directory.glob("src/**/*.sb")):
            where = source.relative_to(directory).as_posix()
            for number, line in enumerate(source.read_text(encoding="utf-8").splitlines(), start=1):
                if not entry.get("gpu") and GPU_IMPORT.match(line):
                    problems.append(f"{name}: may not name a GPU type, and {where}:{number} imports Platform.Graphics")
                native = NATIVE_FILE.search(STRING_OR_COMMENT.sub('""', line))
                if native and not entry.get("files"):
                    named = native[0].rstrip(". ")
                    problems.append(f"{name}: may not name a native file, and {where}:{number} names {named}")
    return problems


def raven_name(name):
    """What a package's Raven package is called: 'PostEffects' for 'post-effects'."""
    return "".join(word.capitalize() for word in name.split("-"))


def check_shaders(layout, packages):
    """How many shaders there are under a directory of packages, and what they do that the layout does not allow."""
    problems = []
    owners = {raven_name(name): name for name in layout}
    shaders = sorted(packages.glob("*/shaders/**/*.rvn"))
    for shader in shaders:
        name = shader.relative_to(packages).parts[0]
        where = shader.relative_to(packages / name).as_posix()
        entry = layout.get(name)
        if entry is None:
            problems.append(f"{name}: has {where}, and is not in layout.toml: #2 decides what is a package")
            continue
        if not entry.get("gpu"):
            problems.append(f"{name}: may not name a GPU type, and has {where}")

        text = shader.read_text(encoding="utf-8")
        folders = shader.relative_to(packages / name / "shaders").parts[:-1]
        expected = ".".join([raven_name(name), *folders])
        declared = RAVEN_PACKAGE.search(text)
        if declared is None or declared[1] != expected:
            problems.append(f"{name}: {where} is in '{declared[1] if declared else ''}', and belongs in '{expected}'")
        for match in RAVEN_IMPORT.finditer(text):
            owner = owners.get(match[1].split(".")[0])
            if owner is None:
                problems.append(f"{name}: {where} imports '{match[1]}', which is no package's")
            elif owner != name and owner not in allowed(entry):
                problems.append(f"{name}: {where} imports '{match[1]}', and layout.toml does not allow it '{owner}'")
    return len(shaders), problems


def main():
    layout = tomllib.loads(pathlib.Path("layout.toml").read_text(encoding="utf-8"))
    problems = check_layout(layout)
    if not problems:
        tree = subprocess.run(
            ["sable", "tree", "--json", "--locked"], stdout=subprocess.PIPE, encoding="utf-8"
        )
        # It has said why: a sable.lock that does not match the manifests, say.
        if tree.returncode != 0:
            return tree.returncode
        members = json.loads(tree.stdout)["members"]
        problems = check_packages(layout, members)
        shaders, more = check_shaders(layout, pathlib.Path("packages"))
        problems += more

    for problem in problems:
        print(problem)
    if problems:
        return 1
    print(f"{len(members)} package(s) and {shaders} shader(s) keep to the layout, which has {len(layout)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
