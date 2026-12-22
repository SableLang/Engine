#!/usr/bin/env python3
"""Type-checks and lints the workspace, and fails on any warning of its own.

    python3 -I tools/check.py [OPTIONS OF 'sable check']

Run from the repository root. 'sable check --deny-warnings' also fails on the
warnings of the packages this one depends on, and Raven has six (S3460) it
has recorded in its PORTING.md, so every package that uses Raven would fail.
This runs 'sable check', prints what it reports, and leaves out only the
warnings in a dependency's files, saying how many there were. Once Raven has
none, 'sable check --deny-warnings' does this script's job.
"""

import json
import re
import subprocess
import sys

# How sable names a dependency's file: "raven-0.1.0/src/...".
DEPENDENCY = re.compile(r"^[^/]+-\d+\.\d+\.\d+[^/]*/")


def main():
    process = subprocess.Popen(
        ["sable", "check", "--message-format", "json", *sys.argv[1:]],
        stdout=subprocess.PIPE,
        encoding="utf-8",
    )
    own = 0
    others = 0
    for line in process.stdout:
        try:
            message = json.loads(line)
        except ValueError:
            print(line, end="", flush=True)
            continue
        if message.get("type") == "message":
            print(message["text"], flush=True)
        elif message.get("type") == "diagnostic":
            file = (message.get("file") or "").replace("\\", "/")
            if message["severity"] == "warning" and DEPENDENCY.match(file):
                others += 1
                continue
            own += message["severity"] == "warning"
            print(message["rendered"] + "\n", flush=True)

    status = process.wait()
    if others:
        print(f"{others} warning(s) in dependencies' files left out")
    if own:
        print(f"{own} warning(s) in this workspace: none is allowed")
    return status or (1 if own else 0)


if __name__ == "__main__":
    sys.exit(main())
