#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Tests of action/run-check.sh, on a temporary git repository and with a
# stub gamedata-check that prints canned lines and exits with canned codes.
# shellcheck source=lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

# A repository in $work/repo with tracked gamedata files and their recipes,
# for each path given (g/a.txt gets g/a.recipes.toml), and a stub
# gamedata-check in $work/gamedata-check, which prints the lines and exits
# with the code given with can for the file, appends a line to it with
# --write, and logs its arguments to $work/calls.
make_repo() {
	git init -q -b main "$work/repo"
	local gamedata
	for gamedata in "$@"; do
		mkdir -p "$work/repo/$(dirname "$gamedata")"
		echo '"Games" {}' >"$work/repo/$gamedata"
		echo '# recipes' >"$work/repo/${gamedata%.txt}.recipes.toml"
	done
	git -C "$work/repo" add .
	git -C "$work/repo" commit -q -m files
	mkdir -p "$work/server" "$work/canned"
	cat >"$work/gamedata-check" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail
echo "$*" >>"$(dirname "$0")/calls"
gamedata="${*: -1}"
canned="$(dirname "$0")/canned/${gamedata//\//_}"
[[ "$1" == --write ]] && echo "// written" >>"$gamedata"
cat "$canned.lines"
exit "$(<"$canned.code")"
STUB
	chmod +x "$work/gamedata-check"
}

# The lines and exit code the stub gives for the gamedata file.
can() {
	local gamedata="$1" code="$2" lines="$3"
	echo "$code" >"$work/canned/${gamedata//\//_}.code"
	printf '%s\n' "$lines" >"$work/canned/${gamedata//\//_}.lines"
}

# Runs run-check.sh run from the repository with the mode; its stdout is in
# $output, its exit code in $status, its step outputs in $work/outputs.
run_check() {
	local mode="$1"
	status=0
	output="$(cd "$work/repo" && FILES="${FILES:-}" GITHUB_OUTPUT="$work/outputs" "$ACTION_DIR/run-check.sh" run "$mode" \
		"$work/gamedata-check" "$work/server" "depot 232256 manifest 123, depot 232255 manifest 456" "$work/report.md" \
		"$work/checked-files" 2>/dev/null)" || status=$?
}

reports_failed_files_first() {
	make_repo g/ok.txt g/differs.txt g/failed.txt
	can g/ok.txt 0 "ok       linux    tf       A: 1"
	can g/differs.txt 1 $'ok       linux    tf       B: 1\ndiffers  linux    tf       C: 2 -> 3'
	can g/failed.txt 2 "failed   linux    tf       D: no symbol"
	run_check check
	check_eq "$status" 0 "exit code"
	check_eq "${output##*$'\n'}" failed "result printed"
	check_contains "$(<"$work/outputs")" "result=failed" "result output"
	local report
	report="$(<"$work/report.md")"
	check_contains "$report" "Computed from the public TF2 dedicated server, depot 232256 manifest 123, depot 232255 manifest 456." "build"
	check_contains "$report" "> [!WARNING]" "warning"
	check_contains "$report" "### \`g/failed.txt\`: 1 failed, 0 skipped, 0 differ, 0 missing, 0 written, 0 ok" "failed counts"
	check_contains "$report" "### \`g/differs.txt\`: 0 failed, 0 skipped, 1 differ, 0 missing, 0 written, 1 ok" "differs counts"
	check_lacks "$report" "B: 1" "ok line"
	local headings
	headings="$(grep '^### ' "$work/report.md" | cut -d'`' -f2 | tr '\n' ' ')"
	check_eq "$headings" "g/failed.txt g/differs.txt g/ok.txt " "section order"
}

counts_skipped_as_failed() {
	make_repo g/a.txt g/b.txt
	can g/a.txt 0 "ok       linux    tf       A: 1"
	can g/b.txt 0 $'ok       linux    tf       B: 1\nskipped  linux64  tf       B: no engine binary for linux64'
	run_check check
	check_eq "${output##*$'\n'}" failed "result printed"
	local headings
	headings="$(grep '^### ' "$work/report.md" | cut -d'`' -f2 | tr '\n' ' ')"
	check_eq "$headings" "g/b.txt g/a.txt " "the skipped file's section first"
}

gives_the_worst_result() {
	make_repo g/a.txt g/b.txt
	can g/a.txt 0 "ok       linux    tf       A: 1"
	can g/b.txt 0 "ok       linux    tf       B: 1"
	run_check check
	check_eq "${output##*$'\n'}" ok "all ok"
	check_lacks "$(<"$work/report.md")" "[!WARNING]" "warning"
	can g/b.txt 1 "differs  linux    tf       B: 1 -> 2"
	run_check check
	check_eq "${output##*$'\n'}" differs "one differs"
}

lists_the_files_it_checked() {
	make_repo g/a.txt g/b.txt other/c.txt
	# An untracked recipe file does not count.
	echo '"Games" {}' >"$work/repo/g/untracked.txt"
	echo '# recipes' >"$work/repo/g/untracked.recipes.toml"
	can g/a.txt 0 "written  linux    tf       A: 1 -> 2"
	can g/b.txt 0 "ok       linux    tf       B: 1"
	FILES=$'g/*\n' run_check update
	check_eq "$status" 0 "exit code"
	check_eq "$(tr '\0' '\n' <"$work/checked-files")" $'g/a.txt\ng/b.txt' "checked files"
	check_contains "$(<"$work/outputs")" "checked-files=$work/checked-files" "checked-files output"
	check_eq "$(<"$work/calls")" "--write $work/server g/a.txt"$'\n'"--write $work/server g/b.txt" "calls"
}

fails_without_a_gamedata_file() {
	make_repo g/a.txt
	FILES="nothing/*" run_check check
	check_eq "$status" 1 "exit code"
}

gives_the_verdict() {
	local status
	"$ACTION_DIR/run-check.sh" verdict update ok >/dev/null
	"$ACTION_DIR/run-check.sh" verdict check ok >/dev/null
	status=0
	"$ACTION_DIR/run-check.sh" verdict update differs >/dev/null || status=$?
	check_eq "$status" 1 "update mode, keys of every platform differ"
	status=0
	"$ACTION_DIR/run-check.sh" verdict check differs >/dev/null || status=$?
	check_eq "$status" 1 "check mode, values differ"
	status=0
	"$ACTION_DIR/run-check.sh" verdict update failed >/dev/null || status=$?
	check_eq "$status" 1 "update mode, recipes failed"
	status=0
	"$ACTION_DIR/run-check.sh" verdict other ok >/dev/null || status=$?
	check_eq "$status" 1 "unknown mode"
}

run_test reports_failed_files_first
run_test counts_skipped_as_failed
run_test gives_the_worst_result
run_test lists_the_files_it_checked
run_test fails_without_a_gamedata_file
run_test gives_the_verdict
finish
