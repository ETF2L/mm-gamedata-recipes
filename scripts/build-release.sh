#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Builds gamedata-check and gamedata-windows the way they are released,
# statically linked and stripped, in build-release/ of the project, runs the
# tests of that build, checks that both are static and that the notices of
# the third-party code built into them are there, and packs the two tools
# and THIRD-PARTY-NOTICES.txt into
# <out-dir>/gamedata-check-<version>-linux-x86_64.tar.gz. release.yml and
# ci.yml both build with it.
#
#   build-release.sh <out-dir>
#
# Prints the project version, as the CMake configure read it from
# CMakeLists.txt, on stdout; everything else goes to stderr.
set -euo pipefail

die() {
	echo "build-release: $*" >&2
	exit 1
}

[[ $# -eq 1 ]] || die "usage: build-release.sh <out-dir>"
out_dir="$1"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="$root/build-release"

{
	cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXE_LINKER_FLAGS="-static -s" \
		-DGDR_BUILD_CLI=ON -DGDR_BUILD_PLUGIN=OFF -DGDR_BUILD_TESTS=ON
	cmake --build "$build" --parallel
	ctest --test-dir "$build" --output-on-failure
} >&2 || die "the build or its tests failed"

for tool in gamedata-check gamedata-windows; do
	[[ -x "$build/$tool" ]] || die "$tool was not built"
	if ldd "$build/$tool" >/dev/null 2>&1; then
		die "$tool is not statically linked"
	fi
done
[[ -s "$build/THIRD-PARTY-NOTICES.txt" ]] || die "THIRD-PARTY-NOTICES.txt is missing or empty"
version="$(<"$build/VERSION")"
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "the project version is not X.Y.Z: \"$version\""

mkdir -p "$out_dir"
tar -czf "$out_dir/gamedata-check-$version-linux-x86_64.tar.gz" -C "$build" \
	--sort=name --owner=0 --group=0 --numeric-owner gamedata-check gamedata-windows THIRD-PARTY-NOTICES.txt
echo "$version"
