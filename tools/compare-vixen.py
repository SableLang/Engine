#!/usr/bin/env python3
"""Runs the same work here and in Vixen, and prints time and memory side by side.

    python3 -I tools/compare-vixen.py ~/Projects/Vixen
    python3 -I tools/compare-vixen.py ~/Projects/Vixen ecs stress --markdown

The port is held to 1.2 times what Vixen takes (#47), and what takes more is
marked. Memory is what one run of a benchmark allocates, and for 'stress' the most
the process had. Where Vixen allocates nothing, so as not to wake its collector,
some bytes here are shown and not marked: they are given back at once, and what
that costs is in the time. Names choose among 'ecs', 'animation', 'navigation', 'vfx' and 'stress';
all without. The first four are the benchmarks of both that do the same, by the
table below; 'stress' is the sample of a hundred thousand entities, run in turn,
three times each, with the memory of the whole process.

Vixen is built where it is, so give a clone of it to leave the original as it is.
It needs the .NET SDK, and '/usr/bin/time' for the memory of the sample. A busy
machine makes both slower, but not by the same: run it on a quiet one before
believing a tenth. No CI runs this: Vixen isn't there.
"""

import argparse
import json
import re
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIMIT = 1.2

# What is the same work: the benchmark here, Vixen's, and the arguments of each.
# Left out is what isn't: goals of characters, whose chains Vixen names wrong, and
# agents sent anew in every update, who stand still there.
WORLD = ("ecs", "WorldBench", "Ecs", "WorldBenchmarks")
SAMPLING = ("animation", "AnimationBench", "Animation", "SamplingBenchmarks")
CROWD = ("animation", "AnimationBench", "Animation", "CrowdBenchmarks")
COMPRESSION = ("animation", "AnimationBench", "Animation", "CompressionBenchmarks")
MOVES = ("animation", "AnimationBench", "Animation", "MoveSelectionBenchmarks")
QUERIES = ("navigation", "NavigationBench", "Navigation", "QueryBenchmarks")
QUEUE = ("navigation", "NavigationBench", "Navigation", "PathQueueBenchmarks")
AGENTS = ("navigation", "NavigationBench", "Navigation", "CrowdBenchmarks")
SWEEP = ("vfx", "VfxBench", "Vfx", "SweepBenchmarks")
PAIRS = [
    (WORLD, "iterateQuery", "IterateDelegate", "Count: {}", [1000, 100000]),
    (WORLD, "iterateChunks", "IterateChunksBySpan", "Count: {}", [1000, 100000]),
    (WORLD, "read", "Get", "Count: {}", [1000, 100000]),
    (WORLD, "modify", "Set", "Count: {}", [1000, 100000]),
    (WORLD, "create", "Create", "Count: {}", [1000, 100000]),
    (WORLD, "addThenRemove", "AddThenRemove", "Count: {}", [1000, 100000]),
    (SAMPLING, "sampleOnwards", "Sequential", "Keys: {}", [30, 900]),
    (SAMPLING, "sampleAnywhere", "Random", "Keys: {}", [30, 900]),
    (CROWD, "crowdOnOneThread", "Inline", "Characters: {}", [16, 1024]),
    (CROWD, "crowdOnAll", "Scheduled", "Characters: {}", [16, 1024]),
    (COMPRESSION, "reduce", "Default", "Seconds: {}", [1, 10]),
    (MOVES, "chooseOfAll", "Choose", "Moves: {}, Required: False", [50, 500]),
    (MOVES, "chooseOfAFifth", "Choose", "Moves: {}, Required: True", [50, 500]),
    (QUERIES, "nearest", "FindNearestPoly", "Size: {}", [40, 80]),
    (QUERIES, "path", "FindPath", "Size: {}", [40, 80]),
    (QUERIES, "pathAndCorners", "FindStraightPath", "Size: {}", [40, 80]),
    (QUERIES, "raycast", "Raycast", "Size: {}", [40, 80]),
    (QUEUE, "paths32", "Batch", "ParallelSearches: {}, UseJobs: False", [2, 8]),
    (QUEUE, "paths32OnThreads", "Batch", "ParallelSearches: {}, UseJobs: True", [2, 8]),
    (AGENTS, "walk", "Update", "Agents: {}, Avoidance: True, PathBudget: 256, ResolvedTarget: False", [16, 256]),
    (AGENTS, "walkWithoutAvoidance", "Update", "Agents: {}, Avoidance: False, PathBudget: 256, ResolvedTarget: False", [16, 256]),
    (SWEEP, "cheapStep", "CheapSerial", "Count: {}", [256, 65536]),
    (SWEEP, "heavyStep", "HeavySerial", "Count: {}", [256, 65536]),
    (SWEEP, "heavyStepOnAllThreads", "HeavyParallel", "Count: {}", [4096, 65536]),
]
SETS = ["ecs", "animation", "navigation", "vfx", "stress"]


def run(command, folder):
    done = subprocess.run([str(part) for part in command], cwd=folder, stdin=subprocess.DEVNULL, capture_output=True, text=True)
    if done.returncode != 0:
        sys.exit(f"failed: {' '.join(str(part) for part in command)}\n{(done.stdout + done.stderr)[-4000:]}")
    return done.stdout + done.stderr


