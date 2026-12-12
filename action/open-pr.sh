#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Commits the gamedata files run-check.sh checked (listed in <checked-files>)
# that gamedata-check changed in the git checkout the current directory is
# in (from anywhere inside it) onto <pr-branch>, made anew from the
# checked-out branch, force-pushes it and opens the pull request or updates
# the open one. Without changes nothing is pushed and an open pull request is
# closed, with its branch: the checked-out branch holds the values of this
# build already (after a rollback of the game, or a fix by hand), so whatever
# the pull request holds would now be wrong. A pull request closed by hand
# stays closed: no new one is opened while its branch still holds the head
# it was closed with and would get the same files again. The checkout is
# switched back to where it was at the end. A checked file that git does not
# track is reported and left out: it is no file of the repository the pull
# request could change.
#
#   open-pr.sh <pr-branch> <build> <report> <checked-files>
#
# <build> names the server build in the title, the commit and the comment
# that closes a pull request (fetch-server.sh's step output "build"). Pull
# requests are found by their branch, not their title. The description of
# the pull request is the report, cut at a line to fit GitHub's limit when it
# is longer, with a pointer to the job summary.
#
# Needs GH_TOKEN, GITHUB_REF and GITHUB_REF_NAME (set in GitHub Actions). Sets
# the step outputs "changed" (true or false) and "pull-request" (its URL).
set -euo pipefail
# shellcheck source=lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

# GitHub refuses a pull request description longer than that, in characters.
readonly BODY_LIMIT=65536

# The URL of the open pull request from <pr-branch> into <base>, if any. A
# fork's branch of the same name is no business of the action: only pull
# requests from this repository count.
find_open_pull_request() {
	local pr_branch="$1" base="$2"
	gh pr list --head "$pr_branch" --base "$base" --state open --json url,isCrossRepository \
		--jq '[.[] | select(.isCrossRepository | not)][0].url // empty'
}

# The URL of a pull request from <pr-branch> into <base> of this repository
# that was closed without merging while its head was <commit>, if any: closed
# by hand, its values were declined, and the same values must not come back
# as a new pull request.
find_declined_pull_request() {
	local pr_branch="$1" base="$2" commit="$3"
	[[ "$commit" =~ ^[0-9a-f]{40}$ ]] || die "not a commit ID: \"$commit\""
	gh pr list --head "$pr_branch" --base "$base" --state closed --json url,state,isCrossRepository,headRefOid \
		--jq "[.[] | select((.isCrossRepository | not) and .state == \"CLOSED\" and .headRefOid == \"$commit\")][0].url // empty"
}

# Exit status 2 of ls-remote --exit-code means no such branch; any other
# failure is one of git or the remote and must not pass for a missing branch.
remote_branch_exists() {
	local status=0
	git ls-remote --exit-code --heads origin "refs/heads/$1" >/dev/null || status=$?
	case "$status" in
	0) return 0 ;;
	2) return 1 ;;
	*) die "git ls-remote could not read the branches of origin" ;;
	esac
}

# The files of the list that differ from the index; untracked ones are
# reported. The paths are taken literally, not as patterns.
changed_checked_files() {
	local list="$1" path status checked=()
	mapfile -d '' -t checked <"$list" || die "cannot read the list of checked files $list"
	for path in "${checked[@]}"; do
		if ! git --literal-pathspecs ls-files --error-unmatch -- "$path" >/dev/null 2>&1; then
			echo "::warning::$path is not tracked by git, so its computed values are not committed" >&2
			continue
		fi
		status=0
		git --literal-pathspecs diff --quiet -- "$path" || status=$?
		case "$status" in
		0) ;;
		1) printf '%s\0' "$path" ;;
		*) die "git diff could not compare $path" ;;
		esac
	done
}

