# The native part of `video-av1`

`dav1d/` is [dav1d](https://code.videolan.org/videolan/dav1d) 1.6.0, as its
repository has it at the tag `1.6.0` (commit
`fea5342874fecce9020b0580073962b1e4999b15`), under the BSD license of two
clauses in `dav1d/COPYING`. Nothing in it is changed. Of it are here `include/`,
the C of `src/`, and the assembler for x86-64 and arm64; left out are other
processors, 32 bits, its programs and its tests.

The rest is ours:

- `Binding.c`: the few C functions the package calls. What they take and give
  is declared twice, there and in `../src/Native/`, and has to stay the same in
  both.
- `config.h`, `config.asm` and `vcs_version.h`, which dav1d's own build would
  write after trying what the system has. Here that is known.

`../build.sb` compiles it with `clang`, and on x86-64 its assembler with `nasm`
if there is one. It takes no Meson and nothing off the network.

To move to another version, replace `dav1d/` with the same parts of it, see in
its `meson.build` and `src/meson.build` whether there are new settings or files,
and put its version and commit here and in `vcs_version.h`.
