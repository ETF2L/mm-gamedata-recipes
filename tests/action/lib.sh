# shellcheck shell=bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# The checks of the tests of the action's scripts, plain bash. A test file
# defines test functions and ends with
#
#   run_test the_first_test
#   run_test the_second_test
#   finish
#
# Each test runs in a subshell of its own, in a new temporary directory
# ($work, also the current directory) that is removed afterwards; its first
# failed check prints what failed and ends it. finish exits non-zero when a
# test failed. git runs without the user's or the system's configuration.
set -euo pipefail

# The scripts under test, for the test files that source this one.
# shellcheck disable=SC2034
ACTION_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../action" && pwd)"

export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@example.com
export GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@example.com

failed_tests=0
current_test=""

check_failed() {
	echo "$current_test: $*" >&2
	exit 1
}

check_eq() {
	local actual="$1" expected="$2" what="$3"
	[[ "$actual" == "$expected" ]] || check_failed "$what: got"$'\n'"$actual"$'\n'"expected"$'\n'"$expected"
}

check_contains() {
	local text="$1" part="$2" what="$3"
	[[ "$text" == *"$part"* ]] || check_failed "$what: \"$part\" is not in"$'\n'"$text"
}

check_lacks() {
	local text="$1" part="$2" what="$3"
	[[ "$text" != *"$part"* ]] || check_failed "$what: \"$part\" is in"$'\n'"$text"
}

run_test() {
	current_test="$1"
	local status
	# Not as part of an || list, which would turn errexit off in the test.
	set +e
	(
		set -e
		work="$(mktemp -d)"
		trap 'rm -rf "$work"' EXIT
		cd "$work"
		"$current_test"
	)
	status=$?
	set -e
	if ((status != 0)); then
		failed_tests=$((failed_tests + 1))
		echo "FAILED $current_test" >&2
	else
		echo "ok     $current_test"
	fi
}

finish() {
	if ((failed_tests > 0)); then
		echo "$failed_tests test(s) failed" >&2
		exit 1
	fi
}
