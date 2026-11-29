#!/usr/bin/env bash
set -euo pipefail

# MSYS2's SDL2 package became sdl2-compat, which loads SDL3.dll at run time,
# so the packages shipped without it. Build SDL2 itself, the release that
# build-macos-deps.sh pins, into the MSYS2 prefix where the port's build and
# packaging find it.
prefix=${MINGW_PREFIX:?run this in an MSYS2 CLANG64 shell}
work=$(mktemp -d)
cd "$work"
curl -fsSL --retry 3 --connect-timeout 15 --max-time 180 \
    -o SDL2-2.32.10.tar.gz \
    https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz
sha256sum -c <<'CHECKSUMS'
5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165  SDL2-2.32.10.tar.gz
CHECKSUMS

tar -xzf SDL2-2.32.10.tar.gz
cmake -S SDL2-2.32.10 -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF -DSDL_TESTS=OFF
cmake --build build
cmake --install build
