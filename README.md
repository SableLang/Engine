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

A package is what a game or a server can leave out. This is the whole list,
as decided in [#2](https://github.com/SableLang/Engine/issues/2); a package is
made when its issue starts. So far there are `ecs`; `content`; `assets`; `input`;
`models`; `textures`; `shaders`; `renderer`, which has its core, the compositor, the standard frame,
meshes and materials, and lights with their shadows; `engine`, which has the frame loop, behaviors and coroutines,
transforms, scenes, cameras with their blends and shakes, players and splines, debug drawing, overlays and a console; `world-renderer`, which draws a world: its components, its assets, the frame made of them, and what is drawn over it for whoever makes it;
`gpu-culling`, which finds what is seen on the device and draws it with commands written there;
`virtual-shadows`, which gives the sun a shadow map of pages, drawn where the camera sees them and kept until something in them changes;
`post-effects`, which has exposure, bloom, the curve to the screen with its grade, antialiasing (TAA, FXAA and SMAA), ambient occlusion, fog and lit air, depth of field, motion blur, flares, streaks, outlines and the lens's own faults, and volumes that change them by place;
`distance-fields`, which has the distance field about the camera, and probes of light that rays through it fill, or pictures of the scene, with the occlusion and the light a frame has of them;
`ray-tracing`, which has rays traced by the hardware in place of the distance field, where the device can;
`many-lights`, which lights what is drawn by a few lamps for each pixel, chosen by chance, with a ray to each, so that hundreds may cast shadows, in fog too;
`global-illumination`, which keeps on surfaces how they light each other, gathers light at probes on the screen and has what is mirrored, on this side and on the device;
`animation`, which has skeletons, clips, blend trees, state machines and layers, motion matching, retargeting, inverse kinematics, hair and tails that swing, move sets and constraints, all of it into poses, and `animation-renderer`, which gives their bones and blend shapes to the renderer;
`app`, which starts a game and runs its frames, with or without anything that draws them, so a server is this and a platform without windows;
`audio`, which so far has voices, buses, effects, spatial sound, streaming, events, music, their records, an ECS system and a mix that a tool can turn;
`video`, which reads WebM and Matroska files and plays their pictures in step with their sound, of themselves only those that aren't compressed, `video-av1`, which decodes AV1 for it by dav1d, and `video-renderer`, which shows them over the screen, in a material or in an interface;
`ui-renderer`, which draws interfaces made with Anbu over the picture;
`xr`, which draws the world for each eye of a headset, has entities follow the head and hands, and
makes its controllers input devices;
`physics`, bodies, shapes, constraints, queries and characters, simulated by
Jolt Physics, whose source is in the package, with the systems that have
entities be them, and `audio-physics`, which has walls muffle sounds;
`vfx`, particle effects compiled and simulated on the CPU, and `vfx-renderer`, which simulates
them on the GPU as well and draws both, as quads, bands, meshes and lights;
`decals`, marks that lie on surfaces, and `decals-renderer`, which lays them over all that is lit;
`navigation`, paths over a mesh of tiles that Geometry baked, crowds that walk it
round each other, and the systems that have entities be of one;
`ai`, agents that decide by behavior trees, scores or plans, from code or from files, see, hear
and remember, and say why they do what they do, and `ai-nodes`, which has them walk, patrol, turn, look past walls, play animations and make sounds;
`terrain`, ground of heights, layers of paint and holes, with its brushes, roads and
levels of detail, `terrain-physics`, which has it be solid, and `terrain-renderer`,
which draws it with its shadows and motion, each view of a terrain in one draw;
`foliage`, plants that a brush sets or that grow by themselves, and grass, the same
for the same seed on every system, and `foliage-renderer`, which draws both in the wind,
those that the GPU finds are seen, and as pictures where they are far;
`water`, oceans, lakes and rivers with a sea by the wind, and one answer for how high
they are, `water-physics`, which has bodies float on them, boats leave wakes and currents take swimmers along, `water-vfx`, the spray of what breaks,
cuts and falls into them, `water-flow`, water that runs down slopes, over banks and into hollows and falls over cliffs by itself, fed by those bodies and held by walls, rocks and dams, once and for all for a river that never changes (`FlowBake`), or in a place of its own that is the same for every player, and `water-renderer`, which draws them from above and from below;
`ground`, sand, snow and mud that take footprints, ruts and hollows, get wet and dry, `ground-renderer`, which draws that on terrain,
`ground-physics`, which has feet, wheels and bodies press into it and be slowed by it, `ground-animation`, which has feet stand in their prints, `ground-audio`, which has steps sound like what they are taken on, and
`water-ground`, which has waves and rivers wet it and wipe its marks away; and
eleven that are not for programs: `test-shaders`, which compiles the shaders for tests, `test-gpu`, which gives them a device of Vulkan or of Metal, `test-commands`, which gives them the
numbers of what a device was told, `test-app`, which runs a game in a test, without a screen, a disk or a clock,
`test-pictures`, which holds what was drawn to pictures that are kept,
`test-mannequin`, somebody who walks, with a skeleton and a skin,
`sample-stress`, a hundred thousand entities that all move, to measure,
`sample-showcase`, balls of all materials on hills with grass, to look at and
to measure, `sample-gallery`, sculptures of hundreds of thousands of triangles in a court with bounced light,
`sample-beach`, a beach that many of these make together, to walk on:
`sable run --release -p sample-beach`, and `sample-night`, a market street with
hundreds of lamps that swing, each with its shadow, to walk in. None is published (`publish: false` in each
`package.sb`).

- **The core never needs a feature.** A feature built on another one says so.
- **Simulation and drawing are separate,** so a server builds no GPU code:
  only the rendering core, `app-renderer`, `app-desktop`, XR and what draws may name a GPU type.
- **A bridge is a package of its own,** and neither side knows of it.

A package's shaders are in its `shaders/`, and keep to the same list. The whole
of Vixen's shader library is here already, so a package not made yet may be a
directory with nothing else. Raven's `Library/` is a frozen copy, for its tests.

[layout.toml](layout.toml) says the same for `tools/check-layout.py`, with
which CI fails on a package or a dependency that is not allowed.
[docs/vixen-core.md](docs/vixen-core.md) says what is used in place of
`Vixen.Core.*`.

**Base**

| Package | What it is | May depend on | Issues |
|---|---|---|---|
| `ecs` | worlds, archetypes, queries, command buffers, systems and the schedule | nothing | [#10](https://github.com/SableLang/Engine/issues/10), [#11](https://github.com/SableLang/Engine/issues/11) |
| `content` | asset identity, the virtual file system and storage | nothing | [#7](https://github.com/SableLang/Engine/issues/7) |
| `models` | the records of meshes, skeletons, clips and morph targets | `content` | [#9](https://github.com/SableLang/Engine/issues/9) |
| `assets` | the catalog, bundles and handles | `content` | [#16](https://github.com/SableLang/Engine/issues/16) |
| `input` | action maps, bindings and rebinding | Platform | [#14](https://github.com/SableLang/Engine/issues/14) |
| `engine` | the frame loop, transforms, scenes, behaviors, cameras, diagnostics | `ecs`, `content`, `input` | [#11](https://github.com/SableLang/Engine/issues/11), [#12](https://github.com/SableLang/Engine/issues/12), [#13](https://github.com/SableLang/Engine/issues/13), [#15](https://github.com/SableLang/Engine/issues/15), [#17](https://github.com/SableLang/Engine/issues/17) |

**Rendering core**

| Package | What it is | May depend on | Issues |
|---|---|---|---|
| `textures` | block compression, KTX2, DDS, EXR and environment maps | Platform | [#8](https://github.com/SableLang/Engine/issues/8) |
| `shaders` | effects, permutations and the effect cache, over Raven | Platform, Raven | [#18](https://github.com/SableLang/Engine/issues/18) |
| `renderer` | extraction, the compositor, the standard frame, meshes, materials, lights and shadows | `shaders`, `textures`, `models`; Platform | [#19](https://github.com/SableLang/Engine/issues/19), [#20](https://github.com/SableLang/Engine/issues/20), [#21](https://github.com/SableLang/Engine/issues/21), [#22](https://github.com/SableLang/Engine/issues/22) |
| `world-renderer` | from the ECS and assets to a frame | `ecs`, `engine`, `content`, `assets`, `models`, `textures`, `shaders`, `renderer`; Platform | [#23](https://github.com/SableLang/Engine/issues/23), [#17](https://github.com/SableLang/Engine/issues/17) |

**Features that name no GPU type**

| Package | What it is | May depend on | Issues |
|---|---|---|---|
| `animation` | clips, state machines, blending, IK, move sets, constraints: poses only | `ecs`, `engine`, `content`, `models` | [#31](https://github.com/SableLang/Engine/issues/31), [#32](https://github.com/SableLang/Engine/issues/32) |
| `physics` | rigid bodies and characters, on Jolt | `ecs`, `engine`, `content` | [#33](https://github.com/SableLang/Engine/issues/33) |
| `audio` | the mixer, effects, spatial sound, music | `ecs`, `engine`, `content`; Platform | [#34](https://github.com/SableLang/Engine/issues/34) |
| `navigation` | paths, crowds, and tiles built while a game runs | `ecs`, `engine`, `content`; Geometry | [#36](https://github.com/SableLang/Engine/issues/36) |
| `ai` | behavior trees, utility, GOAP and queries | `ecs`, `engine`, `content` | [#43](https://github.com/SableLang/Engine/issues/43) |
| `terrain` | heights and layers | `ecs`, `engine`, `content` | [#37](https://github.com/SableLang/Engine/issues/37) |
| `foliage` | scattering plants | `ecs`, `engine`, `content` | [#38](https://github.com/SableLang/Engine/issues/38) |
| `water` | bodies of water and their waves | `ecs`, `engine`, `content`, `terrain` | [#39](https://github.com/SableLang/Engine/issues/39) |
| `water-flow` | water that flows over the ground | `ecs`, `engine`, `water`, `terrain` | [#107](https://github.com/SableLang/Engine/issues/107) |
| `ground` | marks in sand, snow and mud | `ecs`, `engine`, `content` | [#106](https://github.com/SableLang/Engine/issues/106) |
| `vfx` | particle graphs on the CPU | `ecs`, `engine`, `content` | [#35](https://github.com/SableLang/Engine/issues/35) |
| `decals` | marks on surfaces | `ecs`, `engine`, `content` | [#124](https://github.com/SableLang/Engine/issues/124) |
| `video` | playback | `ecs`, `engine`, `content`, `audio`; Platform | [#40](https://github.com/SableLang/Engine/issues/40) |
| `video-av1` | decodes AV1 for `video`, by dav1d | `video` | [#114](https://github.com/SableLang/Engine/issues/114) |

**What draws them**

| Package | What it is | May depend on | Issues |
|---|---|---|---|
| `terrain-renderer` | draws `terrain` | `ecs`, `engine`, `shaders`, `textures`, `renderer`, `world-renderer`, `terrain`; Platform | [#37](https://github.com/SableLang/Engine/issues/37) |
| `foliage-renderer` | draws `foliage`, and grass | `ecs`, `engine`, `shaders`, `textures`, `renderer`, `world-renderer`, `foliage`, `terrain`, `terrain-renderer`; Platform | [#38](https://github.com/SableLang/Engine/issues/38) |
| `water-renderer` | draws `water` | `ecs`, `engine`, `shaders`, `renderer`, `world-renderer`, `water`, `terrain`; Platform | [#39](https://github.com/SableLang/Engine/issues/39) |
| `ground-renderer` | draws `ground` on terrain | `ecs`, `engine`, `shaders`, `textures`, `renderer`, `world-renderer`, `ground`, `terrain`, `terrain-renderer`; Platform | [#106](https://github.com/SableLang/Engine/issues/106) |
| `vfx-renderer` | draws `vfx`, and runs it on the GPU | `ecs`, `engine`, `shaders`, `textures`, `renderer`, `world-renderer`, `vfx`; Platform | [#35](https://github.com/SableLang/Engine/issues/35) |
| `decals-renderer` | lays `decals` over what is lit | `ecs`, `engine`, `shaders`, `textures`, `renderer`, `world-renderer`, `decals`; Platform | [#124](https://github.com/SableLang/Engine/issues/124) |
| `video-renderer` | draws `video` | `ecs`, `engine`, `shaders`, `textures`, `renderer`, `world-renderer`, `video`; Platform | [#40](https://github.com/SableLang/Engine/issues/40) |

**Features that only draw, and XR**

| Package | What it is | May depend on | Issues |
|---|---|---|---|
| `gpu-culling` | culling, occlusion and indirect drawing on the device | `shaders`, `textures`, `models`, `renderer`; Platform | [#24](https://github.com/SableLang/Engine/issues/24) |
| `virtual-shadows` | one large, sparse shadow map | `shaders`, `textures`, `models`, `renderer`; Platform | [#25](https://github.com/SableLang/Engine/issues/25) |
| `post-effects` | screen effects | `shaders`, `textures`, `renderer`; Platform | [#26](https://github.com/SableLang/Engine/issues/26) |
| `distance-fields` | distance fields and irradiance fields | `content`, `shaders`, `textures`, `models`, `renderer`; Platform, Geometry | [#27](https://github.com/SableLang/Engine/issues/27) |
| `global-illumination` | the surface cache, screen probes and reflections | `shaders`, `textures`, `models`, `renderer`, `distance-fields`; Platform, Geometry | [#28](https://github.com/SableLang/Engine/issues/28) |
| `virtual-geometry` | dense meshes as clusters | `content`, `assets`, `shaders`, `textures`, `models`, `renderer`, `world-renderer`, `gpu-culling`; Platform, Geometry | [#29](https://github.com/SableLang/Engine/issues/29) |
| `ray-tracing` | ray tracing on the hardware | `shaders`, `textures`, `models`, `renderer`; Platform | [#30](https://github.com/SableLang/Engine/issues/30) |
| `many-lights` | hundreds of lamps with shadows | `shaders`, `renderer`; Platform | [#126](https://github.com/SableLang/Engine/issues/126) |
| `ui-renderer` | Anbu's interfaces over the picture | `shaders`, `textures`, `renderer`; Platform, Anbu | [#42](https://github.com/SableLang/Engine/issues/42) |
| `xr` | tracking, and rendering to a headset | `ecs`, `engine`, `input`, `renderer`, `world-renderer`; Platform | [#41](https://github.com/SableLang/Engine/issues/41) |

**Bridges, and starting a game**

| Package | What it is | May depend on | Issues |
|---|---|---|---|
| `animation-renderer` | bones and blend shapes from poses | `ecs`, `engine`, `models`, `animation`, `renderer`, `world-renderer`; Platform | [#21](https://github.com/SableLang/Engine/issues/21), [#31](https://github.com/SableLang/Engine/issues/31) |
| `audio-physics` | sound blocked by bodies | `ecs`, `engine`, `audio`, `physics` | [#34](https://github.com/SableLang/Engine/issues/34) |
| `terrain-physics` | terrain to stand on | `ecs`, `engine`, `terrain`, `physics` | [#37](https://github.com/SableLang/Engine/issues/37) |
| `ground-animation` | feet that stand in their prints | `ecs`, `engine`, `ground`, `animation` | [#106](https://github.com/SableLang/Engine/issues/106) |
| `ground-audio` | how steps sound | `ecs`, `engine`, `ground`, `audio` | [#106](https://github.com/SableLang/Engine/issues/106) |
| `ground-physics` | what presses into the ground | `ecs`, `engine`, `ground`, `physics` | [#106](https://github.com/SableLang/Engine/issues/106) |
| `water-ground` | waves that wet and wipe the ground | `ecs`, `engine`, `water`, `ground` | [#106](https://github.com/SableLang/Engine/issues/106) |
| `water-physics` | what floats | `ecs`, `engine`, `water`, `physics` | [#39](https://github.com/SableLang/Engine/issues/39) |
| `water-vfx` | spray | `ecs`, `engine`, `water`, `vfx` | [#103](https://github.com/SableLang/Engine/issues/103) |
| `ai-nodes` | perception, and nodes that move, animate and sound | `ecs`, `engine`, `ai`, `animation`, `audio`, `navigation`, `physics` | [#43](https://github.com/SableLang/Engine/issues/43) |
| `app` | runs a game: the command line, the window, content, input, logs and the frames | `ecs`, `engine`, `content`, `assets`, `input`; Platform | [#44](https://github.com/SableLang/Engine/issues/44) |
| `app-renderer` | draws one that `app` runs | `app`, `ecs`, `engine`, `content`, `assets`, `shaders`, `renderer`, `world-renderer`; Platform | [#44](https://github.com/SableLang/Engine/issues/44) |
| `app-desktop` | both, on a desktop | `app`, `app-renderer`; Platform | [#44](https://github.com/SableLang/Engine/issues/44) |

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
python3 -I tools/check-layout.py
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
