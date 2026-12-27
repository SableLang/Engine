# Working on Engine: notes for coding agents

Engine is the engine of Vixen (`~/Projects/Vixen`), ported from C# to Sable:
the ECS, the runtime, assets, and a renderer whose features are optional.
[README.md](README.md) has the packages and their state;
[CONTRIBUTING.md](CONTRIBUTING.md) has the layout and the commands; this file
is what to hold to while changing things. The plan is
[#1](https://github.com/SableLang/Engine/issues/1).

## Ground rules

- **A feature is a package, and optional.** The renderer names none of them;
  each registers with it. No package depends on an optional feature unless it
  is a bridge between two or a feature built on it. The list and the
  direction of every dependency are in [layout.toml](layout.toml), as
  [#2](https://github.com/SableLang/Engine/issues/2) decided them, and
  `python3 -I tools/check-layout.py`, run by CI, holds the packages to it.
  `python3 -I tools/check-alone.py <name>` builds and tests one with only what
  it declares, and `core` without any: no core test may need a feature.
  Changing the layout is a decision: say why in the commit, and do not widen
  it only to make the check pass.
- **Simulation and drawing are separate packages.** `terrain` names no GPU
  type and `terrain-renderer` draws it, so a server builds no GPU code. Only
  a package with `gpu = true` in the layout imports `Platform.Graphics`.
- **A shader lives in the package that binds it,** in `packages/<name>/shaders/`,
  and imports only from packages its own may depend on. Where a core shader
  needs a feature's, it has a `compose` slot: the protocol and its `No…`
  filler are in the core package, the implementation in the feature's. Raven's
  `Library/` is a frozen copy, test data for the compiler: change shaders here.
- **A file has a virtual path.** Only `content` and `app` name a native one
  (`files = true` in the layout); everything else reads through
  `VirtualFileSystem`.
- **A bridge is a package of its own,** named after what it joins
  (`audio-physics`). Neither side knows of it.
- **`ecs` depends on nothing but the toolchain.** Networking needs it and
  nothing else from here.
- **Animation produces poses only.** It never references the renderer.
- **Not here:** windows, devices, the graphics interface, the render graph
  and backends (Platform); bakes (Geometry); the shader compiler (Raven); the
  editor, importers and tools (Vixen). A dependency points from here at the
  first three, and from Vixen at here, never the other way.
- **Another repository is a `.git` dependency at a full commit,** the same in
  every manifest that names it, with `sable.lock` committed. CONTRIBUTING.md,
  "Moving a pin", says how.
- **A gap in Sable is fixed in Sable,** and one in a sibling repository
  there. Where the fix is too big for the change at hand, a workaround may
  stay only with an issue here that shows the gap, links the upstream issue,
  and names every place the workaround is used (file, line, what to undo), so
  it can be taken out when the gap closes. Label it `blocked: sable` where
  the gap is Sable's.
- **Breaking changes are fine:** there are no users. No deprecation shims.
- **One spelling for each thing.** Before adding API, look for what exists
  (here, in the four repositories, and in Sable's library); extend it rather
  than add a rival.
- **US spelling, in code and in text:** names, messages, comments, shaders,
  files. `python3 -I tools/check-spelling.py`, run by CI, fails on another,
  and `--fix` writes it. What keeps its own, as vendored code does, is listed
  in `tools/spelling-exceptions.txt`, and nowhere else.
- **One public type per file, named after it.** A private type that exists
  only to serve the public one in the same file may stay with it; the moment
  it is used elsewhere it gets its own file.
  `python3 -I tools/check-type-files.py`, run by CI, fails when one is named
  from another file.
- **Each module has an index file,** `src/lib.sb` for a package's root module
  and `src/<Module>/<Module>.sb` for another, holding the module's own
  comment — what belongs in it, what it was ported from, what it is waiting
  on — and declaring nothing at all.
- **Every module is listed in its package's `package.sb`** with its tier,
  `.core` or `.extension`. A core module never imports an extension one
  (S3239).

## Building and testing

```bash
sable fmt --check
python3 -I tools/check.py
python3 -I tools/check-layout.py
python3 -I tools/check-spelling.py
sable test --affected origin/master
sable test --doc --affected origin/master
```

- Run from the repository root: each command covers every package, and tests
  find their data from there. `-p <package>` names one.
- **Run only the tests your change reaches, never the whole suite.**
  `--affected origin/master` selects the test modules of the units your
  branch changed (commits, staged and unstaged edits, new files) and of every
  unit depending on them; `--list` says which and why. While developing, a
  filter (`sable test -p <package> <TestClass>`) is enough.
- A change to any `package.sb` or to `sable.lock` makes `--affected` select
  every test of every package. Add
  `$(python3 -I tools/members.py origin/master)` to keep to the packages
  reached, as a pull request's CI does. A change to `workspace.sb` or
  `sable-toolchain` does reach every package.
- A changed file `--affected` lists as unmapped (a data file, a scene)
  reaches no test: declare it in the manifest's `tests:` `TestSelection`. CI
  fails on one under a package's `tests/`.
- The toolchain is pinned in `sable-toolchain`, and CI's action by its tag in
  both files of `.github/workflows/`. Raising them is a change of its own,
  with the reason in the commit message.

## Tests

- `expect`, `require`, `expectThrows`, cases with `@test(arguments:)`,
  fixtures, `forAll`. One test file per type, named `<Type>Tests.sb`, its
  module `<Type>Tests`, in the folder of the package's `tests/` that mirrors
  the type's folder of `src/`.
- **No test may depend on the clock, the network or scheduling.** What draws
  is tested on Platform's `graphics-null`, and what has a window on
  `platform-headless`.
- **A pull request's CI has 15 minutes on the slowest runner.** A slow test
  is `@test(tags: ["nightly"])`; a property test is tagged `property`, and
  runs with ten times the cases at night. Golden images and tests on a GPU
  run only at night (#45); a feature that draws has at least one, and
  CONTRIBUTING.md, "Golden images", says how.
- **What a runner may lack is a `skip(if:)` with the reason**, not a silent
  pass.
- Each type has tests, doc comments with ```sable examples, and each package
  has coverage of at least 85% of lines and 70% of branches.

## Porting from Vixen

- Read the C# before writing the Sable, and its tests: they say what the
  behavior is meant to be. Issues count lines and tests at Vixen's 47a508b.
- Keep the names where they still fit, so a file can be read beside its
  original. Drop the `Vixen.` prefix: `Vixen.Ecs` is `Ecs`. An interface
  loses its `I`.
- What Vixen's Roslyn generators and reflection become is
  [#4](https://github.com/SableLang/Engine/issues/4)'s to decide.
- Speed and memory are held to 1.2x of Vixen's
  ([#47](https://github.com/SableLang/Engine/issues/47)).

## Language habits

- `_ = expr` discards a value; `let _ = expr` is a lint warning.
- An `if let`/`while let` binding ends with the statement or the loop turn.
- A computed property is `var x: T => expr`, or `var x: T { get { ... } }`.

## Commits and issues

- No `Co-Authored-By` lines in commit messages.
- `Fixes #N` only when every "Done when" item of the issue is truly met;
  otherwise `Part of #N`.
- A report or issue says what was not run or not verified, plainly.
