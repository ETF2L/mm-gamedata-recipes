#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# The action's first step: fails unless the runner is x86_64 Linux with the
# tools the action needs and the mode is known, and sets the step outputs
# that name the paths in <work-dir> every later step uses:
#
#   work             <work-dir>
#   tool-dir         where gamedata-check is downloaded to
#   depotdownloader  where DepotDownloader is installed (cached)
#   server           where the server's binaries are downloaded to (cached)
#   report           the Markdown report of run-check.sh
#   checked-files    the list of the gamedata files run-check.sh checked
#
#   preflight.sh <mode> <work-dir>
set -euo pipefail
# shellcheck source=lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

[[ $# -eq 2 ]] || die "usage: preflight.sh <mode> <work-dir>"
mode="$1" work="$(absolute_path "$2")"

# gamedata-check and DepotDownloader are x86_64 Linux builds.
if [[ "$(uname -s)" != Linux || "$(uname -m)" != x86_64 ]]; then
	fail "The action runs on x86_64 Linux runners only, not on $(uname -s) $(uname -m)"
fi
for tool in gh curl unzip tar git; do
	command -v "$tool" >/dev/null || fail "The runner lacks $tool, which the action needs"
done
require_mode "$mode"

set_output work "$work"
set_output tool-dir "$work/tool"
set_output depotdownloader "$work/depotdownloader"
set_output server "$work/server"
set_output report "$work/report.md"
set_output checked-files "$work/checked-files"
