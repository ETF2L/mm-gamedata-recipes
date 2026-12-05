# shellcheck shell=bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Shared by the action's scripts, which source it:
#
#   source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
#
# Kept to what bash 3.2 runs, since preflight.sh sources it before it knows
# the runner.

# Prints the message, prefixed with the script's name, on stderr and exits.
die() {
	local script="${0##*/}"
	echo "${script%.sh}: $*" >&2
	exit 1
}

# Prints the message as an error annotation of GitHub Actions, which shows
# it on the run's page, and exits: for what the action's user must fix.
fail() {
	echo "::error::$*"
	exit 1
}

# Sets the step output <name> to <value> in GitHub Actions; does nothing
# outside of them. The value must be a single line.
set_output() {
	local name="$1" value="$2"
	[[ "$value" != *$'\n'* ]] || die "the step output $name must be a single line"
	if [[ -n "${GITHUB_OUTPUT:-}" ]]; then
		echo "$name=$value" >>"$GITHUB_OUTPUT"
	fi
}

absolute_path() {
	if [[ "$1" == /* ]]; then
		echo "$1"
	else
		echo "$PWD/$1"
	fi
}

# Fails unless the mode is one of the action's: update writes the computed
# values and opens a pull request, check only compares.
require_mode() {
	case "$1" in
	update | check) ;;
	*) fail "mode must be update or check, not \"$1\"" ;;
	esac
}
