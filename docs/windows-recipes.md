# Windows recipes

A recipe can compute the Windows values of a gamedata file as well: byte signatures, vtable indices, member offsets
and the places of memory patches and addresses. You add a `windows` and a `windows64` table to the recipe, and
[`gamedata-check`](gamedata-check.md) and the [GitHub Action](github-action.md) check and write those values like
the Linux ones. [`gamedata-utils`](gamedata-utils.md) is the workbench for writing the tables.

Windows binaries name no functions. Every Windows step is therefore computed with the Linux binary of the same build
and word size as the guide (`windows` with `linux`, `windows64` with `linux64`): the server directory must hold both.
The [plugin](plugin.md) ignores Windows tables: it runs on Linux servers.

**On this page**

- [The idea](#the-idea)
- [Platform tables](#platform-tables)
- [Naming a function](#naming-a-function)
- [Signature recipes](#signature-recipes)
- [Vtable recipes](#vtable-recipes)
- [Member recipes and the Windows listing](#member-recipes-and-the-windows-listing)
- [Memory patches and addresses](#memory-patches-and-addresses)
- [Checking and writing](#checking-and-writing)
- [Testing against older builds](#testing-against-older-builds)
- [Complete example](#complete-example)

## The idea

Two compilers turn the same source into different machine code, but they keep what the code refers to: the text of
strings, the names of imported functions, the classes of vtables, who calls whom. A Windows recipe names these
landmarks, as a Linux recipe names symbols. It is written once and recomputed on every build.

## Platform tables

```toml
["CBaseClient::m_NetChannel"]
library   = "engine"
function  = "_ZN11CBaseClient13GetNetChannelEv"
pattern   = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
windows   = { pattern = '^mov eax, \[ecx\+(0x[0-9a-f]+)\]\nret$' }
windows64 = { pattern = '^mov rax, \[rcx\+(0x[0-9a-f]+)\]\nret$' }
```

- A platform table is written inline, on one line (TOML allows no line break inside the braces), or as a table of
  its own: `["CBaseClient::m_NetChannel".windows]` followed by its keys.
- A `windows` or `windows64` table makes the recipe apply to that platform. Its keys override the table's own, as
  those of `linux` and `linux64` do.
- Windows tables do not change which Linux platforms the recipe applies to: the recipe above still applies to
  `linux` and `linux64` with its own keys.
- A recipe whose own keys form no Linux recipe, like a [signature recipe](#signature-recipes), applies to the
  Windows platforms only.

## Naming a function

A Windows step names its function in one of three ways:

| Keys | The function is | Use it when |
|---|---|---|
| `function = "<Linux symbol>"` | the Windows counterpart of that Linux function | always first. It is usually inherited from the recipe's own `function` |
| `text = "<string>"` | the only function of the Windows binary that refers to exactly that string | the counterpart cannot be proven, and the function has a text of its own |
| `via = "<Linux symbol>"`, `via_pattern = '<regex>'` | the function called at one place of another function | neither of the above works |

**By counterpart.** `gamedata-utils` pairs Linux and Windows functions by vtables, texts and calls, see
[How counterparts are found](gamedata-utils.md#how-counterparts-are-found). Only a pairing with strong evidence
counts. Without it the step fails and says what the best candidate was; it never guesses.

**By text.** The string is given as it is in the binary, without quotes or escapes other than TOML's:
`text = "Item Whitelist file '%s' could not be found. All items will be allowed.\n"`. It must be the whole string,
and exactly one function may refer to it.

**By a call.** `via` (or `via_text`) names a function that calls the one you want, in one of the two ways above.
`via_pattern` is matched against that function's [Windows listing](#member-recipes-and-the-windows-listing); its
first capture group must begin in the line of the call or jump. `via_nth` picks one of several matches.

```toml
windows = { via = "_ZN9CDemoFile11WriteCmdHeaderEhi", via_pattern = 'push 0x8\n(?:.*\n){0,2}?(call) ' }
```

When the calling function has no strong counterpart and no text either, name it by a call in turn: `via` then is a
table with the same keys.

```toml
["FindHLTVDataInSnapshot".windows]
via         = { via = "_ZN11CHLTVServer10UpdateTickEv", via_pattern = 'cmp \w+, 0x1\n(?:.*\n){0,4}?(call) ' }
via_pattern = '^(call) sub_\w+\n(?:.*\n){0,6}?call sub_'
```

`text` or `via` in a platform table replaces an inherited `function`.

Bytes inside a function that are no instructions (padding, a jump table) stand in its listing as one line,
`(no instructions)`.

## Signature recipes

A table without `vtable` and without `pattern` computes the Windows value of the `"Signatures"` entry of its name: a
unique byte signature of the function.

```toml
["CTFPlayer::Regenerate"]
library   = "server"
windows   = {}
windows64 = {}
```

- Without `function`, `text` and `via`, the function is the counterpart of the entry's own Linux symbol
  (`"linux" "@_ZN9CTFPlayer10RegenerateEb"`, and `"linux64"` for `windows64`).
- The file's signature holds when it matches exactly once, at the start of that function. Otherwise the tool makes a
  new one: the shortest that is unique, see [signature](gamedata-utils.md#signature-and-scan).
- A function whose code is in the binary several times has no signature; the recipe fails.
- The recipe's `library` must be the one SourceMod looks the signature up in: the `"library"` of the entry the
  platform's value is read from (of the entry read last when the file has none yet). The same holds for the recipe
  of a patch or an address and the library of its signature.

A recipe is found by its name. When a `"Signatures"` entry and an `"Offsets"`, `"MemPatches"` or `"Addresses"`
entry share a name, write the recipe as an [array of tables](recipes.md#several-recipes-for-one-value), one table
for each: the signature table is the signature's recipe, the others are readings of the value. A name has one
signature table per Windows platform; a second one is an error.

`gamedata-utils propose` writes these tables for every entry whose signature the tool can prove, see
[propose](gamedata-utils.md#propose-the-recipes-a-file-still-lacks).

## Vtable recipes

```toml
["CNetChan::SendNetMsg"]
library   = "engine"
vtable    = "CNetChan"
method    = "_ZN8CNetChan10SendNetMsgER11INetMessagebb"
windows   = {}
windows64 = {}
```

The Windows index is the Linux slot of `method`, translated by the rules by which the two compilers lay out vtables
(see [vtable](gamedata-utils.md#vtable-indices-on-both-systems)). The step fails when the translation does not
account for every slot of the Windows vtable, and when the method overrides a function of a second base class,
which has no slot in the first vtable on Windows.

With [`part`](recipes.md#the-vtable-of-a-second-base-part), the Linux slot is that of the part's vtable, and the
Windows index is its slot in the Windows vtable of the same rank: the n-th vtable of the class on Linux pairs with the
n-th on Windows, as `gamedata-utils vtable` shows them. The same index of `CBaseClient::GetPlayerSlot`, 15 on Linux,
is 14 on Windows:

```toml
["CBaseClient::GetPlayerSlot"]
library   = "engine"
vtable    = "CBaseClient"
part      = "IClient"
method    = "_ZNK11CBaseClient13GetPlayerSlotEv"
windows   = {}
windows64 = {}
```

A method that overrides a function of a second base has a Windows slot only in that base's vtable. Without `part`,
the step fails and names the `part` that has one, when the class has such a part.

## Member recipes and the Windows listing

A member recipe's `pattern` is matched against the listing of the Windows function, which
`gamedata-utils disassemble <server-dir> <library> windows <function>` prints. The text after the bytes column is
what the pattern sees, one instruction per line, as described in
[Disassembly and patterns](patterns.md#the-listing-format). In place of addresses it shows the landmarks:

| What | In the listing | Match on it |
|---|---|---|
| An imported function | `call [Msg]` | yes |
| A string | `push "item_whitelist"`, `lea rcx, ["item_whitelist"]` | yes. Texts longer than 100 characters are cut and end in `..."` |
| A function whose Linux counterpart is known | `call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv` | yes |
| A vtable | `mov [esi], vtable:CTFPlayer`, `vtable:CBaseClient+4` for the vtable of a second base | yes |
| Any other function | `call sub_106e8a50` | no: the address changes with every build |
| A global variable, a jump target | `mov eax, [0x10a7cec4]`, `jz 0x103c25fa` | no |

In a string, a double quote and a backslash are escaped with a backslash, a line break is `\n`: the text
` -> %s '%s'` followed by a line break is `" -> %s '%s'\n"`. In a pattern, the backslash of that `\n` is itself
escaped: `'push " -> %s \x27%s\x27\\n"'` (`\x27` is the single quote, which a TOML literal string cannot hold).

What differs from Linux code:

| | `windows` | `windows64` |
|---|---|---|
| The object (`this`) | `ecx`, often copied: `mov esi, ecx` | `rcx` |
| Arguments | on the stack: `[ebp+0x8]`, ... | `rdx`, `r8`, `r9`, then the stack |
| A call of an imported function | `call [Msg]` | `call [Msg]` |

`value`, `add` and `nth` work as on Linux.

**A second reading.** As on Linux, give a Windows value a second recipe when a second function shows it: another
table of the [array](recipes.md#several-recipes-for-one-value), whose `function` is another Linux function that uses
the member and whose `windows` and `windows64` tables read the number in that function's counterpart. Both tables'
Windows readings must agree. When no second function has a counterpart the tool can prove, one recipe is fine.

## Memory patches and addresses

The value of a `"MemPatches"` or `"Addresses"` entry counts from where the entry's signature matches. A Windows
member recipe with `value = "position"` or `"operand"` finds the place in the function it names; the entry's
Windows signature must match once in that same function, at or before the place, and the value is the distance
between the two. As on Linux, every recipe of a patch needs `value = "position"` and every recipe of an address
`"position"` or `"operand"`, all in one `library`; a recipe that breaks this fails before any binary is read. Several
recipes of one place must find it in the same function.

```toml
["CEconItemSystem::ReloadWhitelist::nopMsg"]
library  = "server"
function = "_ZN15CEconItemSystem15ReloadWhitelistEv"
value    = "position"
pattern  = '^(call) Msg$'
nth      = 2
windows  = { pattern = 'push " -> %s \x27%s\x27\\n"\n(call) \[Msg\]$', nth = 1 }
```

The recipe computes the `"offset"` (or the first `"read"`). The rest of a patch is yours to write: the Windows
section must exist in the file with its `"verify"` and `"patch"` bytes, which belong to the Windows instruction.
A recipe whose patch or address has no section for the platform fails, with the place it found.

To read the address of a global variable out of an instruction, capture the address as the listing shows it and
use `value = "operand"`. On 64-bit the instruction holds the distance to the variable, not its address; the listing
still shows the address, and the result is the place of that distance:

```toml
windows = { pattern = 'cmp dword ptr \[(0x[0-9a-f]+)\], 0x1\njnz ', value = "operand" }
```

## Checking and writing

```
gamedata-check <server-dir> <path/name.txt>
gamedata-check --write <server-dir> <path/name.txt>
```

`gamedata-check` evaluates the Windows tables after the Linux recipes and reports each value as `ok`, `differs`,
`missing` (the recipe computes a value the file lacks), `skipped` (a binary is not there) or `failed`. `--write`
writes what is missing or differs: signatures and offsets are added or replaced, the places of patches and
addresses are replaced in Windows sections that exist. See [gamedata-check](gamedata-check.md#statuses).

A value that cannot be computed fails alone; the other values are still checked and written. A file with both a
`"#default"` and a `"tf"` entry of one name is read as SourceMod reads it, see
[gamedata-check](gamedata-check.md#checking-a-gamedata-file).

The server directory must hold the Windows binaries and the Linux ones of the same build;
`scripts/fetch-binaries.sh <server-dir>` downloads all eight.

## Testing against older builds

A recipe that computes its value on the builds of the last year is likely to survive the next update. Fetch a few
older builds, each into a folder of its own, and check your files against all of them:

```
LINUX_MANIFEST=<id> WINDOWS_MANIFEST=<id> STEAM_USER=<name> scripts/fetch-binaries.sh ~/tf2-builds/<date>
scripts/check-builds.sh ~/tf2-builds gamedata/mygame.txt
```

Steam serves older manifests only to a logged-in account: DepotDownloader logs in as `STEAM_USER`, asks for the
password and the Steam Guard code once and remembers the login. Take the manifest IDs of the same date from SteamDB:
depot [232256](https://steamdb.info/depot/232256/manifests/) for Linux,
[232255](https://steamdb.info/depot/232255/manifests/) for Windows. An older build comes without `tf/steam.inf`,
which is in a third depot.

`check-builds.sh` runs `gamedata-check` on every build and prints what is not `ok`.
On an older build, `differs` and `missing` are expected: the build has other values than the file. So is a patch
whose `"verify"` bytes are not there. Any other `failed` line is a recipe that could not compute its value on that
build: make its pattern tolerant enough to hold there too, or accept that the code was different then.

## Complete example

```toml
# tf2.rue.recipes.toml

["CEconItemSystem::ReloadWhitelist"]
# A signature: the function of the entry's Linux symbol.
library = "server"
windows = {}

["CEconItemSystem::ReloadWhitelist::nopnop"]
# The jz after the whitelist's KeyValues are made.
library  = "server"
function = "_ZN15CEconItemSystem15ReloadWhitelistEv"
value    = "position"
pattern  = 'call _ZN9KeyValuesC1EPKc[^\n]*\n(?:.*\n){0,8}?test \w+, \w+\n(jz) '
windows  = { pattern = 'push "item_whitelist"\n(?:.*\n){0,8}?cmp dword ptr \[\w+\+0x30\], 0x0\n(jz) ' }

["CTFPlayer::GetLoadoutItem::nopnop"]
# The same landmark on both systems: the call of IsInTournamentMode.
library  = "server"
function = "_ZN9CTFPlayer14GetLoadoutItemEiib"
value    = "position"
pattern  = 'call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv\n(?:.*\n){0,3}?test al, al\n(jz) '
windows  = {}
```