# The description of the pull request: the report and a footer, the report
# cut after its last line that fits when both are too long, with a code
# block it was cut in closed and a note where the whole report is.
pull_request_body() {
	local report_text footer note room
	report_text="$(<"$1")"
	footer=$'\n\n---\n''Opened by [mm-gamedata-recipes](https://github.com/etf2l/mm-gamedata-recipes); this branch is rewritten on every run.'
	if ((${#report_text} + ${#footer} <= BODY_LIMIT)); then
		printf '%s%s' "$report_text" "$footer"
		return
	fi
	note=$'\n\n''The report is cut here to fit the limit of a pull request description; the whole report is in the job summary'
	if [[ -n "${GITHUB_SERVER_URL:-}" && -n "${GITHUB_REPOSITORY:-}" && -n "${GITHUB_RUN_ID:-}" ]]; then
		note+=" of $GITHUB_SERVER_URL/$GITHUB_REPOSITORY/actions/runs/$GITHUB_RUN_ID"
	fi
	note+="."
	# Room for the closing of a code block as well.
	room=$((BODY_LIMIT - ${#footer} - ${#note} - 4))
	report_text="${report_text:0:room}"
	report_text="${report_text%$'\n'*}"
	if (($(grep -c '^```' <<<"$report_text" || true) % 2 == 1)); then
		report_text+=$'\n```'
	fi
	printf '%s%s%s' "$report_text" "$note" "$footer"
}

[[ $# -eq 4 ]] || die "usage: open-pr.sh <pr-branch> <build> <report> <checked-files>"
pr_branch="$1" build="$2" report="$(absolute_path "$3")" checked_files="$(absolute_path "$4")"
[[ -n "$build" ]] || die "no build to name the pull request by"
[[ "${GITHUB_REF:-}" == refs/heads/* ]] || die "the workflow must run on a branch to open a pull request against it, not on ${GITHUB_REF:-an unknown ref}"
base="$GITHUB_REF_NAME"
[[ "$pr_branch" != "$base" ]] || die "pr-branch must differ from the branch the workflow runs on ($base)"
toplevel="$(git rev-parse --show-toplevel)" || die "$PWD is not in a git checkout"
cd "$toplevel"

mapfile -d '' -t changed_gamedata < <(changed_checked_files "$checked_files")
wait "$!" || exit 1

if [[ ${#changed_gamedata[@]} -eq 0 ]]; then
	echo "No gamedata file changed."
	set_output changed false
	stale_pr="$(find_open_pull_request "$pr_branch" "$base")"
	if [[ -n "$stale_pr" ]]; then
		gh pr close "$stale_pr" --delete-branch \
			--comment "$base already holds the values of TF2 $build, so this pull request has nothing left to merge."
		echo "Closed $stale_pr: $base already holds these values."
	fi
	exit 0
fi
set_output changed true

title="Update gamedata for TF2 $build"
# The job's later steps get the checkout they had before, not the pull
# request's branch, whether this script succeeds or fails.
if checked_out_branch="$(git symbolic-ref -q --short HEAD)"; then
	return_to=("$checked_out_branch")
else
	return_to=(--detach "$(git rev-parse HEAD)")
fi
switch_back() {
	git switch -q "${return_to[@]}" || die "could not switch back to ${return_to[*]}"
}
trap switch_back EXIT
git switch -q -C "$pr_branch"
git --literal-pathspecs add -- "${changed_gamedata[@]}"
git -c user.name="github-actions[bot]" -c user.email="41898282+github-actions[bot]@users.noreply.github.com" \
	commit -q -m "$title" -m "Computed by etf2l/mm-gamedata-recipes from the public TF2 dedicated server."

# Re-pushing the same files every run would only churn the pull request.
remote_commit=""
remote_tree=""
if remote_branch_exists "$pr_branch"; then
	git fetch -q --depth=1 origin "refs/heads/$pr_branch"
	remote_commit="$(git rev-parse FETCH_HEAD)"
	remote_tree="$(git rev-parse 'FETCH_HEAD^{tree}')"
fi
branch_holds_changes=false
[[ "$remote_tree" == "$(git rev-parse 'HEAD^{tree}')" ]] && branch_holds_changes=true
if [[ "$branch_holds_changes" == true ]]; then
	echo "$pr_branch already holds these changes."
else
	git push -q --force origin "HEAD:refs/heads/$pr_branch"
fi

body="$(pull_request_body "$report")"
open_pr="$(find_open_pull_request "$pr_branch" "$base")"
if [[ -z "$open_pr" && "$branch_holds_changes" == true ]]; then
	declined_pr="$(find_declined_pull_request "$pr_branch" "$base" "$remote_commit")"
	if [[ -n "$declined_pr" ]]; then
		echo "$declined_pr, closed unmerged, holds these changes: no new pull request until the values change."
		exit 0
	fi
fi
if [[ -n "$open_pr" ]]; then
	gh pr edit "$open_pr" --title "$title" --body "$body" >/dev/null
	echo "Updated $open_pr"
else
	open_pr="$(gh pr create --head "$pr_branch" --base "$base" --title "$title" --body "$body")"
	echo "Opened $open_pr"
fi
set_output pull-request "$open_pr"
