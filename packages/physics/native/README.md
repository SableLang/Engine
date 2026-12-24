# The native part of `physics`

`Jolt/` is [Jolt Physics](https://github.com/jrouwe/JoltPhysics) 5.7.0, as
its release archive has it (`v5.7.0.tar.gz`, SHA-256
`9a0a405f2375dc4bd9f72486c56e1cbc7794c6a62e42fc48fadea45dfc93dacc`), under
the MIT licence in `Jolt/LICENSE`. Nothing in it is changed. Left out are the
archive's other folders, and of `Jolt/` what is no C++ header or source and
the GPU back ends of its compute shaders (`Compute/DX12`, `MTL` and `VK`).

`Binding.cpp` is ours: the few C functions the package calls, which do as much
as they can in one call. What they take and give is declared twice, there and
in `../src/Native/`, and has to stay the same in both.

`../build.sb` compiles both with a C++ compiler, `clang++`, or `c++` where
there is none. It takes no CMake and nothing off the network.

To move to another version, replace `Jolt/` with the new archive's, less the
same parts, and put its version and hash here.
