# gamedata-utils

`gamedata-utils` is the workbench for writing recipes. It proposes the Linux and Windows recipes it can prove by
itself, and it looks into the binaries: Linux symbols, the texts and callers of a function, and annotated listings of
either system. For the [Windows tables of recipes](windows-recipes.md) it does more: Windows binaries carry no
function names, so the tool takes the Linux binaries of the same build as its guide, pairs Linux functions with their
Windows counterparts, tells you how sure it is and prints the Windows listing that patterns match.

It only looks. [`gamedata-check`](gamedata-check.md) evaluates the recipes: it checks the values of a gamedata file
and writes them.

Releases ship it in the same archive as `gamedata-check`, statically linked, see
[Installing](gamedata-check.md#installing).

For step-by-step procedures that an AI model or a newcomer can follow, see the skills in
[`skills/linux-gamedata/`](../skills/linux-gamedata/SKILL.md) (the Linux values of a gamedata file) and
[`skills/windows-gamedata/`](../skills/windows-gamedata/SKILL.md) (its Windows side).

**On this page**

- [Usage](#usage)
- [The server directory](#the-server-directory)
- [propose: the recipes a file still lacks](#propose-the-recipes-a-file-still-lacks)
- [find: the Windows counterpart of a Linux function](#find-the-windows-counterpart-of-a-linux-function)
- [vtable: indices on both systems](#vtable-indices-on-both-systems)
- [disassemble: annotated listings](#disassemble-annotated-listings)
- [signature and scan](#signature-and-scan)
- [symbols, strings and xrefs](#symbols-strings-and-xrefs)
- [Exit codes](#exit-codes)
- [How counterparts are found](#how-counterparts-are-found)
- [Limits](#limits)

## Usage

```
gamedata-utils propose <server-dir> <path/name.txt>
gamedata-utils find <server-dir> <library> <windows|windows64> <linux-symbol>
gamedata-utils vtable <server-dir> <library> <windows|windows64> <class> [<regex>]
gamedata-utils disassemble <server-dir> <library> <platform> <function> [<first-offset> [<last-offset>]]
gamedata-utils signature <server-dir> <library> <windows|windows64> <address>
gamedata-utils scan <server-dir> <library> <windows|windows64> <signature>
gamedata-utils symbols <server-dir> <library> <linux|linux64> <regex>
gamedata-utils strings <server-dir> <library> <platform> <regex>
gamedata-utils xrefs <server-dir> <library> <platform> <function>
```

| Argument | Values |
|---|---|
| `<library>` | `engine` or `server` |
| `<platform>` | `linux`, `linux64`, `windows` or `windows64` |
| `<function>` | Linux: a mangled symbol, or an address in hex. Windows: an address in hex (`10398640`, `0x10398640`, `sub_10398640`) or a signature that matches once (`'\x55\x8B\xEC...'`) |
| `<regex>` | an ECMAScript regular expression |

`windows` is always compared with `linux`, `windows64` with `linux64`. Put signatures and regular expressions in
single quotes so that the shell keeps the backslashes.

The tool is built with `gamedata-check`, see [Contributing](../CONTRIBUTING.md#building).

## The server directory

`<server-dir>` is laid out like a dedicated server. Next to the four Linux binaries of
[gamedata-check](gamedata-check.md#the-server-directory), the tool reads the Windows ones. The commands that look
at Linux binaries alone (`propose` for Linux values, `disassemble`, `symbols`, `strings` and `xrefs` on a Linux
platform) need no Windows binaries:

| Library | Platform | Path |
|---|---|---|
| `engine` | `windows` | `<server-dir>/bin/engine.dll` |
| `engine` | `windows64` | `<server-dir>/bin/x64/engine.dll` |
| `server` | `windows` | `<server-dir>/tf/bin/server.dll` |
| `server` | `windows64` | `<server-dir>/tf/bin/x64/server.dll` |

**Both systems must be of the same build.** `scripts/fetch-binaries.sh <server-dir>` downloads all eight binaries of
the current build of the TF2 dedicated server (depots 232256 and 232255 of app 232250), anonymously, with
DepotDownloader, which it installs when needed, and checks that each is an ELF or PE file. It also downloads the
build's `tf/steam.inf`, whose `PatchVersion` names the build. It needs bash, curl and unzip. With the manifests of an
older build and a Steam account it downloads that build (without `tf/steam.inf`), see
[Testing against older builds](windows-recipes.md#testing-against-older-builds). The download is the one the
[GitHub Action](github-action.md) runs.

Reading a pair of binaries takes a few seconds; every command does it anew.

## propose: the recipes a file still lacks

```
$ gamedata-utils propose ~/tf2-server sourcetvmanager.games.txt
# Signatures/host_client, windows and windows64: no recipe. the Linux binary has no function host_client

# The signature of the entry's Linux symbol's counterpart.
["CHLTVServer::BroadcastEventLocal"]
library   = "engine"
windows   = {}
windows64 = {}
...
# The index of CNetChan::SendNetMsg(INetMessage&, bool, bool) in the vtable of CNetChan.
["CNetChan::SendNetMsg"]
games     = ["tf"]
library   = "engine"
vtable    = "CNetChan"
method    = "_ZN8CNetChan10SendNetMsgER11INetMessagebb"
windows   = {}
windows64 = {}

# CBaseClient::m_NetChannel, windows and windows64: no recipe. No vtable index the tool can prove: for a member offset, write a member recipe (function, pattern).
# CBaseClient::GetNetChannel() returns it.
["CBaseClient::m_NetChannel"]
games     = ["tf"]
library   = "engine"
function  = "_ZN11CBaseClient13GetNetChannelEv"
pattern   = '^mov [er]ax, \[(?!e[bs]p)\w+\+(0x[0-9a-f]+)\]\n(?:pop ebp\n)?ret$'
...
# CHLTVDirector::m_iPVSEntity, linux and linux64: no recipe. No vtable index and no getter or setter the tool can prove: write a member recipe (function, pattern).

# 17 recipes proposed, 36 values without a recipe left to work out.
```

The output is recipe text: paste it into `<name>.recipes.toml` (or redirect it there for a file without recipes),
then run `gamedata-check`. For every value of the file that no recipe computes yet, on each platform the server
folder has binaries for, it prints one of two things (and for a member offset with one reading, a second table when
it can prove one):

| Output | Meaning |
|---|---|
| A recipe table | The tool can prove the value by itself. Paste the table |
| A comment `# <name>, <platforms>: no recipe. <why>` | It cannot. The comment says what stands in the way; write the recipe yourself |

What it can prove:

- **A Windows signature** of an entry with a Linux `@symbol`, when the evidence for that symbol's Windows counterpart
  is strong and the function has a unique signature: a table with empty Windows tables. The Linux symbol and the
  Windows signature must be looked up in one library; a Windows table names its `library` when it is not the
  table's. A Linux signature is a symbol: nothing to propose.
- **A vtable index**: an offset (or a key with platform sections) named `Class::Method`, or only `Method`, whose Linux
  value in the file is the index of a function of that name in the Linux vtable of the class or of one it inherits
  from (for a bare `Method`: of every class that has one there, which must agree on the Windows index). Primary
  vtables come first; only then the vtable of a second base's part of the class, as for `CBaseClient::GetPlayerSlot`
  at 15 in the vtable of `CBaseClient`'s `IClient` part, which gets a `part` line. For Windows, the first of them
  that gives a Windows index counts. When a primary vtable has the function at the file's Linux index as well but no
  Windows slot for it (GCC gives an override of a second base's function a slot in the primary vtable, MSVC does
  not), the part's Windows index is the only one the function has there, and the part's recipe is proposed. The
  table is a complete [vtable recipe](recipes.md#vtable-recipes): one table for the Linux values
  and, with Windows tables, the Windows ones. When it does not give the file's value on one of the Linux platforms, the table names the Linux
  platforms it does give it on (`linux = {}`), so that it applies to those alone.
- **A Linux member offset** of a member `Class::m_<prefix><Name>` (`m_iHealth`, `m_NetChannel`) whose class, or a
  class it inherits from, has a getter `Get<Name>`, `Is<Name>` or `<Name>` without parameters, or a setter
  `Set<Name>` with one, of the plain shape: the getter returns the member (`mov eax, [eax+0xc4]` / `ret`), the setter
  stores its argument into it. The table is a [member recipe](recipes.md#member-recipes) with the pattern for that
  shape, per platform when the two differ. When two accessors of different functions prove the value (a getter and
  a setter, or one in the class and one in a class it inherits from), it writes a table for each, so that each
  platform has two readings that must agree, see
  [Several recipes for one value](recipes.md#several-recipes-for-one-value). A member offset whose recipe reads it
  once, from a function, gets a table of another accessor when there is one.

Linux values are proposed only when the recipe computes the value the file has, the way `gamedata-check` computes
it. Other member offsets, offsets that count from a base class part, and the places of patches and addresses need a
recipe with a pattern from you.

When a name has a recipe already, `propose` writes the new recipe as another table of it, after one comment that says so
(a member offset's tables keep the comment that names their accessor): write every table of the name as `[["<name>"]]`,
see [Several recipes for one value](recipes.md#several-recipes-for-one-value). So does it when it proposes two tables of
one name itself (a signature and an offset named alike, or two accessors of a member). A new recipe gets a `games` line
when the entry is not in the `"tf"` section, or when another section the check reads has a value of the same name, and
the name has no recipe yet. Every table `propose` writes computes, in `gamedata-check`, the value it was proven for. In
a file without `linux64` values, the `linux` symbol or index is the reference for `windows64` as well.

A platform the server folder has no binary for is left out, and the line before the count names it:

```
# No binaries for windows and windows64 in /srv/tf2: no recipes proposed for them.
```

## find: the Windows counterpart of a Linux function

```
$ gamedata-utils find ~/tf2-server engine windows _ZN11CBaseClient13GetNetChannelEv
linux      _ZN11CBaseClient13GetNetChannelEv
           CBaseClient::GetNetChannel()
           at 0x3c2d0, 14 bytes
candidate  sub_10083270  strong
           at 0x10083270, 7 bytes
           - vtable of CBaseClient at +4: Linux index 19, Windows index 18
           - vtable of CGameClient at +4: Linux index 19, Windows index 18
           signature  \x8B\x81\xC0\x00\x00\x00\xC3  (unique)
result     strong: sub_10083270 is the Windows function
```

Up to five candidates, best first, each with its evidence and its signature. The `result` line is `strong` (take
it), `weak` (compare the candidates with the Linux function first) or `none`.

## vtable: indices on both systems

```
$ gamedata-utils vtable ~/tf2-server server windows CTFPlayer 'GiveNamedItem'
vtable     CTFPlayer, primary (Linux at +0, Windows at +0)
slots      Linux 497, Windows 490
translation  reliable: it accounts for every Windows slot
linux  windows  windows function  linux function
414    413      sub_102e4370      CBasePlayer::GiveNamedItem(char const*, int)  [_ZN11CBasePlayer13GiveNamedItemEPKci]
494    487      sub_104f6270      CTFPlayer::GiveNamedItem(char const*, int, CEconItemView const*, bool)  [_ZN9CTFPlayer13GiveNamedItemEPKciPK13CEconItemViewb]
```

Every vtable of the class, the primary one first, with the Linux index, the Windows index and the Windows function
of each slot. The optional regular expression keeps only the rows it matches, ignoring case. The vtable of a second
base's part names that base, as a recipe's [`part`](recipes.md#the-vtable-of-a-second-base-part) does:

```
vtable     CBaseClient, IClient part (Linux at +4, Windows at +4)
```

When no base names the part alone (a base the class holds twice), or the class is in a namespace or a template, the
line says `of a second or later base class`.

The Linux vtables of a class pair with its Windows vtables rank by rank: the primary one with the Windows vtable at
offset 0, the n-th one with the Windows vtable at the n-th offset. `no Windows vtable` means Windows has none at that
rank.

The Windows index is computed from the Linux vtable by the rules by which the two compilers differ: one destructor
slot where Linux has two, overloads grouped and reversed, and no slot in the primary vtable for a function that
overrides one of a second base class. `translation reliable` means the result has exactly as many slots as the
Windows vtable. When it does not, take no index from it without confirming the function with `find`. The command is
reliable (exit code 0) only when every vtable it prints is: the same rule decides which indices `gamedata-check`
computes and which vtables pair functions for `find`.

## disassemble: annotated listings

```
$ gamedata-utils disassemble ~/tf2-server server windows sub_103c2540 1a1 1ad
; sub_103c2540 at 0x103c2540, 490 bytes
; is CEconItemSystem::ReloadWhitelist()
; address  +offset  bytes  instruction  ; what it refers to
103c26e1  +1a1   50                       push eax
103c26e2  +1a2   68 50 9C 82 10           push " -> %s '%s'\n"
103c26e7  +1a7   FF 15 EC 52 74 10        call [Msg]
103c26ed  +1ad   83 C4 0C                 add esp, 0xc
```

The listing of one function of either system: address, offset from the function's start, bytes, the instruction as
in [Disassembly and patterns](patterns.md#the-listing-format), and a note on what it refers to. A Windows listing
shows the landmarks in the instruction itself, since nothing there has a name of its own: imported functions
(`call [Msg]`), the text of strings (`push "item_whitelist"`), the Linux symbol of a called function the tool has
paired (with its readable name as the note), the class of a vtable (`vtable:CTFPlayer`), and `sub_<address>` for
any other function. This is the text the patterns of [Windows recipes](windows-recipes.md) match.

The two optional offsets, in hex, limit the listing to the instructions between them. For a Linux function, the
part GCC moved into `<symbol>.cold` follows the function when no offsets are given.

The patterns of Linux recipes match the listing of
[`gamedata-check --disassemble`](gamedata-check.md#printing-a-functions-disassembly), which has no notes.

## signature and scan

```
$ gamedata-utils signature ~/tf2-server server windows sub_104f5200
function   sub_104f5200 at 0x104f5200, 491 bytes
signature  \x55\x8B\xEC\x83\xEC\x10\x53\x56\x8B\xF1\x8B\x0D
length     12 bytes, 12 of them fixed
result     unique: it matches only here
```

`signature` makes the shortest signature of whole instructions from the address on that matches nowhere else in the
binary and has at least eight fixed bytes when the function has that many. Relocated addresses, four-byte call and
jump distances and, on 64-bit, displacements relative to the instruction become `\x2A`. The address may lie inside a
function. When the code from there to the end of the function is in the binary several times, there is no unique
signature and the result says so.

`scan` counts where a signature matches, the way SourceMod reads it (`\xHH` is a byte, `\x2A` any byte), and names
each place.

## symbols, strings and xrefs

| Command | Prints |
|---|---|
| `symbols <server-dir> <library> <linux\|linux64> <regex>` | The function symbols of a Linux binary whose mangled or readable name matches |
| `strings <server-dir> <library> <platform> <regex>` | The texts in the binary that match, each with the functions that refer to it |
| `xrefs <server-dir> <library> <platform> <function>` | The functions that call the function, jump to it or take its address, and the vtables it is in |

Each prints at most 40 matches. `xrefs` on a Linux binary names the vtable of a second base's part by that base, as
`part` names it, and otherwise (a base the class holds twice, a class in a namespace or a template) by its offset in
the class. A Windows binary names no bases, so there it is always the
offset. Linux, then Windows:

```
in vtable        CBaseClient, IClient part, index 15
```

```
in vtable        CBaseClient at +4, index 14
```

A function that overrides one of a second base is in that part's vtable through a thunk: run `xrefs` on the thunk
(`_ZThn4_...`, which `symbols` finds) to see that slot.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | `propose`: every value on the platforms with binaries has or gets a recipe. `find`: a strong result. `signature`, `scan`: unique. `vtable`: reliable. The other commands: something was found |
| 1 | `propose`: values without a recipe are left to work out. `find`: weak or none. `signature`, `scan`: not unique. `vtable`: not reliable. The other commands: nothing was found |
| 2 | A file could not be read or parsed, or the command line is wrong |

Errors are printed on standard error, prefixed with `gamedata-utils:`. See
[Troubleshooting](troubleshooting.md#gamedata-utils).

## How counterparts are found

Three kinds of evidence, in this order of weight:

1. **Vtables.** Windows binaries name the class of every vtable (run-time type information), Linux binaries name
   vtables and the functions in them. A Linux slot translates to a Windows slot; when the translation accounts for
   every slot of the Windows vtable, each pair of slots is a pair of functions.
2. **Texts.** A string that exactly one function refers to in each binary pairs the two, when the rest of their
   texts mostly agrees.
3. **Calls.** A Linux and a Windows function whose callers and callees are mostly pairs already known are a pair
   themselves. This is repeated a few times, each round building on the last.

A candidate is `strong` when a vtable pairs it, when texts do without another candidate competing, or when at
least four known callers and callees agree, they are at least 70% alike and the next candidate is at most half as
good. Everything else is `weak`.

## Limits

- Team Fortress 2 only, like the rest of the project.
- A function that MSVC inlined into its callers has no counterpart; `find` then finds nothing or only weak
  candidates.
- Functions the linker folded into one share their address: what is found for one holds for all of them, and a
  folded Linux function may pair with several Windows functions.
- The vtable of a second or later base class is translated without knowing that base's own ancestry; `vtable` says
  when the result does not fit.
- The tool computes nothing into a gamedata file: values come from recipes, which `gamedata-check` evaluates.
- Everything about Windows binaries needs the Linux binaries of the same build next to them.
