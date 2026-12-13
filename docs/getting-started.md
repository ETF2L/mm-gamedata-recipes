# Getting started

This page walks through a realistic case from start to finish: you maintain a SourceMod extension whose gamedata file
holds a vtable index and a member offset, and you want those numbers to fix themselves after the next TF2 update.

By the end you will have a recipe file next to your gamedata file, a way to test it locally, and a workflow that opens
a pull request whenever Valve moves one of the numbers.

**On this page**

- [The starting point](#the-starting-point)
- [Step 1: Get gamedata-check](#step-1-get-gamedata-check)
- [Step 2: Get the server binaries](#step-2-get-the-server-binaries)
- [Step 3: Write a vtable recipe](#step-3-write-a-vtable-recipe)
- [Step 4: Write a member recipe](#step-4-write-a-member-recipe)
- [Step 5: Update the file](#step-5-update-the-file)
- [Step 6: Automate it](#step-6-automate-it)
- [Where to go next](#where-to-go-next)

## The starting point

Your extension ships `gamedata/mystats.games.txt`. It sends network messages to SourceTV clients, so it needs the
vtable index of `CNetChan::SendNetMsg` and the offset of `m_NetChannel` inside `CBaseClient`:

```
"Games"
{
	"tf"
	{
		"Offsets"
		{
			"CNetChan::SendNetMsg"
			{
				"windows"	"37"
				"linux"		"38"
			}
			"CBaseClient::m_NetChannel"
			{
				"windows"	"184"
				"linux"		"192"
			}
		}
	}
}
```

This tutorial computes the `linux` and `linux64` values. The Windows values are computed the same way once a
recipe has a `windows` table, see [Windows recipes](windows-recipes.md); without one they stay as they are.

## Step 1: Get gamedata-check

Every release of this project has a static `gamedata-check` binary for x86_64 Linux attached. Download it from the
[releases page](https://github.com/etf2l/mm-gamedata-recipes/releases) and put it on your `PATH`, as described in
[Installing gamedata-check](gamedata-check.md#installing). You can also build it yourself, see
[Contributing](../CONTRIBUTING.md#building).

## Step 2: Get the server binaries

`gamedata-check` reads up to four files of a TF2 dedicated server. It expects them where a server installation keeps
them:

```
<server-dir>/bin/engine_srv.so                 engine, 32-bit
<server-dir>/bin/linux64/engine_srv.so         engine, 64-bit
<server-dir>/tf/bin/server_srv.so              game, 32-bit
<server-dir>/tf/bin/linux64/server_srv.so      game, 64-bit
```

If you already run a TF2 server, point `gamedata-check` at its folder. Otherwise, either install a full server with
SteamCMD (several gigabytes):

```
steamcmd +force_install_dir ~/tf2-server +login anonymous +app_update 232250 +quit
```

or download just the four binaries with [DepotDownloader](https://github.com/SteamRE/DepotDownloader), which is what
the GitHub Action does:

```
cat > files.txt <<'EOF'
bin/engine_srv.so
bin/linux64/engine_srv.so
tf/bin/server_srv.so
tf/bin/linux64/server_srv.so
EOF
DepotDownloader -app 232250 -depot 232256 -os linux -filelist files.txt -dir ~/tf2-server
```

Both work without a Steam account. A missing binary is not an error: the values that need it are reported as
`skipped`.

## Step 3: Write a vtable recipe

Recipes live in a TOML file next to the gamedata file. The name is the gamedata file's name with `.txt` replaced by
`.recipes.toml`, so `mystats.games.txt` gets `mystats.games.recipes.toml`.

Each table in the recipe file is named exactly like an offset in the gamedata file. For a vtable index, the recipe
names the class whose vtable to read and the **mangled** name of the method. Find the mangled name in the binary's
symbol table:

```
$ nm ~/tf2-server/bin/engine_srv.so | grep 'CNetChan.*SendNetMsg'
0014a350 t _ZN8CNetChan10SendNetMsgER11INetMessagebb
```

Then write the recipe into `gamedata/mystats.games.recipes.toml`:

```toml
["CNetChan::SendNetMsg"]
library = "engine"
vtable  = "CNetChan"
method  = "_ZN8CNetChan10SendNetMsgER11INetMessagebb"
```

`library = "engine"` means the method lives in `engine_srv.so`. Use `"server"` for `server_srv.so`.

Run the check. The output has one line per value: status, platform, game section, name and details:

```
$ gamedata-check ~/tf2-server gamedata/mystats.games.txt
ok       linux    tf       CNetChan::SendNetMsg: 38
```

The value in the file matches what the binary says. There is no `linux64` line because the gamedata file has no
`linux64` value for this offset. Add one, and `gamedata-check` computes it as well.

## Step 4: Write a member recipe

Member offsets are not in the symbol table. They are encoded in the instructions that use them. A member recipe names
a function that reads the member and a regular expression that finds the number in that function's disassembly.

A getter is usually the best place to look. Print the disassembly of `CBaseClient::GetNetChannel`:

```
$ gamedata-check --disassemble ~/tf2-server engine linux _ZN11CBaseClient13GetNetChannelEv
bef70  push ebp
bef71  mov ebp, esp
bef73  mov eax, [ebp+0x8]
bef76  pop ebp
bef77  mov eax, [eax+0xc4]
bef7d  ret
```

The function loads `this` from the stack, then loads the member at `this + 0xc4` and returns it. A first attempt at a
recipe:

```toml
["CBaseClient::m_NetChannel"]
library  = "engine"
function = "_ZN11CBaseClient13GetNetChannelEv"
pattern  = '^mov eax, \[\w+\+(0x[0-9a-f]+)\]$'
```

The parentheses form the capture group: what they match is the value. Run the check:

```
$ gamedata-check ~/tf2-server gamedata/mystats.games.txt
ok       linux    tf       CNetChan::SendNetMsg: 38
failed   linux    tf       CBaseClient::m_NetChannel: pattern ^mov eax, \[\w+\+(0x[0-9a-f]+)\]$ matches 2 time(s) in _ZN11CBaseClient13GetNetChannelEv, once without "nth"
```

The pattern also matches `mov eax, [ebp+0x8]`, the load of the function's argument. A pattern must match exactly once
unless you say which match you mean. This strictness is deliberate: a pattern that matches in several places today may
pick the wrong one after an update.

Make the pattern more precise. The member load is the one directly before `ret`, and its base register is not `ebp`:

```toml
["CBaseClient::m_NetChannel"]
# GetNetChannel returns it.
library  = "engine"
function = "_ZN11CBaseClient13GetNetChannelEv"
pattern  = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

`[er]ax` lets the same pattern work for the 64-bit binary, where the function returns in `rax`. `\n` crosses into the
next instruction's line. Run the check again:

```
$ gamedata-check ~/tf2-server gamedata/mystats.games.txt
ok       linux    tf       CNetChan::SendNetMsg: 38
differs  linux    tf       CBaseClient::m_NetChannel: 192 -> 196
```

The recipe works, and it found a stale value: the file says 192, the binary says 196 (`0xc4`).

When another function shows the same member, add a second recipe that reads it there: write each table as
`[["CBaseClient::m_NetChannel"]]`, and the check fails when the two disagree instead of trusting one pattern. See
[Several recipes for one value](recipes.md#several-recipes-for-one-value).

[Disassembly and patterns](patterns.md) explains the listing format and how to write patterns that survive updates.

## Step 5: Update the file

`--write` puts the computed values into the gamedata file:

```
$ gamedata-check --write ~/tf2-server gamedata/mystats.games.txt
ok       linux    tf       CNetChan::SendNetMsg: 38
written  linux    tf       CBaseClient::m_NetChannel: 192 -> 196
```

Only the numbers change. Comments, indentation and the Windows values stay as they were. Each number keeps its
notation, so a value written as `0xc0` becomes `0xc4`, not `196`.

Commit both files:

```
git add gamedata/mystats.games.txt gamedata/mystats.games.recipes.toml
git commit -m "Compute the Linux gamedata offsets with recipes"
```

## Step 6: Automate it

Add `.github/workflows/gamedata.yml` to the repository:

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

Then turn on **Settings > Actions > General > Workflow permissions > Allow GitHub Actions to create and approve pull
requests**.

From now on:

- Every six hours, the `update` job checks the current TF2 build. If a value changed, it opens a pull request titled
  "Update gamedata for TF2 depot 232256 manifest ..., depot 232255 manifest ...". If a recipe stopped working, the
  job fails and its summary lists what needs a look; values that did change still go into the pull request.
- Every push to `main` and every pull request runs the `check` job, which fails when a value in the repository does
  not match the current build.

[GitHub Action](github-action.md) covers the details, including how to make your other checks run on the action's
pull requests.

## Where to go next

- [gamedata-utils](gamedata-utils.md#propose-the-recipes-a-file-still-lacks): `gamedata-utils propose` writes the
  recipes of steps 3 and 4 by itself for many values: vtable indices, and member offsets that a getter or setter
  named after the member shows.
- [Recipe files](recipes.md): every key, per-platform values, game sections and several recipes for one offset.
- [Memory patches and addresses](mempatches-and-addresses.md): SourceScramble patches and SourceMod address reads.
- [Metamod:Source plugin](plugin.md): compute the values on the server itself, at every start.
- [Troubleshooting](troubleshooting.md): what each error message means.
