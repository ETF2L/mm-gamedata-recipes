#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Checks gamedata files against the binaries of several game builds, to see
# whether their recipes hold across updates: a recipe that computes a value
# on every build of the last years is likely to survive the next one.
#
#   check-builds.sh <builds-dir> <path/name.txt>...
#
# <builds-dir> holds one server folder per build (see fetch-binaries.sh).
# For each build and file it runs gamedata-check and prints the lines that
# are not "ok" or "skipped". A value that "differs" or is "missing" is fine
# here: the build has another value than the file, which is what an update
# does. So is a patch whose "verify" bytes are not there: the recipe found
# the place, and the file's bytes are those of another build. Any other
# "failed" is what to look for: the recipe could not compute the value on
# that build.
#
# GAMEDATA_CHECK names the tool (default: gamedata-check on the PATH).
# Exits 1 when a recipe failed on any build.
set -euo pipefail

(($# >= 2)) || { echo "usage: check-builds.sh <builds-dir> <path/name.txt>..." >&2; exit 2; }
readonly builds_dir="$1"
shift
readonly gamedata_check="${GAMEDATA_CHECK:-gamedata-check}"

failed=0
for build in "$builds_dir"/*/; do
	build="${build%/}"
	for gamedata in "$@"; do
		echo "== ${build##*/}: ${gamedata##*/}"
		if [[ ! -f "${gamedata%.txt}.recipes.toml" ]]; then
			echo "no recipes: nothing to check"
			continue
		fi
		lines="$("$gamedata_check" "$build" "$gamedata" 2>&1 || true)"
		grep -Ev '^(ok|skipped) |^$' <<<"$lines" || true
		if grep -qv 'verify bytes are not there' < <(grep -E '^failed |^gamedata-check: ' <<<"$lines"); then
			failed=1
		fi
	done
done
exit "$failed"
