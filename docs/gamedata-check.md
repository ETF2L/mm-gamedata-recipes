# gamedata-check

`gamedata-check` is the command line tool of this project. It compares the values of a gamedata file with what the
file's recipes compute on a set of server binaries, writes the computed values into the file, or prints the
disassembly of a function so you can write a pattern for it. It computes Linux values from the Linux binaries, and
the Windows values of recipes with [Windows tables](windows-recipes.md) from the Windows binaries with the Linux
ones of the same build next to them.

For a step-by-step procedure that an AI model or a newcomer can follow to write recipes for the Linux values of a
gamedata file, see the skill in [`skills/linux-gamedata/`](../skills/linux-gamedata/SKILL.md).

**On this page**

- [Usage](#usage)
- [Installing](#installing)
- [The server directory](#the-server-directory)
- [Checking a gamedata file](#checking-a-gamedata-file)
- [Output format](#output-format)
- [Statuses](#statuses)
- [Writing values with --write](#writing-values-with---write)
- [Printing a function's disassembly](#printing-a-functions-disassembly)
- [Exit codes](#exit-codes)
- [Examples](#examples)

## Usage

```
gamedata-check [--write] <server-dir> <path/name.txt>
gamedata-check --disassemble <server-dir> <library> <linux|linux64> <symbol>
```

| Form | What it does |
|---|---|
| `gamedata-check <server-dir> <file>` | Compares the file's values with the computed ones. Changes nothing |
| `gamedata-check --write <server-dir> <file>` | Same, and writes every computed value that differs into the file |
| `gamedata-check --disassemble <server-dir> <library> <platform> <symbol>` | Prints the listing of one function |

The recipes of `<path/name.txt>` are always read from `<path/name.recipes.toml>`. Both files must exist.

## Installing

Every release has a statically linked x86_64 Linux binary attached, packed with
[`gamedata-utils`](gamedata-utils.md) and `THIRD-PARTY-NOTICES.txt` in
`gamedata-check-<version>-linux-x86_64.tar.gz`. It needs no libraries. To install the one of the latest release:

```
gh release download --repo etf2l/mm-gamedata-recipes --pattern 'gamedata-check-*-linux-x86_64.tar.gz'
tar -xzf gamedata-check-*-linux-x86_64.tar.gz gamedata-check gamedata-utils
install -m 755 gamedata-check gamedata-utils ~/.local/bin/
```

Each release archive carries a build provenance attestation. To check that the file was built by this repository's
release workflow, before unpacking it:

```
gh attestation verify gamedata-check-*-linux-x86_64.tar.gz --repo etf2l/mm-gamedata-recipes
```

To build it from source, see [Contributing](../CONTRIBUTING.md#building).

## The server directory

`<server-dir>` is the folder of a TF2 dedicated server, or any folder with the same layout. `gamedata-check` reads at
most these eight files from it, the Windows ones only when a recipe has a Windows table:

| Library | Platform | Path |
|---|---|---|
| `engine` | `linux` | `<server-dir>/bin/engine_srv.so` |
| `engine` | `linux64` | `<server-dir>/bin/linux64/engine_srv.so` |
| `server` | `linux` | `<server-dir>/tf/bin/server_srv.so` |
| `server` | `linux64` | `<server-dir>/tf/bin/linux64/server_srv.so` |
| `engine` | `windows` | `<server-dir>/bin/engine.dll` |
| `engine` | `windows64` | `<server-dir>/bin/x64/engine.dll` |
| `server` | `windows` | `<server-dir>/tf/bin/server.dll` |
| `server` | `windows64` | `<server-dir>/tf/bin/x64/server.dll` |

A missing file is not an error. The values that need it are reported as `skipped`. A Windows value needs two
files, the Windows binary and the Linux one of the same word size (`windows` with `linux`, `windows64` with
`linux64`), **of the same build**. To get the Linux files, see
[Getting started](getting-started.md#step-2-get-the-server-binaries); `scripts/fetch-binaries.sh <server-dir>`
downloads all eight of the current build.

## Checking a gamedata file

```
$ gamedata-check ~/tf2-server sourcetvmanager.games.txt
ok       linux    tf       Addresses/CHLTVServer::m_DemoRecorder: 24
ok       linux64  tf       Addresses/CHLTVServer::m_DemoRecorder: 11
ok       linux    tf       CNetChan::SendNetMsg: 38
ok       linux64  tf       CNetChan::SendNetMsg: 38
ok       linux    tf       CBaseClient::m_NetChannel: 196
ok       linux64  tf       CBaseClient::m_NetChannel: 224
...
```

Every value of the file that has a recipe for its platform gets one line: `linux` and `linux64` values, and
`windows` and `windows64` values whose recipe has a [Windows table](windows-recipes.md). A key without platform
sections holds the value of every platform; it gets a line for each of `linux` and `linux64` that its recipe covers.
Values without a recipe and values of other platforms (`mac`) are not mentioned.

Only what a TF2 server reads is checked: the `"tf"` and `"*"` sections, and `"#default"` sections up to a
`"#supported"` section that rules TF2 out. TF2 is the game `tf` and the engine `tf2`, also `orangebox_valve`.
SourceMod reads the `"#supported"` keys in order: a `"game"` that matches counts unless an `"engine"` before it did
not match, and the other way round. So `"engine" "bms"` followed by `"game" "tf"` rules TF2 out, and so does an empty
`"#supported" { }`. What stands in the `"#default"` section before such a `"#supported"` is read all the same; what
follows it is not.

Where several of these sections have an entry of one name, the Windows values and the signatures that memory
patches and addresses count from are read as SourceMod reads them. It reads the file twice, first the sections for
the engine `orangebox_valve`, then those for `tf2`, each time in file order, and a value replaces the one read
before it. The entry read last counts, with the platform keys it lacks from the earlier ones; an empty signature
replaces nothing. A signature value is looked up in the `"library"` of the entry it was read from, so one taken from
an earlier entry keeps that entry's library. Its recipe is the one that applies to the game section of that last entry, and new keys are
written there. A `"#default"` after `"tf"` therefore counts, unless its `"#supported"` names only `orangebox_valve`:
then `"tf"` is read after it in the second pass.

## Output format

Each line has five fields:

```
<status> <platform> <game> <name>: <detail>
```

| Field | Content |
|---|---|
| status | `ok`, `differs`, `missing`, `written`, `skipped` or `failed`, see [Statuses](#statuses) |
| platform | `linux`, `linux64`, `windows` or `windows64`; `-` for a recipe without a value |
| game | The game section of the value: `tf`, `#default` and so on; `-` for a recipe without a value |
| name | The value's name. Memory patches are shown as `MemPatches/<name>`, addresses as `Addresses/<name>`, keys as `Keys/<name>`, signatures (Windows only) as `Signatures/<name>`, offsets with their plain name |
| detail | Depends on the status |

The first three fields are padded to eight characters so that the columns line up. Longer content pushes the rest of
the line to the right.

The order is fixed:

1. Recipes that have no entry in the file, one `failed` line each, with `-` for platform and game: a recipe that
   computes a value needs an `"Offsets"`, `"MemPatches"`, `"Addresses"` or `"Keys"` entry of its name, a recipe
   with a [signature table](windows-recipes.md#signature-recipes) a `"Signatures"` entry.
2. One line per computed Linux value, in the order the values appear in the file.
3. One line per computed Windows value: signatures first, then the other values, in file order.

The output is meant to be read by people and by simple tools like `grep`. To count the failures:

```
gamedata-check ~/tf2-server mygame.txt | grep -c '^failed '
```

## Statuses

| Status | Meaning | Detail |
|---|---|---|
| `ok` | The file's value equals the computed one | the value as written in the file |
| `differs` | The file's value is out of date | `<old> -> <new>`, the new value in the old one's notation; for a key without platform sections followed by `(a key of every platform, never written)` |
| `missing` | A Windows table computes a value the file does not have | the value |
| `written` | With `--write`: the value differed or was missing and has been written | `<old> -> <new>`, or the new value |
| `skipped` | A binary the recipe needs is not in `<server-dir>` | which binary is missing |
| `failed` | The value could not be computed, or the file could not be written | the reason, with every reading when the value has [several recipes](recipes.md#several-recipes-for-one-value) |

Examples of each:

```
ok       linux    tf       CNetChan::SendNetMsg: 38
differs  linux    tf       CBaseClient::m_NetChannel: 0xc0 -> 0xc4
written  linux    tf       CBaseClient::m_NetChannel: 0xc0 -> 0xc4
skipped  linux64  tf       CNetChan::SendNetMsg: no engine binary for linux64
failed   linux    tf       MemPatches/CTFPlayer::GetLoadoutItem::nopnop: at 128h: the verify bytes are not there (byte 0 differs)
failed   -        -        CBaseClient::Gone: has a recipe but no offset in sourcetvmanager.games.txt
failed   -        -        CHLTVServer::Gone: has a recipe but no signature in sourcetvmanager.games.txt
```

Values are compared as numbers, read the way the gamedata file's reader reads them. `0xc4` and `196` are equal in
`"Offsets"`; `C4h` is equal to them in `"MemPatches"`. A value in the file that is not a number fails.

A recipe that cannot fit its value no matter what the binaries hold fails even when the binaries are missing, never
`skipped`, on Linux and Windows alike. An example is a patch recipe without `value = "position"`, or a vtable recipe
for an address.

## Writing values with --write

```
$ gamedata-check --write ~/tf2-server mygame.txt
ok       linux    tf       CNetChan::SendNetMsg: 38
written  linux    tf       CBaseClient::m_NetChannel: 0xc0 -> 0xc4
```

What `--write` changes:

- **Only the values that differ or are missing.** Comments, whitespace, ordering and every other byte of the file
  stay as they were.
- **Missing Windows values are added** to `"Signatures"` and `"Offsets"` entries, as the entry's last line, indented
  and spaced like its last key. A memory patch or an address without a section for the platform is not added (its
  `"verify"` and `"patch"` are yours to write): it fails, with the place the recipe found.
- **A Windows signature is replaced** when it does not match exactly once at the start of the function its recipe
  names; the new one is the shortest that does.
- **Each number in its old notation.** `72` stays decimal, `0x48` stays `0x`-hexadecimal, `48h` keeps its `h` suffix.
  An `0X` prefix stays uppercase, and hexadecimal digits are uppercase when the old value had uppercase digits
  (`4Ah` becomes, for example, `4Ch`). A negative value gets a sign: `-72`, `-0x48`.
- **Even when other values failed.** The values that could be computed are written; the failed ones are left as they
  are and reported.
- **Never a key without platform sections.** It holds the value of every platform, Windows included, so a value
  computed from the Linux binaries must not replace it. When it differs, it stays `differs`, and the exit code is 1:

  ```
  differs  linux    tf       Keys/CTakeDamageInfo::m_flDamage: 48 -> 52 (a key of every platform, never written)
  ```

How the file is written:

- The new content goes to a temporary file next to it, `.<name>.txt.XXXXXX`, which is then renamed over the old file.
  Another program reading the file sees either the old or the new version, never half of each.
- The file keeps its permissions. If the path is a symbolic link, the file it points to is replaced and the link stays.
- If the file cannot be written, for example because it is read-only, each `written` line turns into a `failed` line
  that names the reason, and the file stays unchanged:

  ```
  failed   linux    tf       CBaseClient::m_NetChannel: 0xc0 -> 0xc4, not written: cannot write mygame.txt: Permission denied
  ```

## Printing a function's disassembly

```
$ gamedata-check --disassemble ~/tf2-server engine linux64 _ZN11CBaseClient13GetNetChannelEv
57cd0  mov rax, [rdi+0xe0]
57cd7  ret
```

| Argument | Values |
|---|---|
| `<server-dir>` | as for checking |
| `<library>` | `engine` or `server` |
| `<platform>` | `linux` or `linux64` |
| `<symbol>` | the mangled name of the function |

Each line starts with the instruction's address in the binary, followed by two spaces and the instruction exactly as a
pattern sees it. The address is not part of what patterns match. [Disassembly and patterns](patterns.md) describes the
format.

To find a mangled name, search the binary's symbol table. `c++filt` turns a mangled name back into a readable one if
you are unsure which is which:

```
$ nm ~/tf2-server/bin/engine_srv.so | grep GetNetChannel
000bef70 t _ZN11CBaseClient13GetNetChannelEv
0007fed0 t _ZNK11CNetMessage13GetNetChannelEv
000bef80 t _ZThn4_N11CBaseClient13GetNetChannelEv
$ echo _ZThn4_N11CBaseClient13GetNetChannelEv | c++filt
non-virtual thunk to CBaseClient::GetNetChannel()
```

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Every value is `ok`, `written` or `skipped` |
| 1 | At least one value `differs` or is `missing`, none `failed`. With `--write` only a key without platform sections can differ |
| 2 | At least one value `failed`, or a file could not be read or parsed, or the command line is wrong |

`skipped` values do not affect the exit code. If you need every value checked, make sure all the binaries are there.

Errors that stop the whole run are printed on standard error, prefixed with `gamedata-check:`, and exit with 2:

```
$ gamedata-check ~/tf2-server mygame.txt
gamedata-check: mygame.recipes.toml: recipe "CBaseClient::m_NetChannel": "pattern" needs a capture group around the value
```

See [Troubleshooting](troubleshooting.md) for the messages and what to do about them.

## Examples

**Check every gamedata file of a repository** that has recipes, and fail if any is out of date:

```
status=0
for recipes in $(git ls-files '*.recipes.toml'); do
	gamedata-check ~/tf2-server "${recipes%.recipes.toml}.txt" || status=1
done
exit "$status"
```

**Review changes before writing them.** Check first, and only write when nothing failed:

```
gamedata-check ~/tf2-server mygame.txt
case $? in
	0) echo "up to date" ;;
	1) gamedata-check --write ~/tf2-server mygame.txt && git diff mygame.txt ;;
	*) echo "some recipes failed, fix them first" >&2 ;;
esac
```

**Test a recipe against several builds.** `scripts/check-builds.sh` does this for Linux and Windows values alike,
see [Testing against older builds](windows-recipes.md#testing-against-older-builds). By hand, for Linux: download the
binaries of earlier builds with DepotDownloader and a manifest ID from
[SteamDB](https://steamdb.info/depot/232256/manifests/). Older manifests need a Steam login. `files.txt` is the list
of the four binaries from [Getting started](getting-started.md#step-2-get-the-server-binaries):

```
DepotDownloader -app 232250 -depot 232256 -os linux -manifest <manifest> -filelist files.txt \
	-dir ~/tf2-builds/<manifest> -username <steam user>
```

Then loop over the build folders:

```
for build in ~/tf2-builds/*/; do
	echo "== $build"
	gamedata-check "$build" mygame.txt
done
```

A pattern that gives the right value on the last few builds is likely to survive the next update.

**Watch only problems** in a long report:

```
gamedata-check ~/tf2-server sourcetvmanager.games.txt | grep -v '^ok '
```
