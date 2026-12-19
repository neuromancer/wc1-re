# stb_truetype

`stb_truetype.h` v1.26 (2021-08-28), the latest release of
[nothings/stb](https://github.com/nothings/stb)'s TrueType rasterizer, under the
MIT license or in the public domain ([LICENSE](LICENSE)). It was copied unmodified
from dosbox-staging, which imported it in its commit `6d4e1c103` (2022-11-08)
and has not changed it since.

SHA-256 of `stb_truetype.h`:
`a34d8d536ce7c11b9163ab2d524721c1f4df1452cce6595c4f11d3048384f925`.

Only `src/port/swc/swc_text.c` compiles the implementation. It draws Super Wing
Commander's flight text from the bundled Anonymous Pro
(`third_party/anonymouspro`) at the window's resolution when the launcher's
hi-res HUD fonts are on. stb_truetype does not check its input, so it reads
only that font, embedded at build time after a SHA-256 check.
