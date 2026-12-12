#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Checks the gamedata files of the git checkout the current directory is in
# (from anywhere inside it), and gives the action's verdict on the result.
#
#   run-check.sh run <update|check> <gamedata-check> <server-dir> <build> <report> <checked-files>
#
# Runs gamedata-check on the gamedata file next to every tracked
# <name>.recipes.toml, writes a Markdown report that names the server build
# the values come from by <build> (fetch-server.sh's step output "build") (appended to the job summary
# in GitHub Actions), and lists the gamedata files it checked in
# <checked-files>, relative to the repository's root, each followed by a NUL
# byte, for open-pr.sh to commit from. update writes the computed values into
# the files, check only compares. FILES, if set, holds shell patterns, one
# per line, matched against the path of each gamedata file relative to the
# repository's root, without a leading ./ (a * also matches /); only
# matching files are checked. The result (ok, differs or failed) is printed
# on stdout and set as the step output "result", the absolute path of
# <checked-files> as "checked-files". All eight binaries must be in
# <server-dir>: a value skipped for want of one counts as failed. A value
# that differs or is missing gives the result differs in check mode; in
# update mode it is written, and the result is differs only when a key
# without a platform differs: it holds the value of every platform and is
# never written.
#
#   run-check.sh verdict <update|check> <result>
#
# Fails when recipes failed or values differ.
set -euo pipefail
# shellcheck source=lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

readonly USAGE="usage: run-check.sh run <update|check> <gamedata-check> <server-dir> <build> <report> <checked-files>
       | verdict <update|check> <result>"

matches_patterns() {
	local path="$1" pattern
	[[ -z "${FILES:-}" ]] && return 0
	while IFS= read -r pattern; do
		[[ -z "$pattern" ]] && continue
		# shellcheck disable=SC2053 # the pattern is meant to glob
		[[ "$path" == $pattern ]] && return 0
	done <<<"$FILES"
	return 1
}

count_status() {
	grep -c "^$1 " <<<"$2" || true
}

run_check() {
	local mode="$1" tool="$2" server_dir="$3" build="$4" report="$5" checked_files="$6"
	require_mode "$mode"
	[[ -n "$build" ]] || die "no build to name the values by"
	local write_flag=()
	[[ "$mode" == update ]] && write_flag=(--write)
	[[ -x "$tool" ]] || die "gamedata-check is not at $tool"
	[[ -d "$server_dir" ]] || die "no server directory at $server_dir"
	tool="$(absolute_path "$tool")"
	server_dir="$(absolute_path "$server_dir")"
	report="$(absolute_path "$report")"
	checked_files="$(absolute_path "$checked_files")"

	# Paths are the repository's, whichever of its directories the job is in.
	local toplevel
	toplevel="$(git rev-parse --show-toplevel)" || die "$PWD is not in a git checkout"
	cd "$toplevel"

	local recipe_files=() gamedata_files=() recipes gamedata
	mapfile -d '' -t recipe_files < <(git ls-files -z -- '*.recipes.toml')
	wait "$!" || die "git ls-files could not list the recipe files"
	for recipes in "${recipe_files[@]}"; do
		gamedata="${recipes%.recipes.toml}.txt"
		matches_patterns "$gamedata" || continue
		[[ -f "$gamedata" ]] || die "$recipes has no gamedata file $gamedata next to it"
		gamedata_files+=("$gamedata")
	done
	[[ ${#gamedata_files[@]} -gt 0 ]] \
		|| die "found no gamedata file with recipes (*.recipes.toml next to <name>.txt) to check"
	printf '%s\0' "${gamedata_files[@]}" >"$checked_files"

	local failed_sections="" other_sections="" worst=0 output code notable counts section
	for gamedata in "${gamedata_files[@]}"; do
		code=0
		output="$("$tool" "${write_flag[@]}" "$server_dir" "$gamedata" 2>&1)" || code=$?
		echo "== $gamedata (exit $code)"
		echo "$output"
		((code < 2 && $(count_status skipped "$output") > 0)) && code=2
		((code > worst)) && worst=$code

		notable="$(grep -v '^ok ' <<<"$output" || true)"
		counts="$(count_status failed "$output") failed, $(count_status skipped "$output") skipped"
		counts+=", $(count_status differs "$output") differ, $(count_status missing "$output") missing"
		counts+=", $(count_status written "$output") written"
		counts+=", $(count_status ok "$output") ok"
		section="### \`$gamedata\`: $counts"$'\n'
		[[ -n "$notable" ]] && section+=$'\n```\n'"$notable"$'\n```\n'
		if ((code >= 2)); then
			failed_sections+="$section"$'\n'
		else
			other_sections+="$section"$'\n'
		fi
	done

	local result
	case "$worst" in
	0) result=ok ;;
	1) result=differs ;;
	*) result=failed ;;
	esac

	{
		echo "## Gamedata recipes"
		echo
		echo "Computed from the public TF2 dedicated server, $build."
		echo
		if [[ "$result" == failed ]]; then
			echo "> [!WARNING]"
			echo "> Recipes failed or were skipped on this build: their values were left as they are and need a look by hand."
			echo
		elif [[ "$result" == differs && "$mode" == update ]]; then
			echo "> [!WARNING]"
			echo "> Keys without a platform differ from this build. They hold the value of every platform, Windows included, so they are never written and need a look by hand."
			echo
		fi
		printf '%s%s' "$failed_sections" "$other_sections"
	} >"$report"
	if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
		cat "$report" >>"$GITHUB_STEP_SUMMARY"
	fi

	set_output result "$result"
	set_output checked-files "$checked_files"
	echo "$result"
}

verdict() {
	local mode="$1" result="$2"
	require_mode "$mode"
	case "$result" in
	ok | differs | failed) ;;
	*) die "unknown result \"$result\" (known: ok, differs, failed)" ;;
	esac
	if [[ "$result" == failed ]]; then
		fail "Recipes failed on this build, see the job summary"
	fi
	if [[ "$mode" == update && "$result" == differs ]]; then
		fail "Keys without a platform differ from this build and are never written, see the job summary"
	fi
	if [[ "$mode" == check && "$result" != ok ]]; then
		fail "The gamedata values differ from this build, see the job summary"
	fi
}

[[ $# -ge 1 ]] || die "$USAGE"
command="$1"
shift
case "$command" in
run)
	[[ $# -eq 6 ]] || die "$USAGE"
	run_check "$@"
	;;
verdict)
	[[ $# -eq 2 ]] || die "$USAGE"
	verdict "$@"
	;;
*)
	die "unknown command \"$command\"; $USAGE"
	;;
esac
