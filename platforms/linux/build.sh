#!/bin/sh
# build.sh - the Linux x86_64 build (the Steam Deck) from any host with
# Docker: build/linux/silver, linked against the system's glibc,
# libX11, libXext and libasound (Debian 12: glibc 2.36, older than
# SteamOS 3's, so it runs there).
#
#   sh platforms/linux/build.sh [version]      (make linux)
#
# The image (silver-linux, platforms/linux/Dockerfile) is built the
# first time. Only the sources go into the container, read-only; the
# objects and the program come out in build/linux/.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
IMAGE=silver-linux
VERSION=${1:-$(cat "$ROOT/VERSION" 2>/dev/null || echo dev)}

if ! docker image inspect $IMAGE > /dev/null 2>&1; then
    docker build --platform linux/amd64 -t $IMAGE "$ROOT/platforms/linux"
fi
mkdir -p "$ROOT/build/linux"
docker run --rm --platform linux/amd64 --user "$(id -u):$(id -g)" \
    -v "$ROOT/src:/work/src:ro" \
    -v "$ROOT/Makefile:/work/Makefile:ro" \
    -v "$ROOT/sources.mk:/work/sources.mk:ro" -v "$ROOT/platforms:/work/platforms:ro" \
    -v "$ROOT/VERSION:/work/VERSION:ro" \
    -v "$ROOT/build/linux:/work/build/linux" \
    -w /work $IMAGE \
    make -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)" PLATFORM=linux \
        VERSION="$VERSION" BUILD=build/linux/obj TARGET=build/linux/silver
