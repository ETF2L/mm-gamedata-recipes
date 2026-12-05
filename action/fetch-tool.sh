#!/usr/bin/env bash
# Copyright 2026 ETF2L Contributors, davenonymous
#
# Downloads the gamedata-check archive of the release the action is used at
# into <dir>, verifies its build provenance, unpacks it, prints the path of
# gamedata-check and sets it as the step output "path".
#
#   fetch-tool.sh <dir>
#
# The action's repository and ref are ACTION_REPOSITORY and ACTION_REF
# (github.action_repository and github.action_ref). The runner leaves them
# empty in some composite action steps; then they come from the folder the
# action was downloaded to (GITHUB_ACTION_PATH, .../_actions/<owner>/<repo>/
# <ref>), or, for an action used from a checkout of its repository
# (uses: ./), from that checkout's HEAD and GITHUB_REPOSITORY.
#
# The ref, a tag (v1, v1.2.3) or a full commit SHA, is resolved to its commit,
# and the release of the version tag vX.Y.Z at that commit is the one
# downloaded: releases exist for vX.Y.Z only, v1 is a tag moved to the latest
# v1.x.y once its release is complete. The file must carry a build provenance
# attestation of the repository's release workflow for that tag.
#
# Needs GH_TOKEN.
set -euo pipefail
# shellcheck source=lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

readonly RELEASE_WORKFLOW=.github/workflows/release.yml

[[ $# -eq 1 ]] || die "usage: fetch-tool.sh <dir>"
dir="$1"
[[ -n "${GITHUB_ACTION_PATH:-}" ]] || die "GITHUB_ACTION_PATH is not set; run this in the action"

if [[ -n "${ACTION_REPOSITORY:-}" && -n "${ACTION_REF:-}" ]]; then
	repo="$ACTION_REPOSITORY"
	ref="$ACTION_REF"
elif [[ "$GITHUB_ACTION_PATH" =~ /_actions/([^/]+)/([^/]+)/([^/]+)/?$ ]]; then
	repo="${BASH_REMATCH[1]}/${BASH_REMATCH[2]}"
	ref="${BASH_REMATCH[3]}"
elif ref="$(git -C "$GITHUB_ACTION_PATH" rev-parse -q --verify 'HEAD^{commit}' 2>/dev/null)"; then
	[[ -n "${GITHUB_REPOSITORY:-}" ]] || die "GITHUB_REPOSITORY is not set; run this in the action"
	repo="$GITHUB_REPOSITORY"
else
	die "cannot tell the repository and ref the action is used at from $GITHUB_ACTION_PATH"
fi
[[ "$repo" =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]] || die "\"$repo\" is not a repository name"
[[ "$ref" =~ ^[A-Za-z0-9_./-]+$ ]] || die "\"$ref\" is not a git ref"

# The name as the workflow wrote it may differ in case from the repository's
# (uses: etf2l/... for ETF2L/...), and the attestation's signer workflow is
# compared case-sensitively.
canonical_repo="$(gh api "repos/$repo" --jq .full_name)" || die "cannot look up the repository $repo"
[[ "$canonical_repo" =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]] \
	|| die "the repository $repo has no valid name: \"$canonical_repo\""
repo="$canonical_repo"

commit="$(gh api "repos/$repo/commits/$ref" --jq .sha)" || die "$repo has no tag or commit \"$ref\""
[[ "$commit" =~ ^[0-9a-f]{40}$ ]] || die "the commit of $ref in $repo is not a commit ID: \"$commit\""

version="$(gh api --paginate "repos/$repo/tags?per_page=100" --jq ".[] | select(.commit.sha == \"$commit\") | .name" \
	| { grep -E '^v[0-9]+\.[0-9]+\.[0-9]+$' || true; } | sort -V | tail -n 1)" \
	|| die "could not list the tags of $repo"
[[ -n "$version" ]] \
	|| die "no release tag vX.Y.Z of $repo is at commit $commit ($ref): use the action at a release, @v1, @v1.2.3 or that release's commit"

# The name scripts/build-release.sh gives the archive.
asset="gamedata-check-${version#v}-linux-x86_64.tar.gz"
mkdir -p "$dir"
gh release download "$version" --repo "$repo" --pattern "$asset" --dir "$dir" --clobber \
	|| die "release $version of $repo has no $asset"
if ! gh attestation verify "$dir/$asset" --repo "$repo" --signer-workflow "$repo/$RELEASE_WORKFLOW" \
	--source-ref "refs/tags/$version" --deny-self-hosted-runners >&2; then
	rm -f "$dir/$asset"
	die "$asset of release $version has no valid build provenance from $repo's $RELEASE_WORKFLOW"
fi
tar -xzf "$dir/$asset" -C "$dir" gamedata-check || die "$asset of release $version holds no gamedata-check"
echo "Using $asset of $repo release $version (commit $commit, ref $ref)" >&2
set_output path "$dir/gamedata-check"
echo "$dir/gamedata-check"
