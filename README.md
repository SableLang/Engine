# Engine

The engine of [Vixen](https://github.com/Rikarin/Vixen), being ported from C#
to [Sable](https://github.com/Rikarin/Sable): the ECS, the runtime, assets,
and a renderer whose features are optional.

It is a Sable workspace of one package per feature, so that a game builds only
what it uses. It is built on four other repositories:
[Geometry](https://github.com/SableLang/Geometry),
[Raven](https://github.com/SableLang/Raven) (the shading language),
[Anbu](https://github.com/SableLang/Anbu) (the UI toolkit) and
[Platform](https://github.com/SableLang/Platform) (windows, input, the
graphics interface and its backends, audio devices and XR).

## Status

Nothing is ported yet: this is the workspace the port lands in.
[#1](https://github.com/SableLang/Engine/issues/1) tracks the work, in the
order it has to happen.

## What changes from Vixen

- **The renderer is inverted.** `Vixen.Rendering` references every feature it
  can draw. Here it knows none of them, and each registers with it.
- **The ECS stands alone,** so that networking depends on it and on nothing
  else here.
- **Animation produces poses only,** and does not reference the renderer.
- **Generators are replaced** by Sable's derivation and `comptime`.

## The packages

| Package | Module | What it is | Ported from | State | Issue |
|---|---|---|---|---|---|
| `ecs` | `Ecs` | worlds, archetypes, queries, change versions and command buffers | `Vixen.Ecs` | planned | [#10](https://github.com/SableLang/Engine/issues/10) |
| `engine-pins` | `EnginePins` | not for programs: the repositories the engine is built on, each pinned to a commit and tried by a test | none | written | [#6](https://github.com/SableLang/Engine/issues/6) |

The rest of the list, and which way the packages depend, is being decided in
[#2](https://github.com/SableLang/Engine/issues/2). None is published
(`publish: false` in each `package.sb`).

Not here: networking and gameplay
([Rikarin/Sable#362](https://github.com/Rikarin/Sable/issues/362)), and the
editor and its tools ([Vixen](https://github.com/SableLang/Vixen)).

## Building

The toolchain version is pinned in `sable-toolchain`, and the other
repositories in `sable.lock`. From the root, each command covers every
package; `-p ecs` names one.

```bash
sable build
```

```bash
python3 -I tools/check.py
```

```bash
sable test
```

```bash
sable test --doc
```

```bash
sable fmt --check
```

[CONTRIBUTING.md](CONTRIBUTING.md) has the layout, how to add a package and
how to move a pin.

## License

[Apache-2.0](LICENSE), as Vixen is.