def build(vixen, project):
    run(["dotnet", "build", "-c", "Release", project], vixen)
    name = Path(project).name
    # A sample's program has a shorter name than its folder.
    name = name.partition("-")[2] or name
    found = sorted((vixen / project / "bin" / "Release").glob(f"net*/{name}.dll"))
    if not found:
        sys.exit(f"failed: {project} was built, and there is no {name}.dll")
    return found[-1]


def theirs(vixen, wanted, pairs):
    """Nanoseconds and bytes allocated of each of Vixen's benchmarks, by its full name."""
    area = pairs[0][0][2]
    program = build(vixen, f"Benchmarks/Vixen.Benchmarks.{area}")
    with tempfile.TemporaryDirectory() as folder:
        run(["dotnet", program, "--job", "short", "-i", "--exporters", "briefjson", "--artifacts", folder, "--filter", *sorted(wanted)], vixen)
        found = {}
        for path in Path(folder, "results").glob("*-brief.json"):
            for entry in json.loads(path.read_text(encoding="utf-8-sig"))["Benchmarks"]:
                if entry.get("Statistics"):
                    found[entry["FullName"]] = (entry["Statistics"]["Median"], (entry.get("Memory") or {}).get("BytesAllocatedPerOperation"))
        return found


def ours(package, names):
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder, "bench.json")
        run(["sable", "bench", "-p", package, "--exact", "--json", out, *names], ROOT)
        return {entry["name"]: (entry["median"], entry["allocatedBytes"]) for entry in json.loads(out.read_text())["benchmarks"]}


def benchmarks(vixen, package):
    pairs = [pair for pair in PAIRS if pair[0][0] == package]
    names = []
    for (_, module, area, kind), here, there, arguments, values in pairs:
        for value in values:
            full = f"Vixen.Benchmarks.{area}.{kind}.{there}({arguments.format(value)})"
            names.append((f"{module}.{here}({value})", full))
    there = theirs(vixen, {full for _, full in names}, pairs)
    here = ours(package, [name for name, _ in names])
    for name, full in names:
        if name not in here or full not in there:
            sys.exit(f"failed: nothing was measured of {name if name not in here else full}")
        yield name, there[full], here[name]


def stress(vixen):
    program = build(vixen, "Samples/04-EcsStressTest")
    run(["sable", "build", "--release", "-p", "sample-stress"], ROOT)
    size = ["--frames", "600"]
    commands = [["dotnet", program, "--report-every", "0", *size], [ROOT / "target/release/sample-stress", *size]]
    runs = ([], [])
    for _ in range(3):
        for command, results in zip(commands, runs):
            said = run(["/usr/bin/time", "-l" if sys.platform == "darwin" else "-v", *command], ROOT)
            peak = re.search(r"(\d+)\s+maximum resident set size", said)
            peak = int(peak[1]) if peak else int(re.search(r"Maximum resident set size \(kbytes\): (\d+)", said)[1]) * 1024
            each = float(re.search(r"\((\S+) ns each\)", said)[1].replace(",", ""))
            mean = float(re.search(r"mean (\S+) us", said)[1].replace(",", "")) * 1000
            results.append((each, mean, peak))
    there, here = (tuple(statistics.median(column) for column in zip(*results)) for results in runs)
    yield "stress: an entity made", (there[0], None), (here[0], None)
    yield "stress: a frame of 100,000", (there[1], there[2]), (here[1], here[2])


def scaled(value, steps):
    for size, unit in steps:
        if value >= size or size == steps[-1][0]:
            return f"{value / size:.3g} {unit}"


def time(value):
    return scaled(value, [(1e6, "ms"), (1e3, "µs"), (1, "ns")])


def memory(value):
    return "" if value is None else scaled(value, [(2**20, "MB"), (2**10, "KB"), (1, "B")])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("vixen", type=lambda text: Path(text).expanduser().resolve(), help="the folder of Vixen's repository")
    parser.add_argument("sets", nargs="*", metavar="set", help=f"of {', '.join(SETS)}")
    parser.add_argument("--markdown", action="store_true", help="a table for an issue")
    options = parser.parse_args()
    unknown = set(options.sets) - set(SETS)
    if unknown:
        parser.error(f"no set '{unknown.pop()}': there are {', '.join(SETS)}")
    if options.markdown:
        print("| | Vixen | here | time | Vixen's memory | here |\n|---|---|---|---|---|---|")
    slow = 0
    for name in options.sets or SETS:
        for title, there, here in stress(options.vixen) if name == "stress" else benchmarks(options.vixen, name):
            ratio = here[0] / there[0]
            fat = bool(there[1]) and here[1] > there[1] * LIMIT
            over = ratio > LIMIT or fat
            slow += over
            cells = [title, time(there[0]), time(here[0]), f"{ratio:.2f}x", memory(there[1]), memory(here[1])]
            if options.markdown:
                print("| " + " | ".join(f"**{cell}**" if over and cell else cell for cell in cells) + " |", flush=True)
            else:
                print("{:<46}{:>10}{:>10}{:>8}{:>10}{:>10}".format(*cells) + ("  over" if over else ""), flush=True)
    print(f"\n{slow} over {LIMIT} times Vixen's")


if __name__ == "__main__":
    main()
