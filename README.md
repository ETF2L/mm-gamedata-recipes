# mm-gamedata-recipes

Keep the numbers and signatures in your SourceMod gamedata files correct after every Team Fortress 2 update, for
Linux and Windows, without opening a disassembler.

## Why this exists

SourceMod plugins and extensions find their way around the game server through gamedata files. Next to signatures,
these files hold plain numbers: vtable indices, offsets of class members, positions of instructions to patch. When
Valve ships an update, some of these numbers move, and the plugins that depend on them break until somebody loads the
new binaries into a disassembler, finds the right places again and copies the new numbers into the file.

The work is the same every time. You look for the same function, the same instruction and the same constant. This
project lets you write that search down once, as a **recipe**, and have a tool repeat it on every new build:

- A **vtable recipe** names a class and a method, and the base class whose part has the vtable when it is not the
  class's first. The index is read from the symbol table that ships with the Linux server binaries.
- A **member recipe** names a function and a regular expression over its disassembly. The number comes from a capture
  group of that expression.

The same member recipes also find the patch positions of [SourceScramble](https://github.com/nosoop/SMExt-SourceScramble)
`"MemPatches"` and the first `"read"` of SourceMod `"Addresses"`, and both kinds compute numbers in `"Keys"`.
Linux signatures need nothing from this project: SourceMod resolves `@symbol` signatures by itself.

The Windows binaries have no symbol table. A recipe with a `windows` table computes the Windows value all the same,
with the Linux binary of the same build as the guide: the byte signature of a function, a vtable index, an offset,
the place of a patch. See [Windows recipes](docs/windows-recipes.md).

## What you get

| Part | What it does | Who it is for |
|---|---|---|
| [`gamedata-check`](docs/gamedata-check.md) | Command line tool. Compares a gamedata file with what its recipes compute on a set of server binaries, or writes the computed values into the file. | Anyone writing or testing recipes |
| [`gamedata-utils`](docs/gamedata-utils.md) | Command line tool. The workbench for writing recipes: proposes the Linux and Windows recipes it can prove (vtable indices, getters, Windows signatures), finds the Windows counterpart of a Linux function, prints the listing patterns match and shows vtable indices on both systems. | Anyone writing recipes or adding Windows support to gamedata, by hand or with an AI model |
| [GitHub Action](docs/github-action.md) (`etf2l/mm-gamedata-recipes@v1`) | Downloads the current TF2 dedicated server for Linux and Windows, runs `gamedata-check` on your repository and opens a pull request with the new values, or fails a check when they are out of date. | Maintainers of plugins and extensions that ship gamedata |
| [Metamod:Source plugin](docs/plugin.md) (`gamedata_recipes_mm`) | Computes the values inside the running server at startup and hands them to SourceMod as gamedata overrides. Ships with every release. | Server operators who cannot wait for a fixed release |

Only Team Fortress 2 is supported. Values are computed for 32-bit and 64-bit servers on both systems: `linux` and
`linux64` from the Linux binaries alone, `windows` and `windows64` by [Windows recipes](docs/windows-recipes.md),
which need the Linux binaries of the same build next to the Windows ones. The plugin runs on Linux servers and
computes Linux values.

## A first look

Take a gamedata file `mygame.txt` with one offset:

```
"Games"
{
	"tf"
	{
		"Offsets"
		{
			"CBaseClient::m_NetChannel"
			{
				"windows"	"184"
				"linux"		"192"
			}
		}
	}
}
```

Put a recipe file `mygame.recipes.toml` next to it. It says: the offset is the displacement in the instruction of
`CBaseClient::GetNetChannel` that loads the member and is directly followed by `ret`:

```toml
["CBaseClient::m_NetChannel"]
library  = "engine"
function = "_ZN11CBaseClient13GetNetChannelEv"
pattern  = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

Run `gamedata-check` against the folder of a dedicated server:

```
$ gamedata-check ~/tf2-server mygame.txt
differs  linux    tf       CBaseClient::m_NetChannel: 192 -> 196
```

The file says 192, the binary says 196. `gamedata-check --write` puts 196 into the file and leaves everything else as it
was, comments included.

[Getting started](docs/getting-started.md) walks through this from the beginning, including how to find the right
function and write the pattern.

## Keeping a repository up to date automatically

Add a workflow to the repository that holds your gamedata files and their recipes:

```yaml
name: Gamedata

on:
  schedule:
    - cron: "17 */6 * * *"
  workflow_dispatch:

jobs:
  update:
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
```

Turn on **Settings > Actions > General > Workflow permissions > Allow GitHub Actions to create and approve pull
requests** in the repository.

Every six hours the action checks the current TF2 build. When a value changed, you get a pull request with the new
numbers and a report of every value that changed or could not be computed. See [GitHub Action](docs/github-action.md)
for the check mode, the inputs and the other requirements.

## Documentation

| Page | Read it when you want to |
|---|---|
| [Getting started](docs/getting-started.md) | write your first recipes, step by step |
| [Recipe files](docs/recipes.md) | look up a key, a recipe kind, platform tables, `games` or several readings |
| [Disassembly and patterns](docs/patterns.md) | know what the disassembly looks like and how to write patterns that survive updates |
| [Memory patches and addresses](docs/mempatches-and-addresses.md) | compute SourceScramble `"MemPatches"` offsets or the `"read"` of an `"Addresses"` entry |
| [gamedata-check](docs/gamedata-check.md) | run the command line tool, read its output and exit codes |
| [Windows recipes](docs/windows-recipes.md) | have recipes compute Windows values as well: signatures, vtable indices, offsets, patch places |
| [gamedata-utils](docs/gamedata-utils.md) | get recipes proposed, find the Windows counterpart of a function, read listings of either system |
| [Linux gamedata skill](skills/linux-gamedata/SKILL.md) | follow a fixed procedure for recipes that prove, repair or add the Linux values of a gamedata file, written for AI models |
| [Windows gamedata skill](skills/windows-gamedata/SKILL.md) | follow a fixed procedure for the Windows side of a gamedata file, written for AI models |
| [GitHub Action](docs/github-action.md) | automate updates or checks in a repository |
| [Metamod:Source plugin](docs/plugin.md) | compute values on a running server |
| [Troubleshooting](docs/troubleshooting.md) | understand an error message |
| [Contributing](CONTRIBUTING.md) | build the project, run its tests or make a release |

Two complete recipe files for real, public gamedata files are in [`examples/`](examples/):

- [`sourcetvmanager.games.recipes.toml`](examples/sourcetvmanager.games.recipes.toml): vtable indices, member offsets
  and an address read for [SourceTV Manager](https://github.com/peace-maker/sourcetvmanager).
- [`tf2.rue.recipes.toml`](examples/tf2.rue.recipes.toml): memory patch positions for
  [tf2rue](https://github.com/sapphonie/tf2rue).

## License

MIT, see [`LICENSE.txt`](LICENSE.txt).

`gamedata-check`, `gamedata-utils` and the plugin have Zydis, Zycore and toml++ (MIT) and PCRE2 (BSD 3-clause) built in. Their notices
ship next to the binaries in `THIRD-PARTY-NOTICES.txt`. The plugin is built against the headers of Metamod:Source
(zlib).
