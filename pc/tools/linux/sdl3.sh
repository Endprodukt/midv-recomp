#!/bin/sh
# sdl3.sh <SDL3's source folder>: makes third_party/SDL3/lib/libSDL3.so.0, the library the Linux package carries (with X11
# and Wayland, ALSA / PulseAudio / PipeWire, all loaded at run time where they are there). Needs the development packages
# of docs/LINUX.md. Built for this version: 3.4.18 (libsdl.org, zlib licence).
set -e
src=$(readlink -f "$1"); here=$(dirname "$(readlink -f "$0")"); build=$(mktemp -d)
cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_X11_XSCRNSAVER=OFF -DSDL_X11_XTEST=OFF
ninja -C "$build"
mkdir -p "$here/../../third_party/SDL3/lib"
cp "$build/libSDL3.so.0" "$here/../../third_party/SDL3/lib/libSDL3.so.0"
strip "$here/../../third_party/SDL3/lib/libSDL3.so.0"
rm -rf "$build"
