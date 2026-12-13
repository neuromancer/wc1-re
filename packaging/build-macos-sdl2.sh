#!/usr/bin/env bash
set -euo pipefail

prefix=${1:?usage: build-macos-sdl2.sh ABSOLUTE_PREFIX}
case "$prefix" in
    /*) ;;
    *) echo "The dependency prefix must be absolute." >&2; exit 1 ;;
esac
test "$(uname -s)" = Darwin
patch_file="$(cd "$(dirname "$0")" && pwd)/sdl2-macos-freedom.patch"
version=2.32.10
archive="SDL2-$version.tar.gz"
sha256=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
mkdir -p "$prefix/build"
cd "$prefix/build"
if ! echo "$sha256  $archive" | shasum -a 256 -c - >/dev/null 2>&1; then
    curl -fsSL --retry 3 --connect-timeout 15 --max-time 180 -o "$archive.tmp" \
        "https://github.com/libsdl-org/SDL/releases/download/release-$version/$archive"
    echo "$sha256  $archive.tmp" | shasum -a 256 -c -
    mv "$archive.tmp" "$archive"
fi
tar -xzf "$archive"
cd "SDL2-$version"
patch -p1 < "$patch_file"
./configure --prefix="$prefix" --enable-shared --disable-static --enable-hidapi --without-x
make -j2
make install
