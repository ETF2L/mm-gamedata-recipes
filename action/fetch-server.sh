#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Fetches the eight binaries gamedata-check reads from the public branch of
# the TF2 dedicated server (app 232250), anonymously, with DepotDownloader:
# the four Linux ones of depot 232256 and the four Windows ones of depot
# 232255, which the Windows tables of recipes are computed from, next to
# the Linux ones.
#
#   fetch-server.sh cache-keys
#       sets the step outputs "depotdownloader", the version and SHA-256 of
#       the DepotDownloader it installs (its cache key, so that a changed
#       download is never served from an old cache), and "binaries", a short
#       hash of the list of binaries it downloads (part of the cache key of a
#       build, so that a changed list is never served from an old cache)
#   fetch-server.sh install <depotdownloader-dir>
#       installs DepotDownloader into <depotdownloader-dir>
#   fetch-server.sh manifest <depotdownloader-dir>
#       sets the current manifest ID of the Linux depot as the step output
#       "manifest" and that of the Windows depot as "windows-manifest" (both
#       are part of the cache key of a build), and "build", the text that
#       names the build by both ("depot 232256 manifest <linux>, depot
#       232255 manifest <windows>"), which it prints
#   fetch-server.sh download <depotdownloader-dir> <server-dir> [<manifest> <windows-manifest>]
#       downloads the binaries of those manifests into <server-dir> (bin/
#       and tf/bin/) and verifies them; without manifests those of the
#       current build, and its tf/steam.inf (from depot 232250, which holds
#       the content of both systems; of an older build its manifest is not
#       known, so then it is left out). With STEAM_USER set, DepotDownloader
#       logs in as that Steam user (-remember-password), which older
#       manifests need
#   fetch-server.sh verify <server-dir>
#       fails unless every binary is in <server-dir> and is an ELF file
#       (Linux) or a PE file (Windows)
#
# manifest and download install DepotDownloader first when it is missing.
set -euo pipefail
# shellcheck source=lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

readonly APP=232250
readonly CONTENT_DEPOT=232250
readonly LINUX_DEPOT=232256
readonly WINDOWS_DEPOT=232255
readonly DD_VERSION=3.4.0
readonly DD_SHA256=a999dec66b4850fc961bd50366696d23c2d0fad7b18790e6a5647b2f19097a53
readonly DD_URL="https://github.com/SteamRE/DepotDownloader/releases/download/DepotDownloader_${DD_VERSION}/DepotDownloader-linux-x64.zip"
# The paths of the binaries in a server folder. server_binary_path in
# src/check.cpp knows the same layout; change both together.
readonly LINUX_BINARIES=(
	bin/engine_srv.so
	bin/linux64/engine_srv.so
	tf/bin/server_srv.so
	tf/bin/linux64/server_srv.so
)
readonly WINDOWS_BINARIES=(
	bin/engine.dll
	bin/x64/engine.dll
	tf/bin/server.dll
	tf/bin/x64/server.dll
)

