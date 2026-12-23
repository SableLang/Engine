# What became of Vixen.Core

What the engine used of `Vixen.Core.*`, and what is used here instead (part
of [#7](https://github.com/SableLang/Engine/issues/7)). Read at Vixen's
7d70c4fcb. A type of Vixen.Core that nothing outside it used, by its name, is
not listed. Look here before writing a helper: most of them are in Sable.

## Here

| Vixen | Here |
|---|---|
| `AssetId`, `SubAssetId`, `AssetReference`, `ObjectId`, `ContentHash` | the same, in `content`. There is no `Empty` or `Null`: what may be missing is an optional |
| `VirtualPath`, `VirtualFileSystem`, `MountPoints` | the same, in `content` |
| `IFileProvider`, `IMappedFile` | Sable's `FileSystem`, and `content`'s `MappableFileSystem` |
| `PhysicalFileProvider` | `FolderFileSystem`, in `content` |
| `MemoryFileProvider` | Sable's `InMemoryFileSystem` |
| `IFileWatcher`, `FileWatcher`, `FileChange`, `FileChangeKind`, `FileEntry` | `VirtualFileSystem.watch`, which gives a `CancellationToken`, and `metadata` |
| `ObjectDatabase`, `IOdbBackend`, `FileOdbBackend`, `BundleOdbBackend`, `BundleWriter`, `BundleFormat`, `ChunkFormat`, `CompressionMethod` | the same, in `content`, without the `I` |
| `Entity`, `ComponentTypeId`, `ComponentAttribute` | `ecs`: `Entity`, `ComponentType`, `@component` |
| `GameTime` | `ecs`: `GameTime` |

## Sable's

| Vixen | Sable |
|---|---|
| `Vector2`–`4`, `Int2`–`4`, `Quaternion`, `Matrix3x3`, `Matrix4x4`, `Plane`, `Ray`, `BoundingBox`, `BoundingSphere`, `BoundingFrustum`, `ContainmentType`, `Viewport`, `TriangleTree`, `ExactPredicates`, `DelaunayTetrahedralization` | the same, in `Sable.Math.Geometry` |
| `Spline` | `CatmullRomSpline`, `HermiteSpline`, `BSpline` and `CubicBezier` with `ArcLengthTable`, in `Sable.Math.Geometry` |
| `MathUtil` | `Sable.Math`: `Interpolation`, `Trigonometry` |
| `Rectangle`, `Color`, `Bitmap`, `PngCodec` | `Rect`, `Color`, `Image`, `Png`, in `Sable.Drawing` |
| `Handle`, `HandlePool` | `SlabPool`, in `Sable.Core` |
| `BitSet`, `IndexedPriorityQueue`, `ChunkedArray` | `BitSet`, `PriorityQueue` and arrays, in `Sable.Collections` and `Sable.Core` |
| `NativeArray` | an array, or `UnsafeBuffer` where C has to see it |
| `JobScheduler`, `JobHandle`, `IJobParallelFor`, `JobPriority`, `IWorkerPlacement` | `parallelFor`, `WorkerPool` and `Thread`, in `Sable.Concurrency` |
| `Profiler`, `ProfilerSample`, `ProfilerThreadSamples`, `ProfilingKey`, `TraceExporter` | `Tracer`, `Span` and `SpanExporter`, in `Sable.Diagnostics`; [#17](https://github.com/SableLang/Engine/issues/17) has the frame's view of them |
| `LogRecord`, `LogFilter`, `ConsoleSink`, `RingBufferSink`, `PlatformSink`, `ZLoggerFileSink` | `LogRecord`, `LogFilters`, `ConsoleSink` and `BufferingSink`, in `Sable.Diagnostics`, and `FileLogSink`, in `Sable.IO` |
| `Serializer`, `SerializerRegistry`, `DataSerializer`, `DataContractAttribute`, `DataMemberAttribute`, `DataMemberIgnoreAttribute` | `Serializable` and `@derive(Serializable)`, in `Sable.Serialize`; a stored value is its deterministic CBOR |
| `SerializationWriter`, `SerializationReader`, `Framing` | `ByteBuffer` and `ByteReader`, in `Sable.Core` |
| `SerializationException` | `SerializeError`, and `content`'s `ContentError` |
| `YamlSerializer`, `YamlReader`, `YamlWriter`, `YamlNode` and its kinds, its exceptions and options, `MathScalars` | `Sable.Serialize.Yaml`, and the `Serializable` conformances of `Sable.Math.Geometry`'s types |
| `Vixen.Core.Syntax`, all of it | `Sable.Syntax` |
| `SharedRead` | `File`, which on Windows opens a file so that others may write, replace or delete it |
| `ServiceRegistry` | `Sable.DependencyInjection` |
| `DisposeBag`, `LeakTracker` | nothing: a value is released with its last owner. `Heap`, in `Sable.Diagnostics`, shows what is still held |

## Another issue's

| Vixen | Where |
|---|---|
| `TypeRegistry`, `TypeDescriptor`, `MemberDescriptor`, `TypeTraits`, `MemberPresentation`, and the attributes `Range`, `Category`, `Tooltip`, `EditorVisible` | `@registry` and `@described`, as [#4](https://github.com/SableLang/Engine/issues/4) decided |
| `HotPathAttribute` | dropped by [#4](https://github.com/SableLang/Engine/issues/4): tests count the allocations |
| `ContentReference`, `IContentResolver`, `ContentResolution` | `content`: `ContentReference<T>`, `ContentResolver` and its `whileReading` ([#16](https://github.com/SableLang/Engine/issues/16)) |
| `AssetTypeAttribute` | nothing: a `ContentReference` knows the type of what it names, so there is no registry of asset types |
| `AddressableInfo` | the editor's, in Vixen: what a `.meta` file says of an address |
| `TextureData`, `FloatImage`, `CubeImage`, `CubeFace`, `CubeMapping`, `CubeLut`, `Ktx2`, `MipChain`, `MipOptions`, `BlockCompressor`, `EnvironmentBaker`, `SphericalHarmonicsL1` | [#8](https://github.com/SableLang/Engine/issues/8) |
| `CurveSample`, `CurveEvaluation`, `TangentMode` | [#31](https://github.com/SableLang/Engine/issues/31) |
| `AssetMeta`, `AssetMetaFile`, `MetaScanner`, `MetaMigrationChain`, `SubAssets`, `IImportSettings`, `TargetOverrides` | the editor's, in Vixen |
| `GraphInvariants`, `GraphConnectionError` | the editor's, or that of the first feature with a graph |
| `SurfaceHandle`, `SurfaceKind` | Platform |
| `NineSlice` | Anbu |
| `MainThreadDispatcher` | [#44](https://github.com/SableLang/Engine/issues/44) |

## Not settled

These have no counterpart yet. Whoever needs one first decides.

- **`Color4`, `Color3`:** a linear colour with no upper bound, for lights and
  emissive materials. Sable's `Color` holds sRGB-encoded components, so it is
  not a replacement ([#22](https://github.com/SableLang/Engine/issues/22)).
- **`ColorSpace`, `ColorGamut`, `GamutMap`, `Oklab`, `Srgb`:** Sable has the
  sRGB curve in `Color` and none of the rest
  ([#26](https://github.com/SableLang/Engine/issues/26)).
- **`Symbol`:** an interned name compared as an integer.
- **`SplineAsset`:** the form a path is authored in.
- **`PatientMove`:** a rename that waits a moment for whoever is reading the
  file it replaces, on Windows. The object database never replaces a file.
