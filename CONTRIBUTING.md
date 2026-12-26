# Contributing to Engine

## The layout

| Where | What |
|---|---|
| `workspace.sb` | the workspace: every directory under `packages/` is a member |
| `layout.toml` | the packages there may be, and which way they depend |
| `sable-toolchain` | the toolchain version this repository is built with |
| `sable.lock` | the commit of every other repository used, written by `sable` and committed |
| `packages/<package>/package.sb` | a package's manifest: its modules, their tiers and its dependencies |
| `packages/<package>/src/lib.sb` | the package's root module index: its comment, and no declarations |
| `packages/<package>/src/<Type>.sb` | one file per type of the root module, named after it |
| `packages/<package>/src/<Module>/<Module>.sb` | another module's index |
| `packages/<package>/src/<Module>/<Type>.sb` | one file per type of that module |
| `packages/<package>/tests/<Type>Tests.sb` | one per type, its module `<Type>Tests`, in the folder mirroring the type's under `src/` |
| `packages/<package>/shaders/<Shader>.rvn` | its shaders, in the Raven package named after it (`PostEffects` for `post-effects`); a subfolder is a Raven package of its own (`Renderer.Material`) |
| `packages/physics/native/` | Jolt Physics, unchanged, and the C functions over it. Its `README.md` says how to take a newer one |
| `packages/<package>/benches/<name>/<name>.sb` | a benchmark, run by `sable bench -p <package> --counters` |
| `tools/check.py` | `sable check`, failing on any warning in this repository's files |
| `tools/check-layout.py` | fails on a package, a dependency or a shader's import `layout.toml` does not allow, and on a native file name outside the packages with `files = true` |
| `tools/check-alone.py` | builds and tests the core without any feature, a server without a GPU type, and each optional package with only what it declares |
| `tools/members.py` | the packages a change reaches, as options for `sable test` |
| `tools/check-type-files.py` | fails on a type used outside the file of another type it is declared in |
| `tools/check-spelling.py` | fails on a spelling that is not the US one, in names, comments and text; `--fix` writes it. Its words are in `tools/spelling.txt`, what is left alone in `tools/spelling-exceptions.txt` |
| `tools/check-coverage.py` | fails when a package's tests cover too little of it |

**One public type per file, named after it** — see [AGENTS.md](AGENTS.md).

## The commands

`physics`, and what depends on it, needs a C++ compiler: `clang++` or `c++`.
Until Sable links what a build script makes into tests, theirs don't run
([#90](https://github.com/SableLang/Engine/issues/90)).

```bash
python3 -I tools/check.py
```

```bash
python3 -I tools/check-layout.py
```

```bash
python3 -I tools/check-spelling.py
```

```bash
sable test --affected origin/master
```

```bash
sable test --doc --affected origin/master
```

```bash
sable fmt
```

```bash
sable test --coverage -p <package>
```

`--affected origin/master` runs only the tests a change since master can
reach (`--list` says which and why).

It takes a change to any `package.sb` or to `sable.lock` for a change to every
test in the workspace, though. So a pull request's CI first asks
`tools/members.py` (Python 3.11 or newer) which packages the change reaches,
by their files and by what `sable.lock` says they depend on, and tests only
those. To run what it runs, after a change to a manifest:

```bash
sable test --affected origin/master $(python3 -I tools/members.py origin/master)
```

It prints nothing when the change reaches no package, and then there is
nothing to run.

## The two tiers of CI

- **Every pull request** (`ci.yml`): unit tests, on Linux, macOS and Windows,
  without a GPU, on Platform's Null backend. Stopped at 15 minutes. master
  runs every package's.
- **Every night** (`nightly.yml`): the tests tagged `nightly`, the property
  tests (tagged `property`) with ten times the cases, and the whole suite
  optimized. A job of its own runs what needs a Vulkan device, on lavapipe
  (Mesa's, on the CPU). Golden images and tests on a GPU will run there and
  nowhere else ([#45](https://github.com/SableLang/Engine/issues/45)).

A test too slow for a pull request is `@test(tags: ["nightly"])`.

One that needs a Vulkan device is too, and asks `VulkanTestDevice` for it: it is
skipped where there is no driver, and fails instead with
`PLATFORM_REQUIRE_VULKAN=1`. With Homebrew's MoltenVK and validation layer, set
`VK_LAYER_MESSAGE_ID_FILTER=WARNING-CreateDevice-extension-not-found` as
Platform's CI does, or the layer's warning of an extension it does not know
fails every one:

```bash
sable test -p gpu-culling -p virtual-shadows -p post-effects -p distance-fields -p global-illumination -p ray-tracing -p vfx-renderer -p terrain-renderer -p foliage-renderer -p water-renderer --filter 'tag:nightly'
```

MoltenVK traces no rays, so there `ray-tracing`'s are skipped; lavapipe does. On
ARM it needs `LP_NATIVE_VECTOR_WIDTH=256`: with 4 lanes, as it has by itself
there, Mesa 26.2.4 crashes while it builds an acceleration structure.

Some tests hold what we write to another program, and are skipped where it is
not there: Khronos's `ktx` and `ffmpeg` read our files, and a device reads our
blocks through the program `ENGINE_BCN_ORACLE` names, which on a Mac is Vixen's
`Tools/Vixen.BcnOracle`. Run them after a change to `packages/textures`.

## Adding a package

1. Make `packages/<package>/` with a `package.sb` like the others'. The
   workspace finds it by its glob. Its name and what it may depend on are in
   `layout.toml`; one that is not there has to be decided first, as in
   [#2](https://github.com/SableLang/Engine/issues/2).
2. Give it a root module with an index file `src/lib.sb` holding the module's
   comment and no declarations.
3. Write a package it needs from here as `.path("<name>", "../<name>")`.
4. Run `sable check`, which adds it to `sable.lock`, and commit that too.
5. Name it in [README.md](README.md), where it says which there are so far.

## Moving a pin

Another repository is named by a full commit, `.git("raven", "<url>", rev:
"<commit>")`, and by the same one in every manifest that names it.

1. Change the commit in each manifest.
2. Where it is Anbu, use the commit Platform's `platform-ui` names, and move
   the two together: they are one package in one program.
3. Run `sable check`, and commit `sable.lock` with the manifests. CI fails on
   one that does not match.

## Ported code

This repository is under the [Apache License 2.0](LICENSE), as Vixen is. Code
ported from another project keeps that project's copyright notice: check first
that its license allows it here, keep the notice at the top of each file
ported, and put the license's text in the package, as
`LICENSES/<Project>.txt`.

## Before opening a pull request

- `sable fmt --check`, `python3 -I tools/check.py`,
  `python3 -I tools/check-layout.py` and
  `python3 -I tools/check-spelling.py` pass, and so do the tests and doc
  examples the change reaches.
- Anything not run or not verified is said plainly in the description.
