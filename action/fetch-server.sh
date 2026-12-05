#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Fetches the four Linux binaries gamedata-check reads from the public branch
# of the TF2 dedicated server (app 232250, depot 232256), anonymously, with
# DepotDownloader.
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
#       prints the depot's current manifest ID (part of the cache key of a
#       build) and sets it as the step output "manifest"
#   fetch-server.sh download <depotdownloader-dir> <server-dir> <manifest>
#       downloads the binaries of that manifest into <server-dir> (bin/ and
#       tf/bin/) and verifies them
#   fetch-server.sh verify <server-dir>
#       fails unless every binary is in <server-dir> and is an ELF file
#
# manifest and download install DepotDownloader first when it is missing.
set -euo pipefail
# shellcheck source=lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

readonly APP=232250
readonly DEPOT=232256
readonly DD_VERSION=3.4.0
readonly DD_SHA256=a999dec66b4850fc961bd50366696d23c2d0fad7b18790e6a5647b2f19097a53
readonly DD_URL="https://github.com/SteamRE/DepotDownloader/releases/download/DepotDownloader_${DD_VERSION}/DepotDownloader-linux-x64.zip"
readonly BINARIES=(
	bin/engine_srv.so
	bin/linux64/engine_srv.so
	tf/bin/server_srv.so
	tf/bin/linux64/server_srv.so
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

current_manifest() {
	local dd_dir="$1"
	local work
	work="$(mktemp -d)"
	temp_paths+=("$work")
	"$dd_dir/DepotDownloader" -app "$APP" -depot "$DEPOT" -os linux -manifest-only -dir "$work" >&2 \
		|| die "DepotDownloader could not read the manifest of depot $DEPOT"
	local files=("$work"/manifest_"${DEPOT}"_*.txt)
	[[ -f "${files[0]}" ]] || die "DepotDownloader wrote no manifest of depot $DEPOT"
	local name="${files[0]##*/manifest_${DEPOT}_}"
	local manifest="${name%.txt}"
	[[ "$manifest" =~ ^[0-9]+$ ]] || die "the manifest ID of depot $DEPOT is not a number: \"$manifest\""
	set_output manifest "$manifest"
	echo "$manifest"
}

download() {
	local dd_dir="$1" server_dir="$2" manifest="$3"
	local filelist
	filelist="$(mktemp)"
	temp_paths+=("$filelist")
	printf '%s\n' "${BINARIES[@]}" >"$filelist"
	"$dd_dir/DepotDownloader" -app "$APP" -depot "$DEPOT" -manifest "$manifest" -os linux -filelist "$filelist" \
		-dir "$server_dir" >&2 || die "DepotDownloader could not download manifest $manifest of depot $DEPOT"
	rm -rf "$server_dir/.DepotDownloader"
	verify "$server_dir"
}

# Every binary must be there and be an ELF file: a cache restored only in
# part, or a download that left a file empty, must not reach gamedata-check,
# which would only skip the offsets of a missing binary.
verify() {
	local server_dir="$1" binary magic
	for binary in "${BINARIES[@]}"; do
		[[ -f "$server_dir/$binary" ]] || die "$server_dir lacks $binary"
		magic="$(head -c 4 "$server_dir/$binary" | od -An -tx1 | tr -d ' \n')"
		[[ "$magic" == 7f454c46 ]] || die "$server_dir/$binary is not an ELF file"
	done
}

readonly USAGE="usage: fetch-server.sh cache-keys | install <depotdownloader-dir> | manifest <depotdownloader-dir>
       | download <depotdownloader-dir> <server-dir> <manifest> | verify <server-dir>"

[[ $# -ge 1 ]] || die "$USAGE"
command="$1"
shift
case "$command" in
cache-keys)
	[[ $# -eq 0 ]] || die "$USAGE"
	set_output depotdownloader "$DD_VERSION-$DD_SHA256"
	set_output binaries "$(printf '%s\n' "${BINARIES[@]}" | sha256sum | cut -c1-16)"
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
	[[ $# -eq 3 ]] || die "$USAGE"
	[[ "$3" =~ ^[0-9]+$ ]] || die "the manifest ID is not a number: \"$3\""
	install_depotdownloader "$1"
	download "$1" "$2" "$3"
	;;
verify)
	[[ $# -eq 1 ]] || die "$USAGE"
	verify "$1"
	;;
*)
	die "unknown command \"$command\"; $USAGE"
	;;
esac
