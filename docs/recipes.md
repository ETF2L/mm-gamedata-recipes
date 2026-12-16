# Recipe files

A recipe describes how to find one number of a gamedata file in the Linux server binaries. This page is the reference
for the recipe file format. Recipes compute Windows values too, with `windows` and `windows64` tables: see
[Windows recipes](windows-recipes.md). For a guided introduction, see [Getting started](getting-started.md).

**On this page**

- [File name and location](#file-name-and-location)
- [Tables and names](#tables-and-names)
- [Keys](#keys)
- [Vtable recipes](#vtable-recipes)
- [Member recipes](#member-recipes)
- [The value key: number, position, operand](#the-value-key-number-position-operand)
- [Adjusting a value with add](#adjusting-a-value-with-add)
- [Choosing a match with nth](#choosing-a-match-with-nth)
- [Platform tables: linux and linux64](#platform-tables-linux-and-linux64)
- [Game sections: games](#game-sections-games)
- [Several recipes for one value](#several-recipes-for-one-value)
- [Values without a recipe, recipes without a value](#values-without-a-recipe-recipes-without-a-value)
- [Complete example](#complete-example)

## File name and location

A gamedata file `<name>.txt` gets its recipes from `<name>.recipes.toml` in the same directory. Replace `.txt` with
`.recipes.toml`:

| Gamedata file | Recipe file |
|---|---|
| `gamedata/stvcameras.games.txt` | `gamedata/stvcameras.games.recipes.toml` |
| `gamedata/sm-tf2.games.txt` | `gamedata/sm-tf2.games.recipes.toml` |
| `addons/sourcemod/gamedata/tf2.rue.txt` | `addons/sourcemod/gamedata/tf2.rue.recipes.toml` |

The file is [TOML](https://toml.io/). Comments start with `#`.

## Tables and names

Every TOML table in the file is one recipe. A value usually has one recipe; it can have
[several](#several-recipes-for-one-value), each in a table of its own. The table's name is the name of the value in the
gamedata file, written as a quoted key because gamedata names contain `::`:

```toml
["CNetChan::SendNetMsg"]
library = "engine"
vtable  = "CNetChan"
method  = "_ZN8CNetChan10SendNetMsgER11INetMessagebb"
```

The name is matched against all four sections the tools understand:

| Gamedata section | What the recipe computes |
|---|---|
| `"Offsets"` | the offset's value |
| `"MemPatches"` (SourceScramble) | the `"offset"` of the patch, see [Memory patches and addresses](mempatches-and-addresses.md) |
| `"Addresses"` | the first `"read"` or `"offset"`, see [Memory patches and addresses](mempatches-and-addresses.md) |
| `"Keys"` | the key's value, read as a number like an offset |

**Keys come in two forms.** A key with platform sections, `"CTakeDamageInfo::m_flDamage" { "linux" "48" }`, is
handled like an offset. A key without them, `"CTakeDamageInfo::m_flDamage" "48"`, holds one value for every platform,
Windows included. It is checked on `linux` and on `linux64`, wherever its recipe has steps, but never written into
the gamedata file, since a value computed from the Linux binaries would change the Windows one as well: when it
differs, `gamedata-check --write` and the GitHub Action report it and leave the number to you. The
[plugin](plugin.md) does put it into its override, which only its own server reads.

A recipe applies to every game section of the gamedata file (`"tf"`, `"#default"`, ...) unless you limit it with
[`games`](#game-sections-games).

## Keys

| Key | Kind of recipe | Required | Meaning |
|---|---|---|---|
| `library` | both | yes | `"engine"` for `engine_srv.so`, `"server"` for `server_srv.so` |
| `vtable` | vtable | yes | The class whose vtable to read: a plain class name (`"CNetChan"`) or the vtable's `_ZTV` symbol |
| `method` | vtable | yes | The mangled name of the function in the slot you want |
| `part` | vtable | no | The base class whose part of the class has the vtable to count in: a plain class name (`"IClient"`) or the base's `_ZTI` symbol. Default: the primary vtable |
| `function` | member | yes | The mangled name of the function to disassemble |
| `pattern` | member | yes | A regular expression over the function's disassembly, with a capture group |
| `nth` | member | no | Which match counts, from 1. Without it, the pattern must match exactly once |
| `add` | member | no | A whole number added to the result. Default 0 |
| `value` | member | no | What the match yields: `"number"` (default), `"position"` or `"operand"` |
| `games` | both | no | The game sections the recipe applies to. Default: all |

A recipe is either a vtable recipe (`vtable` and `method`, and `part` if needed) or a member recipe (`function` and `pattern`). Mixing keys
of both kinds is an error, and so is any key not in this table. (One exception: a `linux` or `linux64` key nested
inside a platform table is ignored.) A recipe file with an error is rejected as a whole.

The two platform keys, `linux` and `linux64`, hold subtables and are described under
[Platform tables](#platform-tables-linux-and-linux64).

## Vtable recipes

A vtable recipe computes the index of a virtual method, as SourceMod and SDKHooks expect it in `"Offsets"`.

```toml
["CBaseServer::BroadcastPrintf"]
library = "engine"
vtable  = "CBaseServer"
method  = "_ZN11CBaseServer15BroadcastPrintfEPKcz"
```

How the index is found:

- The vtable is the symbol `_ZTV<length><class>`, here `_ZTV11CBaseServer`. A plain class name is turned into that
  symbol. For a class in a namespace or a template, give the `_ZTV` symbol itself.
- The index counts the slots of the **primary** vtable, starting with 0 at the slot right after the typeinfo pointer.
  The vtables of other base classes count only with [`part`](#the-vtable-of-a-second-base-part).
- A slot matches when the function it points to has the name in `method`. Aliases count, so a method that the linker
  merged with another function still matches by either name.

**Use any class that has the method.** A vtable holds the methods a class inherits as well as its own. When the
declaring class is abstract, or its vtable is awkward to read, look the method up in a concrete subclass:

```toml
["CGameClient::ClientPrintf"]
# Neither CGameClient nor CHLTVClient overrides it.
library = "engine"
vtable  = "CHLTVClient"
method  = "_ZN11CBaseClient12ClientPrintfEPKcz"
```

**Overridden methods have another name.** If the class you read overrides the method, the slot holds the override,
so `method` must name the override:

```toml
["CBaseClient::ExecuteStringCommand"]
# CHLTVClient overrides it.
library = "engine"
vtable  = "CHLTVClient"
method  = "_ZN11CHLTVClient20ExecuteStringCommandEPKc"
```

**Folded functions.** When several empty functions were folded into one by the linker, the method fills several slots
and the recipe fails with "fills slots ... (functions folded into one)". Use the vtable of a class that overrides the
method instead.

### The vtable of a second base: part

A class with several base classes has a vtable for each base's part of the object. A plugin that holds the object
through a second base, such as the `IClient` that `CBaseClient` implements after `IGameEventListener2`, calls through
that part's vtable, and the gamedata file has the index there. `part` names the base:

```toml
["CBaseClient::GetPlayerSlot"]
library = "engine"
vtable  = "CBaseClient"
part    = "IClient"
method  = "_ZNK11CBaseClient13GetPlayerSlotEv"
```

- The tool finds where the base's part starts in the class from the class's typeinfo, also for a base of a base
  (`CGameClient`'s `IClient` part comes from `CBaseClient`). A base of the part's own base starts at the same place
  and names the same vtable (`INetChannelHandler` here).
- The index counts the slots of that part's vtable, from 0 like the primary one.
- `method` names the function itself. Where the class overrides it, the part's slot holds a thunk to it
  (`_ZThn4_NK11CBaseClient13GetPlayerSlotEv`, "non-virtual thunk to ..."), which matches as well.
- A `part` that is no base of the class, a virtual base, or a base the class holds at two places is an error.
  `part` naming the primary base counts in the primary vtable.

GCC also gives a method that overrides a function of a second base a slot in the class's primary vtable, so the
recipe without `part` gives another number: 3 for `GetPlayerSlot`, the index for a `CBaseClient` pointer. Which one is
right depends on the pointer the plugin calls with; the gamedata file's value tells you. `gamedata-utils vtable` and
`xrefs` name the base of each Linux vtable of a second base they show (see [gamedata-utils](gamedata-utils.md)).

## Member recipes

A member recipe disassembles one function and runs a regular expression over the listing. The first capture group
marks the result.

```toml
["CBaseClient::m_NetChannel"]
# GetNetChannel returns it.
library  = "engine"
function = "_ZN11CBaseClient13GetNetChannelEv"
pattern  = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

- `function` is the mangled symbol name of a function in `library`. Print its listing with
  `gamedata-check --disassemble`, see [gamedata-check](gamedata-check.md#printing-a-functions-disassembly).
- `pattern` is a PCRE2 regular expression with Perl syntax, in multiline mode. It needs at least one capture group.
- Write patterns in TOML literal strings (single quotes), so that backslashes reach the regular expression unchanged.

The listing format and the craft of writing patterns are on their own page:
[Disassembly and patterns](patterns.md).

## The value key: number, position, operand

`value` decides what the match yields.

| `value` | Result | Used for |
|---|---|---|
| `"number"` (default) | The number the capture group captured | `"Offsets"`: member offsets, struct sizes, any constant |
| `"position"` | The byte position, from the function's start, of the instruction on whose line the capture group begins | `"MemPatches"` offsets, `"Addresses"` reads |
| `"operand"` | The byte position, from the function's start, of the displacement or immediate that holds the captured number | `"Addresses"` reads |

**number.** The captured text is read like SourceMod reads gamedata numbers: `0xc4` and `196` are the same value, and
`-0x1c` is negative. When the capture group does not take part in the match, the value is 0. That lets one pattern
cover an access without displacement:

```toml
["CExample::m_pFirst"]
# m_pFirst is the first member: GetFirst reads [eax] with no displacement.
library  = "server"
function = "_ZN8CExample8GetFirstEv"
pattern  = '^mov eax, \[eax(?:\+(0x[0-9a-f]+))?\]\nret$'
```

**position** and **operand** are explained with examples in
[Memory patches and addresses](mempatches-and-addresses.md).

## Adjusting a value with add

`add` is a whole number added to the result, negative or positive. Use it when the instruction does not hold exactly
the number the gamedata file wants:

- a member of a member, where the instruction shows the outer offset plus a constant;
- an offset that counts from a base class part of the object, not from its start;
- the second byte of an instruction rather than its first.

```toml
["CHLTVDirector::m_iPVSEntity"]
# GetPVSEntity returns it. The offset counts from the IHLTVDirector part of
# CHLTVDirector, which starts 12 bytes in (24 on 64-bit).
library  = "server"
function = "_ZN13CHLTVDirector12GetPVSEntityEv"
pattern  = '^mov eax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
linux    = { add = -12 }
linux64  = { add = -24 }
```

## Choosing a match with nth

Without `nth`, a pattern must match exactly once. Zero matches or several matches fail the recipe. This guards against
a pattern that has quietly become ambiguous after an update.

When several matches are expected, `nth` picks one, counting from 1:

```toml
["CEconItemSystem::ReloadWhitelist::nopMsg"]
# " -> Removing %s" / " -> Allowing %s": the second call of Msg.
library  = "server"
function = "_ZN15CEconItemSystem15ReloadWhitelistEv"
value    = "position"
pattern  = '^(call) Msg$'
nth      = 2
```

With `nth`, the pattern must match at least `nth` times. Matches do not overlap: the search continues after the end of
the previous match, like Perl's `m//g`.

## Platform tables: linux and linux64

The keys of a recipe apply to both platforms. A `linux` or `linux64` subtable overrides keys for one platform. Inline
tables keep this short:

```toml
["CHLTVDirector::m_vPVSOrigin"]
# GetPVSOrigin returns the Vector: through the hidden pointer in eax on
# 32-bit, in xmm0 and xmm1 on 64-bit.
library  = "server"
function = "_ZN13CHLTVDirector12GetPVSOriginEv"
linux    = { pattern = '^mov \w+, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nmov \[eax\], ', add = -12 }
linux64  = { pattern = '^movq xmm0, qword ptr \[rdi\+(0x[0-9a-f]+)\]$', add = -24 }
```

The rule to remember: **once a recipe has a platform subtable, it applies only to the platforms that have one.**

| Recipe has | Applies to |
|---|---|
| no subtable | `linux` and `linux64` |
| only `linux = { ... }` | `linux` only. `linux64` values of that name are left alone |
| only `linux64 = { ... }` | `linux64` only |
| `linux = { ... }` and `linux64 = { ... }` | both, each with its own overrides |

To keep a platform with nothing to override, give it an empty table:

```toml
["CExample::m_iCount"]
library  = "server"
function = "_ZN8CExample8GetCountEv"
pattern  = '^mov eax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
linux    = { add = 4 }
linux64  = {}          # linux64 uses the keys above unchanged
```

The shared keys and a subtable's keys together must form one complete recipe of one kind. Keys cannot be removed, only
overridden. When the platforms need different functions, or even different kinds of recipe, keep only the keys they
share at the top:

```toml
["CExample::m_iCount"]
# The getter was inlined in the 64-bit build: read the setter there.
library = "server"
linux   = { function = "_ZN8CExample8GetCountEv", pattern = '^mov eax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$' }
linux64 = { function = "_ZN8CExample8SetCountEi", pattern = '^mov \[rdi\+(0x[0-9a-f]+)\], esi$' }
```

## Game sections: games

A gamedata file can hold values for several games, each in its own section: `"tf"`, `"#default"`, `"left4dead"` and so
on. Values of the same name usually differ from game to game, and a recipe written against the TF2 binaries only fits
the TF2 values.

`games` limits recipes to the sections it names. Put it at the top of the file, before the first table, to limit every
recipe of the file:

```toml
games = ["tf"]

["CNetChan::SendNetMsg"]
library = "engine"
vtable  = "CNetChan"
method  = "_ZN8CNetChan10SendNetMsgER11INetMessagebb"
```

A recipe's own `games` replaces the file's for that recipe:

```toml
games = ["tf"]

["CBaseClient::m_NetChannel"]
# This value lives in "#default" in this file.
games    = ["#default"]
library  = "engine"
function = "_ZN11CBaseClient13GetNetChannelEv"
pattern  = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

Rules:

- Names are compared literally. A `"#default"` section counts only when `"#default"` is in the list, whatever the
  section's `"#supported"` block says.
- `games` must be a non-empty array of non-empty strings.
- A top-level `games` must come before the first table. TOML puts a `games` line written after a table header into
  that table, where it becomes that recipe's own `games`.
- `games` belongs to the whole recipe. It is not allowed inside a `linux` or `linux64` subtable.
- In a recipe with [several tables](#several-recipes-for-one-value), every table that gives `games` must give the same
  list.

## Several recipes for one value

A value can have any number of recipes. Write its table as an array of tables, with the name in double brackets, once
per recipe:

```toml
[["CFrameSnapshotEntry::m_pPackedData"]]
# CreatePackedEntity stores the new pack in the entry.
library  = "engine"
function = "_ZN21CFrameSnapshotManager18CreatePackedEntityEP14CFrameSnapshoti"
pattern  = '^mov \[\w+\+\w+\*1\+(0x[0-9a-f]+)\], \w+$'

[["CFrameSnapshotEntry::m_pPackedData"]]
# GetPackedEntity returns it.
library  = "engine"
function = "_ZN21CFrameSnapshotManager15GetPackedEntityEP14CFrameSnapshoti"
pattern  = '^mov \w+, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

All recipes must succeed and give the same value. If one fails or they disagree, the value fails. The recipes of a
memory patch or an address must also find their place in the same function. If none fails but
one lacks its binary, the value is `skipped`. When the value fails, the report lists
every reading, for example:

```
failed   linux    tf       CFrameSnapshotEntry::m_pPackedData: the recipes disagree: #1: 20; #2: 24
```

**Why bother.** Two recipes that read the same member in two different functions rarely break in the same way. An
update that changes one function so that its pattern now finds the wrong number is caught by the other recipe. A
silent wrong value becomes a loud failure.

**Write two where you can.** When a second function shows the same value, give the value a second recipe that reads
it there; when none does, one recipe is fine. This holds for member offsets, sizes and the Windows values of a
recipe alike. For a memory patch or an address, the second recipe finds the same place in the same function by
another landmark: it catches a pattern that lands on the wrong instruction. A [vtable recipe](#vtable-recipes) needs
no second one: it counts the slots of the method's own symbol, so a second would count the same slots again.

Each table of the array is a complete recipe with its own keys and its own platform subtables.

## Values without a recipe, recipes without a value

- A value of the gamedata file without a recipe is left alone. You can add recipes one at a time.
- A recipe whose name has no value in the gamedata file, in the game sections the recipe applies to, is reported as
  failed. This catches typos in names:

  ```
  failed   -        -        CBaseClient::Gone: has a recipe but no offset in sourcetvmanager.games.txt
  ```

- The word "offset" in that message stands for any value, including memory patches and addresses.
- A Linux value is computed only where the file has it. A recipe without Windows tables for a value that has only
  a `windows` entry produces no output at all. The same goes for a recipe whose platform tables name only platforms
  the value does not have, such as a recipe with only `linux64 = { ... }` for a value with only a `linux` entry. A
  Windows table is different: it reports a value the file lacks as `missing`, and `--write` adds it, see
  [Windows recipes](windows-recipes.md).

## Complete example

A recipe file for SourceTV Manager's `sourcetvmanager.games.txt`, shortened. The full file, with comments on every
recipe, is [`examples/sourcetvmanager.games.recipes.toml`](../examples/sourcetvmanager.games.recipes.toml).

```toml
# The file also has "#default" and "left4dead" sections with values of the
# same names, which these TF2 recipes do not fit.
games = ["tf"]

# Vtable indices.

["CNetChan::SendNetMsg"]
library = "engine"
vtable  = "CNetChan"
method  = "_ZN8CNetChan10SendNetMsgER11INetMessagebb"

["CHLTVServer::Shutdown"]
library = "engine"
vtable  = "CBaseServer"
method  = "_ZN11CBaseServer8ShutdownEv"

# Member offsets.

["CBaseClient::m_NetChannel"]
library  = "engine"
function = "_ZN11CBaseClient13GetNetChannelEv"
pattern  = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'

["CHLTVDirector::m_nNextShotTick"]
# StartDelayMessage returns while m_nNextShotTick > gpGlobals->tickcount
# (tickcount at 0x18).
library  = "server"
function = "_ZN13CHLTVDirector17StartDelayMessageEv"
pattern  = 'mov \w+, \[\w+\+0x18\]\ncmp \[\w+\+(0x[0-9a-f]+)\], \w+$'
linux    = { add = -12 }
linux64  = { add = -24 }

# Address reads.

["CHLTVServer::m_DemoRecorder"]
library  = "engine"
function = "_ZN11CHLTVServer8ShutdownEv"
value    = "operand"
pattern  = '^(?:lea \w+, \[\w+\+|add rdi, )(0x[0-9a-f]+)\]?\n(?:.*\n){0,2}?call _ZN17CHLTVDemoRecorder13StopRecordingEv$'
```
