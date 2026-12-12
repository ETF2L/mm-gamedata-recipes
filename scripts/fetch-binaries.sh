#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Downloads the binaries gamedata-check and gamedata-windows read, for Linux
# and Windows, 32-bit and 64-bit, from the public branch of the TF2
# dedicated server (app 232250, depots 232256 and 232255), anonymously, with
# DepotDownloader, and verifies them. Both systems come from the same build,
# which gamedata-windows needs. The current build comes with its
# tf/steam.inf, which names its version.
#
#   fetch-binaries.sh <server-dir> [<depotdownloader-dir>]
#
# <depotdownloader-dir> is where DepotDownloader is installed when it is not
# there yet (default: <server-dir>/.depotdownloader).
#
# An older build, to test recipes against, needs the manifest of each depot
# (from https://steamdb.info/depot/232256/manifests/ and .../232255/..., of
# the same date) and a Steam account, since Steam serves old manifests to
# no anonymous user:
#
#   LINUX_MANIFEST=<id> WINDOWS_MANIFEST=<id> STEAM_USER=<name> \
#       fetch-binaries.sh <server-dir> [<depotdownloader-dir>]
#
# DepotDownloader then asks for the password and the Steam Guard code. The
# download itself is action/fetch-server.sh's, which the GitHub Action runs.
set -euo pipefail

die() {
	echo "fetch-binaries.sh: $*" >&2
	exit 1
}

(($# >= 1 && $# <= 2)) || die "usage: fetch-binaries.sh <server-dir> [<depotdownloader-dir>]"
readonly server_dir="$1"
readonly dd_dir="${2:-$server_dir/.depotdownloader}"
scripts_dir="$(dirname "${BASH_SOURCE[0]}")"
readonly scripts_dir

manifests=()
if [[ -n "${LINUX_MANIFEST:-}" || -n "${WINDOWS_MANIFEST:-}" ]]; then
	[[ -n "${LINUX_MANIFEST:-}" && -n "${WINDOWS_MANIFEST:-}" && -n "${STEAM_USER:-}" ]] \
		|| die "an older build needs LINUX_MANIFEST, WINDOWS_MANIFEST and STEAM_USER"
	manifests=("$LINUX_MANIFEST" "$WINDOWS_MANIFEST")
fi
mkdir -p "$server_dir"
"$scripts_dir/../action/fetch-server.sh" download "$dd_dir" "$server_dir" "${manifests[@]}"
echo "$server_dir"
