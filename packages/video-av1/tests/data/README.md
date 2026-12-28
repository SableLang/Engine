# Films for the tests

`film.webm` and `deep.webm` were made by ffmpeg 8 with SVT-AV1 from 24 pictures of
160 by 90, 25 a second, whose samples `Av1VideoCodecTests` works out:
`-c:v libsvtav1 -preset 4 -crf 12 -g 12`, the first as `yuv420p` in the limited
range of BT.709, the second as `yuv420p10le` in the full range of BT.601
(`-color_range pc -colorspace smpte170m`), each sample times four.

The hashes in the tests are FNV-1a of what ffmpeg decodes, with
`-f rawvideo -pix_fmt yuv420p` or, of ten bits, each sample `(it + 2) >> 2`.

The rest are a gray picture of 64 by 64 with ten bits each, by the same encoder,
that say of their colors: `pq` and `hlg` that they are of a high dynamic range
(`setparams=color_trc=smpte2084` and `arib-std-b67`, in BT.2020), `wide` that they are of
BT.2020 without it, `early` SMPTE 240M, and `silent` nothing.