# Temporary files and directories, removed however the script exits.
temp_paths=()
remove_temp_paths() {
	((${#temp_paths[@]} == 0)) || rm -rf -- "${temp_paths[@]}"
}
trap remove_temp_paths EXIT

# Unpacks next to the final place and moves DepotDownloader in last, so an
# interrupted install never leaves an executable half of it behind.
install_depotdownloader() {
	local dd_dir="$1"
	[[ -x "$dd_dir/DepotDownloader" ]] && return
	mkdir -p "$dd_dir"
	local staging
	staging="$(mktemp -d "$dd_dir/.install.XXXXXX")"
	temp_paths+=("$staging")
	curl -fsSL -o "$staging/dd.zip" "$DD_URL" || die "could not download DepotDownloader $DD_VERSION"
	echo "$DD_SHA256  $staging/dd.zip" | sha256sum -c --quiet - || die "DepotDownloader $DD_VERSION does not match its checksum"
	unzip -q "$staging/dd.zip" -d "$staging/unpacked" || die "could not unpack DepotDownloader $DD_VERSION"
	chmod +x "$staging/unpacked/DepotDownloader"
	mv -f "$staging/unpacked/LICENSE" "$dd_dir/LICENSE"
	mv -f "$staging/unpacked/DepotDownloader" "$dd_dir/DepotDownloader"
}

# depot_manifest <depotdownloader-dir> <depot> <os> <work-dir>: prints the
# depot's current manifest ID.
depot_manifest() {
	local dd_dir="$1" depot="$2" os="$3"
	# Called in a command substitution: its folder is under one the caller
	# made, which the caller's exit trap removes.
	local work="$4/$depot"
	mkdir -p "$work"
	"$dd_dir/DepotDownloader" -app "$APP" -depot "$depot" -os "$os" -manifest-only -dir "$work" >&2 \
		|| die "DepotDownloader could not read the manifest of depot $depot"
	local files=("$work"/manifest_"${depot}"_*.txt)
	[[ -f "${files[0]}" ]] || die "DepotDownloader wrote no manifest of depot $depot"
	local name="${files[0]##*/manifest_${depot}_}"
	local manifest="${name%.txt}"
	[[ "$manifest" =~ ^[0-9]+$ ]] || die "the manifest ID of depot $depot is not a number: \"$manifest\""
	echo "$manifest"
}

current_manifest() {
	local dd_dir="$1"
	local manifest windows_manifest work
	work="$(mktemp -d)"
	temp_paths+=("$work")
	manifest="$(depot_manifest "$dd_dir" "$LINUX_DEPOT" linux "$work")"
	windows_manifest="$(depot_manifest "$dd_dir" "$WINDOWS_DEPOT" windows "$work")"
	local build="depot $LINUX_DEPOT manifest $manifest, depot $WINDOWS_DEPOT manifest $windows_manifest"
	set_output manifest "$manifest"
	set_output windows-manifest "$windows_manifest"
	set_output build "$build"
	echo "$build"
}

# download_depot <depotdownloader-dir> <server-dir> <depot> <os> <manifest, or empty for the current one> <path>...
download_depot() {
	local dd_dir="$1" server_dir="$2" depot="$3" os="$4" manifest="$5"
	shift 5
	local filelist
	filelist="$(mktemp)"
	temp_paths+=("$filelist")
	printf '%s\n' "$@" >"$filelist"
	local options=()
	[[ -z "$manifest" ]] || options+=(-manifest "$manifest")
	[[ -z "${STEAM_USER:-}" ]] || options+=(-username "$STEAM_USER" -remember-password)
	"$dd_dir/DepotDownloader" -app "$APP" -depot "$depot" "${options[@]}" -os "$os" -filelist "$filelist" \
		-dir "$server_dir" >&2 || die "DepotDownloader could not download ${manifest:-the current manifest} of depot $depot"
}

# download <depotdownloader-dir> <server-dir> <manifest> <windows-manifest>:
# empty manifests stand for the current build.
download() {
	local dd_dir="$1" server_dir="$2" manifest="$3" windows_manifest="$4"
	download_depot "$dd_dir" "$server_dir" "$LINUX_DEPOT" linux "$manifest" "${LINUX_BINARIES[@]}"
	download_depot "$dd_dir" "$server_dir" "$WINDOWS_DEPOT" windows "$windows_manifest" "${WINDOWS_BINARIES[@]}"
	if [[ -z "$manifest" ]]; then
		download_depot "$dd_dir" "$server_dir" "$CONTENT_DEPOT" linux "" tf/steam.inf
		[[ -s "$server_dir/tf/steam.inf" ]] || die "depot $CONTENT_DEPOT did not have tf/steam.inf"
	fi
	rm -rf "$server_dir/.DepotDownloader"
	verify "$server_dir"
}

# Every binary must be there and be of its kind, an ELF or a PE file: a
# cache restored only in part, or a download that left a file empty, must
# not reach gamedata-check, which would only skip the values of a missing
# binary.
verify() {
	local server_dir="$1" binary magic
	for binary in "${LINUX_BINARIES[@]}"; do
		[[ -f "$server_dir/$binary" ]] || die "$server_dir lacks $binary"
		magic="$(head -c 4 "$server_dir/$binary" | od -An -tx1 | tr -d ' \n')"
		[[ "$magic" == 7f454c46 ]] || die "$server_dir/$binary is not an ELF file"
	done
	for binary in "${WINDOWS_BINARIES[@]}"; do
		[[ -f "$server_dir/$binary" ]] || die "$server_dir lacks $binary"
		magic="$(head -c 2 "$server_dir/$binary" | od -An -tx1 | tr -d ' \n')"
		[[ "$magic" == 4d5a ]] || die "$server_dir/$binary is not a PE file"
	done
}

readonly USAGE="usage: fetch-server.sh cache-keys | install <depotdownloader-dir> | manifest <depotdownloader-dir>
       | download <depotdownloader-dir> <server-dir> [<manifest> <windows-manifest>] | verify <server-dir>"

[[ $# -ge 1 ]] || die "$USAGE"
command="$1"
shift
case "$command" in
cache-keys)
	[[ $# -eq 0 ]] || die "$USAGE"
	set_output depotdownloader "$DD_VERSION-$DD_SHA256"
	set_output binaries "$(printf '%s\n' "${LINUX_BINARIES[@]}" "${WINDOWS_BINARIES[@]}" | sha256sum | cut -c1-16)"
	;;
install)
	[[ $# -eq 1 ]] || die "$USAGE"
	install_depotdownloader "$1"
	;;
manifest)
	[[ $# -eq 1 ]] || die "$USAGE"
	install_depotdownloader "$1"
	current_manifest "$1"
	;;
download)
	[[ $# -eq 2 || $# -eq 4 ]] || die "$USAGE"
	if [[ $# -eq 4 ]]; then
		[[ "$3" =~ ^[0-9]+$ ]] || die "the manifest ID is not a number: \"$3\""
		[[ "$4" =~ ^[0-9]+$ ]] || die "the Windows manifest ID is not a number: \"$4\""
	fi
	install_depotdownloader "$1"
	download "$1" "$2" "${3:-}" "${4:-}"
	;;
verify)
	[[ $# -eq 1 ]] || die "$USAGE"
	verify "$1"
	;;
*)
	die "unknown command \"$command\"; $USAGE"
	;;
esac
