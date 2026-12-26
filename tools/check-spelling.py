#!/usr/bin/env python3
"""Finds British spellings in the files git has, their names included.

Names, messages, comments and text are in US spelling (AGENTS.md). The words
are in tools/spelling.txt, and what keeps its spelling, a vendored folder or a
name from outside, in tools/spelling-exceptions.txt. Prints each place with
what to write, and fails where there is one:

    python3 -I tools/check-spelling.py [--fix] [file ...]

With --fix it writes them itself. Read the difference then: a name of somebody
else's may be among them, and a rename may meet a name that is there already.
"""

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORDS = "tools/spelling.txt"
EXCEPTIONS = "tools/spelling-exceptions.txt"


def lines(path):
    """The lines of a list that say something."""
    for number, line in enumerate((ROOT / path).read_text(encoding="utf-8").splitlines(), 1):
        if line.strip() and not line.lstrip().startswith("#"):
            yield number, line


def read_words():
    words = []
    for number, line in lines(WORDS):
        british, found, us = line.partition(" = ")
        if not found:
            sys.exit(f"{WORDS}:{number}: no ' = '")
        # Small letters are small ones even where the case is let go.
        words.append((british.replace("[a-z]", "(?-i:[a-z])"), us))
    return [(re.compile(british, re.I), us) for british, us in words], re.compile("|".join(f"(?:{b})" for b, _ in words), re.I)


def read_exceptions():
    """The folders left out, and the names that stay with where they do."""
    folders, names = [], []
    for _, line in lines(EXCEPTIONS):
        name, _, where = line.partition(" #")[0].strip().partition(" @ ")
        if name.endswith("/"):
            folders.append(name)
        else:
            names.append((name, where.strip()))
    return tuple(folders), names


def in_case_of(found, text):
    """`text` in the case `found` has, or none where that is two words of a
    name (`signalLed`)."""
    for case in (str.lower, str.upper, lambda word: word[:1].upper() + word[1:].lower()):
        if found == case(found):
            return case(text)
    return None


class Speller:
    def __init__(self):
        self.words, self.any = read_words()
        self.folders, self.names = read_exceptions()

    def kept(self, file):
        """What stays in this file, longest first."""
        here = sorted((n for n, where in self.names if file.startswith(where)), key=len, reverse=True)
        if not here:
            return None
        # Whole names only.
        return re.compile("|".join(
            (r"(?<![A-Za-z0-9_])" if n[0].isalnum() else "") + re.escape(n) + (r"(?![A-Za-z0-9_])" if n[-1].isalnum() else "")
            for n in here))

    def spell(self, text, kept):
        """The text in US spelling, and each (British, US) in it."""
        if not self.any.search(text):
            return text, []

        found, parts, at = [], [], 0

        def write(part):
            for british, us in self.words:
                def replace(match):
                    said = re.sub(r"\$(\d)", lambda group: match.group(int(group.group(1))) or "", us)
                    written = in_case_of(match.group(), said)
                    if written is None:
                        return match.group()
                    found.append((match.group(), written))
                    return written
                part = british.sub(replace, part)
            return part

        for name in kept.finditer(text) if kept else ():
            parts += [write(text[at:name.start()]), name.group()]
            at = name.end()
        parts.append(write(text[at:]))
        return "".join(parts), found


def main():
    arguments = sys.argv[1:]
    fix = "--fix" in arguments
    files = [a for a in arguments if a != "--fix"]
    if not files:
        files = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, check=True, capture_output=True).stdout.decode().split("\0")

    speller = Speller()
    count = 0
    for file in files:
        path = ROOT / file
        if not file or file in (WORDS, EXCEPTIONS) or file.startswith(speller.folders) or not path.is_file():
            continue
        content = path.read_bytes()
        if b"\0" in content:
            continue
        try:
            text = content.decode()
        except UnicodeDecodeError:
            continue

        kept = speller.kept(file)
        renamed, found = speller.spell(file, kept)
        count += len(found)
        if not fix:
            for british, us in found:
                print(f"{file}: '{british}' is '{us}'")

        written, changed = [], False
        for number, line in enumerate(text.split("\n"), 1):
            # A line of base64 has any letters in it.
            if re.search(r"[A-Za-z0-9+/]{90}", line):
                written.append(line)
                continue
            line, found = speller.spell(line, kept)
            written.append(line)
            changed = changed or bool(found)
            count += len(found)
            if not fix:
                for british, us in found:
                    print(f"{file}:{number}: '{british}' is '{us}'")

        if fix and changed:
            path.write_bytes("\n".join(written).encode())
        if fix and renamed != file:
            (ROOT / renamed).parent.mkdir(parents=True, exist_ok=True)
            subprocess.run(["git", "mv", file, renamed], cwd=ROOT, check=True)

    if fix:
        print(f"{count} fixed")
        return 0
    if count:
        print(f"{count} British spellings: 'python3 -I tools/check-spelling.py --fix' writes the US ones")
    return 1 if count else 0


if __name__ == "__main__":
    sys.exit(main())
