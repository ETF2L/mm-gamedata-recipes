#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Tests of action/open-pr.sh, on a clone of a local bare repository as
# origin and with a stub gh on PATH that keeps the pull requests' state in
# files.
# shellcheck source=lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

readonly PR_BRANCH=gamedata-recipes/update
readonly PR_URL=https://github.com/owner/repo/pull/1
readonly BUILD="depot 232256 manifest 123, depot 232255 manifest 456"

# $work/origin.git with g/a.txt, g/b.txt (each with its recipes) and
# other.txt on main, cloned to $work/repo, and the stub gh in $work/bin. The
# stub answers "gh pr list" with the URL in $work/gh/open (the open pull
# request) or, for closed ones, with the URL of a declined pull request when
# the head asked for is the commit in $work/gh/declined-head; it logs every
# call to $work/gh/calls and the description of a created or edited pull
# request to $work/gh/body.
make_repos() {
	git init -q -b main "$work/seed"
	mkdir -p "$work/seed/g"
	local name
	for name in a b; do
		echo '"Games" {}' >"$work/seed/g/$name.txt"
		echo '# recipes' >"$work/seed/g/$name.recipes.toml"
	done
	echo 'other' >"$work/seed/other.txt"
	git -C "$work/seed" add .
	git -C "$work/seed" commit -q -m files
	git clone -q --bare "$work/seed" "$work/origin.git"
	git clone -q "file://$work/origin.git" "$work/repo"

	mkdir -p "$work/bin" "$work/gh"
	cat >"$work/bin/gh" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail
state="$(dirname "$0")/../gh"
echo "$*" >>"$state/calls"
option() {
	local name="$1"
	shift
	while (($# > 0)); do
		[[ "$1" == "$name" ]] && { echo "$2"; return; }
		shift
	done
}
case "$1 $2" in
"pr list")
	if [[ "$(option --state "$@")" == open ]]; then
		cat "$state/open" 2>/dev/null || true
	elif [[ -f "$state/declined-head" && "$(option --jq "$@")" == *"$(<"$state/declined-head")"* ]]; then
		echo https://github.com/owner/repo/pull/0
	fi
	;;
"pr create")
	option --body "$@" >"$state/body"
	echo https://github.com/owner/repo/pull/1 | tee "$state/open"
	;;
"pr edit")
	option --body "$@" >"$state/body"
	;;
"pr close")
	rm -f "$state/open"
	;;
*)
	echo "gh stub: unexpected call: $*" >&2
	exit 1
	;;
esac
STUB
	chmod +x "$work/bin/gh"

	echo '## Gamedata recipes' >"$work/report.md"
}

# What gamedata-check writes into the file.
write_value() {
	echo "// new value $2" >>"$work/repo/$1"
}

# Runs open-pr.sh in the repository with the checked files given; its
# output (stdout and stderr) is in $output, its exit code in $status, its
# step outputs in $work/outputs.
open_pr() {
	printf '%s\0' "$@" >"$work/checked-files"
	: >"$work/outputs"
	status=0
	output="$(cd "$work/repo" && PATH="$work/bin:$PATH" GH_TOKEN=token GITHUB_REF=refs/heads/main \
		GITHUB_REF_NAME=main GITHUB_OUTPUT="$work/outputs" \
		"$ACTION_DIR/open-pr.sh" "$PR_BRANCH" "$BUILD" "$work/report.md" "$work/checked-files" 2>&1)" || status=$?
}

# The files the pull request branch on origin changes against main.
branch_files() {
	git -C "$work/origin.git" diff --name-only main "$PR_BRANCH" | tr '\n' ' '
}

