# GitHub Action

The action `etf2l/mm-gamedata-recipes` keeps the gamedata files of a repository in step with the current TF2 build. It
downloads the public TF2 dedicated server, runs [`gamedata-check`](gamedata-check.md) on every gamedata file that has
recipes, and then either opens a pull request with the new values or fails a check.

**On this page**

- [Quick start](#quick-start)
- [What a run does](#what-a-run-does)
- [Update mode](#update-mode)
- [Check mode](#check-mode)
- [The report](#the-report)
- [Inputs](#inputs)
- [Outputs](#outputs)
- [Requirements](#requirements)
- [Letting your checks run on the action's pull requests](#letting-your-checks-run-on-the-actions-pull-requests)
- [Versions and verification](#versions-and-verification)
- [Caching](#caching)
- [Examples](#examples)

## Quick start

1. Put each recipe file next to its gamedata file in the repository: `gamedata/mystats.games.txt` and
   `gamedata/mystats.games.recipes.toml`. See [Recipe files](recipes.md).
2. Copy [`examples/gamedata-update.yml`](../examples/gamedata-update.yml) to `.github/workflows/gamedata.yml`.
3. Turn on **Settings > Actions > General > Workflow permissions > Allow GitHub Actions to create and approve pull
   requests**.

The example workflow looks for updates every six hours and checks every push to `main` and every pull request.

## What a run does

1. Checks that the runner is x86_64 Linux with `bash`, `git`, `gh`, `curl`, `unzip` and `tar`.
2. Downloads the `gamedata-check` archive of the release you pinned the action to, verifies its build provenance and
   unpacks it.
3. Asks Steam for the current manifest IDs of depot 232256 and depot 232255, the Linux and the Windows files of the
   TF2 dedicated server. Both together name the build: `depot 232256 manifest <linux>, depot 232255 manifest
   <windows>` in the report, the pull request and the comment that closes one.
4. Downloads the eight server binaries of those manifests (four for Linux, four for Windows, which
   [Windows recipes](windows-recipes.md) are computed from) with
   [DepotDownloader](https://github.com/SteamRE/DepotDownloader), anonymously, unless they are in the cache already,
   and checks that all eight are there and are ELF and PE files.
5. Finds every `<name>.recipes.toml` that git tracks and runs `gamedata-check` on the `<name>.txt` next to it.
6. Writes the [report](#the-report) to the job summary.
7. In update mode: opens or updates the pull request.
8. Fails the job if a recipe failed or a value differs. In update mode the only values left to differ are keys
   without platform sections, which are [never written](recipes.md#tables-and-names).

## Update mode

`mode: update` is the default. It writes the computed values and keeps **one** pull request open with them.

**One branch, one pull request.** Every run builds the branch `gamedata-recipes/update` anew from the branch the
workflow runs on, commits the changed gamedata files to it and force-pushes it when its content changed. If a pull request from that branch is
open, its title and description are updated; otherwise a new one is opened. You never get a pile of pull requests,
only one that is always current.

**What gets committed.** Only the gamedata files the action checked and changed. Recipe files and everything else stay
as they are. A gamedata file that git does not track gets a warning in the log and is left out of the commit.

**Windows values** of recipes with [Windows tables](windows-recipes.md) are updated in the same run and the same
pull request: signatures that no longer match are replaced, offsets and patch places corrected, and values a recipe
computes but the file lacks are added. They are computed from the Windows binaries with the Linux ones as the guide,
so both depots must be of the same build. Steam publishes them together; if a run catches them apart, its Windows
recipes fail and the next run sets it right.

**Keys without platform sections are never written.** Such a key holds one value for every platform, Windows
included. When it differs from the current build, the job fails, and the report says so, so that someone changes it
by hand. The other values still go into the pull request.

**The pull request** is titled `Update gamedata for TF2 depot 232256 manifest <linux>, depot 232255 manifest
<windows>`, and so is its commit. Its description is the report, followed by a footer saying that the branch is
rewritten on every run. The action finds its pull request by the branch, `pr-branch`, not by the title, so a new
build updates the open pull request and its title.
The commit is authored by `github-actions[bot]`.

**When nothing changed.** If no gamedata file changed, nothing is pushed. If a pull request is still open, the action
closes it with a comment and deletes its branch. This happens when the branch the workflow runs on already has the
right values, for
example after the game was rolled back or someone fixed the numbers by hand, so the pull request's values would now
be wrong.

**When a recipe failed.** The job fails, and the job summary lists the failed values first, so you can see what
needs a look by hand. A value `skipped` for want of a binary counts as failed in the action.

Failed values are never written. The values that could be computed still go into the pull request, whose description
starts with the same report. If no value changed, there is no pull request, and an open one is closed as described
above, even though its values may now be the ones that fail.

**After the run** the job's checkout is back on the branch or commit it was on before, without the computed values.
Later steps of the job see the repository as it was.

### Declining an update

To turn down a pull request without having it come back on the next run: **close it and keep its branch.**

As long as the branch still holds the same commit and the next run would produce the same files, the action opens no
new pull request. When the values change again, or a new commit lands on the branch the workflow runs on (any commit, since the
whole tree is compared), a new pull request
appears.

To have the declined pull request come back on the next run, delete its branch as well.

## Check mode

`mode: check` writes nothing. It fails the job when a value differs from the current build or a recipe fails. Use it
on pushes and pull requests:

```yaml
- uses: etf2l/mm-gamedata-recipes@v1
  with:
    mode: check
```

Check mode needs only `contents: read`.

## The report

Both modes write a Markdown report to the job summary. In update mode it is also the pull request's description. It
has one section per gamedata file with its counts and every line that is not `ok`. Files with failed or skipped values
come first:

````markdown
## Gamedata recipes

Computed from the public TF2 dedicated server, depot 232256 manifest 9005275068547457276, depot 232255 manifest 6319644510296542636.

> [!WARNING]
> Recipes failed or were skipped on this build: their values were left as they are and need a look by hand.

### `gamedata/tf2.rue.txt`: 1 failed, 0 skipped, 0 differ, 2 written, 1 ok

```
failed   linux    tf       MemPatches/CTFPlayer::GetLoadoutItem::nopnop: at 128h: the verify bytes are not there (byte 0 differs)
written  linux    tf       MemPatches/CEconItemSystem::ReloadWhitelist::nopMsg: 216h -> 19bh
written  linux    tf       MemPatches/CEconItemSystem::ReloadWhitelist::nopWarning: 2DFh -> 227h
```

### `gamedata/sourcetvmanager.games.txt`: 0 failed, 0 skipped, 0 differ, 0 written, 36 ok
````

A pull request description can hold at most 65536 characters. A longer report is cut after its last line that fits,
with a note that points to the job summary, which always has the whole report.

## Inputs

| Input | Default | Meaning |
|---|---|---|
| `mode` | `update` | `update` writes the values and opens or updates a pull request. `check` only compares |
| `files` | all | Shell patterns, one per line, matched against the gamedata files' paths relative to the repository root, without a leading `./`. Only matching files are checked. A `*` also matches `/` |
| `token` | `github.token` | Token for downloading and verifying `gamedata-check` and for opening the pull request |
| `pr-branch` | `gamedata-recipes/update` | The branch of the pull request. It is rewritten on every run, so do not use it for anything else |

Patterns in `files` are matched against the gamedata file's path, not the recipe file's:

```yaml
with:
  files: |
    gamedata/sourcetvmanager.games.txt
    addons/sourcemod/gamedata/*.txt
```

## Outputs

| Output | Meaning |
|---|---|
| `manifest` | The manifest ID of depot 232256 (Linux) the values were computed from. With `windows-manifest` it names the build in the report and the pull request's title |
| `windows-manifest` | The manifest ID of depot 232255 (Windows) the Windows values were computed from |
| `result` | `ok`, `differs` or `failed`. In update mode, written values count as `ok`, so `differs` there means a key without platform sections differs |
| `changed` | Update mode: `true` when a gamedata file changed, `false` otherwise |
| `pull-request` | Update mode: the URL of the pull request that was opened or updated. Empty when none was, including when an unchanged update was [declined](#declining-an-update) |

## Requirements

- **Runner.** x86_64 Linux with `bash`, `git`, `gh`, `curl`, `unzip` and `tar`. GitHub's `ubuntu-latest` has all of
  them. A self-hosted runner needs them installed. Other runners are refused in the first step.
- **Checkout.** Run `actions/checkout` before the action. The action works on that checkout, and update mode pushes
  with the credentials `actions/checkout` stores, so do not set `persist-credentials: false` there.
- **Permissions.** Update mode needs `contents: write` and `pull-requests: write`. Check mode needs `contents: read`.
- **Repository setting.** For update mode with the default token, turn on **Settings > Actions > General > Workflow
  permissions > Allow GitHub Actions to create and approve pull requests**.
- **A branch.** Update mode must run on a branch (a push, schedule or manual run), not on a tag or a pull request
  merge ref. `pr-branch` must differ from that branch.
- **One update at a time.** Put update jobs in a `concurrency` group, so that a scheduled run and a manual run never
  rewrite the pull request branch at the same time.

## Letting your checks run on the action's pull requests

GitHub does not start workflows for pushes and pull requests made with the default `GITHUB_TOKEN`. So with the
default token, your CI does not run on the action's pull request.

To change that, use a personal access token or a GitHub App token. Pass it both to `actions/checkout`, which is what
the push uses, and to the action:

```yaml
steps:
  - uses: actions/checkout@v7
    with:
      token: ${{ secrets.GAMEDATA_TOKEN }}
  - uses: etf2l/mm-gamedata-recipes@v1
    with:
      token: ${{ secrets.GAMEDATA_TOKEN }}
```

The token needs write access to the repository's contents and pull requests.

## Versions and verification

Pin the action to a release:

| Reference | Meaning |
|---|---|
| `etf2l/mm-gamedata-recipes@v1` | The latest 1.x release. Recommended |
| `etf2l/mm-gamedata-recipes@v1.2.3` | Exactly release 1.2.3 |
| `etf2l/mm-gamedata-recipes@<commit-sha> # v1.2.3` | Pinned to the commit of release 1.2.3 |

The action resolves its reference to a commit and downloads the `gamedata-check` archive attached to the `vX.Y.Z`
release at that commit. Before unpacking it, the action verifies the archive's build provenance attestation: it must
have been built by this repository's release workflow, for that tag, on a GitHub-hosted runner.

A branch or a commit without a release fails, because there is no released binary to download.

## Caching

The action caches DepotDownloader and the server binaries with `actions/cache/restore` and `actions/cache/save`. The binaries are cached per pair of
manifests, so each TF2 build is downloaded once.

The cache is saved right after the download, before `gamedata-check` runs. Runs right after a game update are the ones
most likely to fail, and their downloads are the ones most worth keeping.

## Examples

### Update on a schedule, check pushes and pull requests

The recommended setup, also in [`examples/gamedata-update.yml`](../examples/gamedata-update.yml):

```yaml
name: Gamedata

on:
  schedule:
    - cron: "17 */6 * * *"
  workflow_dispatch:
  push:
    branches: [main]
  pull_request:

jobs:
  update:
    if: github.event_name == 'schedule' || github.event_name == 'workflow_dispatch'
    runs-on: ubuntu-latest
    # One update at a time: they all rewrite the same pull request branch.
    concurrency:
      group: gamedata-recipes-update
      cancel-in-progress: false
    permissions:
      contents: write
      pull-requests: write
    steps:
      - uses: actions/checkout@v7
      - uses: etf2l/mm-gamedata-recipes@v1

  check:
    if: github.event_name == 'push' || github.event_name == 'pull_request'
    runs-on: ubuntu-latest
    permissions:
      contents: read
    steps:
      - uses: actions/checkout@v7
      - uses: etf2l/mm-gamedata-recipes@v1
        with:
          mode: check
```

### Only check, never write

For a repository where you prefer to update the values yourself, run check mode on a schedule as well. The job fails
when an update has moved a value:

```yaml
on:
  schedule:
    - cron: "17 */6 * * *"
  pull_request:

jobs:
  check:
    runs-on: ubuntu-latest
    permissions:
      contents: read
    steps:
      - uses: actions/checkout@v7
      - uses: etf2l/mm-gamedata-recipes@v1
        with:
          mode: check
```

### Several gamedata sets with separate pull requests

Give each set its own `files`, `pr-branch` and concurrency group:

```yaml
jobs:
  update-sourcetv:
    runs-on: ubuntu-latest
    concurrency:
      group: gamedata-update-sourcetv
      cancel-in-progress: false
    permissions:
      contents: write
      pull-requests: write
    steps:
      - uses: actions/checkout@v7
      - uses: etf2l/mm-gamedata-recipes@v1
        with:
          files: gamedata/sourcetvmanager.games.txt
          pr-branch: gamedata-recipes/sourcetv

  update-patches:
    runs-on: ubuntu-latest
    concurrency:
      group: gamedata-update-patches
      cancel-in-progress: false
    permissions:
      contents: write
      pull-requests: write
    steps:
      - uses: actions/checkout@v7
      - uses: etf2l/mm-gamedata-recipes@v1
        with:
          files: gamedata/tf2.rue.txt
          pr-branch: gamedata-recipes/patches
```

### React to the result

Give the action step an `id` to use its outputs in later steps:

```yaml
steps:
  - uses: actions/checkout@v7
  - id: gamedata
    uses: etf2l/mm-gamedata-recipes@v1
  - if: steps.gamedata.outputs.pull-request != ''
    env:
      PR: ${{ steps.gamedata.outputs.pull-request }}
      MANIFEST: ${{ steps.gamedata.outputs.manifest }}
    run: echo "TF2 build $MANIFEST moved some offsets, see $PR"
  - if: failure()
    run: echo "Recipes failed on the current build, see ${{ github.server_url }}/${{ github.repository }}/actions/runs/${{ github.run_id }}"
```

Replace the `echo` lines with whatever notifies your team, such as a chat webhook.

Error messages of the action and what to do about them are listed in
[Troubleshooting](troubleshooting.md#github-action).
