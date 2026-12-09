#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Builds the Metamod:Source plugin the way it is released, for 32-bit and
# 64-bit, against the Metamod:Source commit pinned below, in
# build-release-plugin-32/ and build-release-plugin-64/ of the project,
# installs both into one tree laid out like tf/ on a game server, checks that
# tree and packs it into <out-dir>/gamedata_recipes_mm-<version>-linux.tar.gz.
# release.yml and ci.yml both build with it.
#
#   build-plugin-release.sh <out-dir>
#
# Needs git, network access, and for 32-bit a multilib toolchain
# (g++-multilib on Debian and Ubuntu). Prints the project version, as the
# CMake configure read it from CMakeLists.txt, on stdout; everything else
# goes to stderr.
set -euo pipefail

readonly METAMOD_REPO=https://github.com/alliedmodders/metamod-source
# A commit of Metamod:Source's 1.12-dev branch.
readonly METAMOD_COMMIT=a78d0292e9682f2821ae6fea95760f83260f0e9b

die() {
	echo "build-plugin-release: $*" >&2
	exit 1
}

[[ $# -eq 1 ]] || die "usage: build-plugin-release.sh <out-dir>"
out_dir="$1"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
metamod="$root/build-release-plugin-metamod"
staging="$root/build-release-plugin-dist"

rm -rf "$metamod" "$staging"
{
	git init --quiet "$metamod"
	git -C "$metamod" fetch --quiet --depth 1 "$METAMOD_REPO" "$METAMOD_COMMIT"
	git -C "$metamod" checkout --quiet FETCH_HEAD
} >&2 || die "fetching Metamod:Source $METAMOD_COMMIT failed"

for bits in 32 64; do
	build="$root/build-release-plugin-$bits"
	{
		cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release \
			-DCMAKE_C_FLAGS="-m$bits" -DCMAKE_CXX_FLAGS="-m$bits" \
			-DGDR_BUILD_CLI=OFF -DGDR_BUILD_PLUGIN=ON -DMMS_PATH="$metamod"
		cmake --build "$build" --target gamedata_recipes_mm --parallel
		cmake --install "$build" --component plugin --strip --prefix "$staging"
	} >&2 || die "the $bits-bit build failed"
done

expected="$(printf '%s\n' addons/gamedata_recipes/THIRD-PARTY-NOTICES.txt \
	addons/gamedata_recipes/bin/gamedata_recipes_mm.x64.so addons/gamedata_recipes/bin/gamedata_recipes_mm_i486.so \
	addons/metamod/gamedata_recipes.vdf)"
installed="$(cd "$staging" && find . -type f | sed 's|^\./||' | LC_ALL=C sort)"
[[ "$installed" == "$expected" ]] || die "the plugin installs other files than expected:"$'\n'"$installed"
[[ -s "$staging/addons/gamedata_recipes/THIRD-PARTY-NOTICES.txt" ]] || die "THIRD-PARTY-NOTICES.txt is empty"

version="$(<"$root/build-release-plugin-64/VERSION")"
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "the project version is not X.Y.Z: \"$version\""

mkdir -p "$out_dir"
tar -czf "$out_dir/gamedata_recipes_mm-$version-linux.tar.gz" -C "$staging" \
	--sort=name --owner=0 --group=0 --numeric-owner addons
echo "$version"