opens_a_pull_request_with_the_checked_files() {
	make_repos
	write_value g/a.txt 1
	# Changed, but not checked: it stays out.
	write_value g/b.txt 1
	echo 'changed' >>"$work/repo/other.txt"
	# Checked, but git does not track it: reported and left out.
	echo '"Games" {}' >"$work/repo/g/new.txt"
	open_pr g/a.txt g/new.txt
	check_eq "$status" 0 "exit code"
	check_eq "$(branch_files)" "g/a.txt " "files of the branch"
	check_contains "$(<"$work/gh/calls")" "pr create --head $PR_BRANCH --base main" "gh pr create"
	check_contains "$(<"$work/outputs")" "changed=true" "changed output"
	check_contains "$(<"$work/outputs")" "pull-request=$PR_URL" "pull-request output"
	check_contains "$output" "::warning::g/new.txt is not tracked by git" "untracked file"
	check_contains "$(<"$work/gh/body")" "## Gamedata recipes" "description"
	check_eq "$(git -C "$work/repo" symbolic-ref --short HEAD)" main "checkout afterwards"
	check_eq "$(git -C "$work/repo" status --porcelain -- g/b.txt other.txt | tr '\n' ' ')" " M g/b.txt  M other.txt " \
		"changes left in the checkout"
}

updates_the_open_pull_request() {
	make_repos
	write_value g/a.txt 1
	open_pr g/a.txt
	write_value g/a.txt 2
	open_pr g/a.txt
	check_eq "$status" 0 "exit code"
	check_contains "$(<"$work/gh/calls")" "pr edit $PR_URL --title Update gamedata for TF2 $BUILD" "gh pr edit"
	check_eq "$(git -C "$work/origin.git" log -1 --format=%s "$PR_BRANCH")" "Update gamedata for TF2 $BUILD" "commit subject"
	check_eq "$(grep -c '^pr create' "$work/gh/calls")" 1 "pull requests created"
	check_contains "$(git -C "$work/origin.git" show "$PR_BRANCH:g/a.txt")" "// new value 2" "the branch's new value"
}

closes_the_open_pull_request_without_changes() {
	make_repos
	write_value g/a.txt 1
	open_pr g/a.txt
	git -C "$work/repo" checkout -q -- g/a.txt
	open_pr g/a.txt g/b.txt
	check_eq "$status" 0 "exit code"
	check_contains "$(<"$work/gh/calls")" "pr close $PR_URL --delete-branch" "gh pr close"
	check_contains "$(<"$work/gh/calls")" "main already holds the values of TF2 $BUILD," "close comment"
	check_contains "$(<"$work/outputs")" "changed=false" "changed output"
	check_lacks "$(<"$work/outputs")" "pull-request=" "pull-request output"
}

does_not_reopen_a_declined_pull_request() {
	make_repos
	write_value g/a.txt 1
	open_pr g/a.txt
	# Closed by hand, its branch kept.
	rm "$work/gh/open"
	git -C "$work/origin.git" rev-parse "$PR_BRANCH" >"$work/gh/declined-head"
	local pushed
	pushed="$(<"$work/gh/declined-head")"
	# The next run computes the same value again.
	write_value g/a.txt 1
	open_pr g/a.txt
	check_eq "$status" 0 "exit code"
	check_contains "$output" "closed unmerged, holds these changes" "message"
	check_eq "$(grep -c '^pr create' "$work/gh/calls")" 1 "pull requests created"
	check_eq "$(git -C "$work/origin.git" rev-parse "$PR_BRANCH")" "$pushed" "the branch is not pushed again"
	# New values bring a new pull request.
	write_value g/a.txt 2
	open_pr g/a.txt
	check_eq "$(grep -c '^pr create' "$work/gh/calls")" 2 "pull requests created after a change"
}

cuts_a_description_over_the_limit() {
	make_repos
	{
		echo '## Gamedata recipes'
		local i
		for ((i = 0; i < 2000; i++)); do
			# shellcheck disable=SC2016 # the backticks are Markdown
			printf '\n### `g/%d.txt`\n\n```\nfailed   linux    tf       Name%d: a reason long enough to fill\n```\n' "$i" "$i"
		done
	} >"$work/report.md"
	write_value g/a.txt 1
	open_pr g/a.txt
	local body
	body="$(<"$work/gh/body")"
	((${#body} <= 65536)) || check_failed "the description has ${#body} characters"
	check_contains "$body" "The report is cut here" "note"
	check_contains "$body" "this branch is rewritten on every run." "footer"
	check_eq "$(($(grep -c '^```' <<<"$body") % 2))" 0 "code blocks closed"
}

run_test opens_a_pull_request_with_the_checked_files
run_test updates_the_open_pull_request
run_test closes_the_open_pull_request_without_changes
run_test does_not_reopen_a_declined_pull_request
run_test cuts_a_description_over_the_limit
finish
