# Recipes: writing down how a Linux value is found

A number typed in by hand is checked by nobody, and wrong again after the next game update. A **recipe** says how to
find it, so `gamedata-check` can compute it, compare it with the file and recompute it on every build.

Recipes are in `<name>.recipes.toml` next to `<name>.txt`. If the file exists, add to it; never change its `windows`
and `windows64` parts. If it does not exist, create it. The full format is in `docs/recipes.md` of the
mm-gamedata-recipes repository; this page is the short version.

## The three shapes

Every table is named like the value in the gamedata file, in quotes and brackets, because names contain `::`.

**A vtable index** (an `"Offsets"` entry of a virtual function):

```toml
["CNetChan::SendNetMsg"]
library = "engine"                                      # engine_srv.so; "server" for server_srv.so
vtable  = "CNetChan"                                    # the class whose vtable holds the method
method  = "_ZN8CNetChan10SendNetMsgER11INetMessagebb"   # the mangled name of the function in the slot
```

**A member offset** (an `"Offsets"` or `"Keys"` entry of a member): a function that shows it, and a pattern over its
listing with a capture group around the number.

```toml
["CBaseClient::m_NetChannel"]
# GetNetChannel returns it.
library  = "engine"
function = "_ZN11CBaseClient13GetNetChannelEv"
pattern  = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

**A place in a function** (`"MemPatches"`, `"Addresses"`): `function` is the symbol of the entry's signature,
`value = "position"` (where the instruction starts, for a patch) or `value = "operand"` (where the number inside
the instruction starts, for a `"read"`), and a pattern whose capture group is on the instruction.

```toml
["CTFPlayer::GetLoadoutItem::nopnop"]
# The branch on IsInTournamentMode's result.
library  = "server"
function = "_ZN9CTFPlayer14GetLoadoutItemEiib"
value    = "position"
pattern  = 'call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv\n(?:.*\n){0,3}?test al, al\n(jz) '
```

Start each recipe with a comment that says, in words, what the pattern finds ("GetNetChannel returns it", "the branch
on IsInTournamentMode's result"). The next person who has to fix it after an update needs that sentence.

## Platform tables: linux and linux64

The keys of a recipe apply to both platforms. When the 64-bit code looks different, override keys for one platform in
a table, written on **one line** (TOML does not allow a line break inside braces). Any key can be overridden: a
`pattern`, an `add`, or the `function` itself, when its mangled name differs on 64-bit (`...Ei` for an `int`
argument, `...El` for a `long`):

```toml
["CHLTVDirector::m_vPVSOrigin"]
library  = "server"
function = "_ZN13CHLTVDirector12GetPVSOriginEv"
linux    = { pattern = '^mov \w+, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nmov \[eax\], ', add = -12 }
linux64  = { pattern = '^movq xmm0, qword ptr \[rdi\+(0x[0-9a-f]+)\]$', add = -24 }
```

**Once a recipe has a platform table, it applies only to the platforms that have one.** A recipe with only
`linux64 = { function = "..." }` computes nothing for `linux`, and `gamedata-check` prints no line for it, without
an error. To keep a platform with nothing to override, give it an empty table: `linux = {}`. When a table gets
long, write it as a table of its own, `["<name>".linux64]`, with its keys on the lines below.

## The games line

A recipe applies to every game section of the gamedata file. When the file has a `"tf"` section next to others, put
this line at the very top of the recipe file, before the first table:

```toml
games = ["tf"]
```

A recipe for a value that is only in `"#default"` gets its own line, which replaces the file's for that recipe:

```toml
["CBaseClient::m_NetChannel"]
games    = ["#default"]
library  = "engine"
function = "_ZN11CBaseClient13GetNetChannelEv"
pattern  = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

## Two recipes for one value

A value can have several recipes, each a complete table. Write the name in double brackets, once per recipe:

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

All recipes must compute the same number, or the value fails. Two functions rarely break the same way in an update,
so a second recipe turns a silently wrong number into a loud failure. When a name has a recipe already and you add
one, turn every table of that name into `[["<name>"]]`.

**Write two where you can, one where you cannot.** Every value except a vtable offset gets a second recipe when a
second function shows it:

| The value | The second recipe |
|---|---|
| a member offset | reads the member in another function (the page's step 1 lists the candidates) |
| a size | reads the stride in another loop or index computation |
| a patch or an address | finds the same place in the same function by another landmark (both must find their place in that function) |
| a vtable offset | none: the tool counts the slots of the method's own symbol; a second recipe would count the same |

A second recipe that reads the same function with another pattern is no second recipe: one change of that function
breaks both. When nothing else shows the value, keep one recipe and say so in the report.

## Writing a pattern

The pattern is a regular expression over the listing that `gamedata-check --disassemble` prints, **without the
address column**: one instruction per line, lines joined by `\n`. `^` and `$` are the start and end of a line.

```
$ gamedata-check --disassemble <dir> engine linux _ZN11CBaseClient13GetNetChannelEv
3c2d0  push ebp
3c2d1  mov ebp, esp
3c2d3  mov eax, [ebp+0x8]
3c2d6  pop ebp
3c2d7  mov eax, [eax+0xc4]
3c2dd  ret
```

The pattern sees `push ebp\nmov ebp, esp\nmov eax, [ebp+0x8]\npop ebp\nmov eax, [eax+0xc4]\nret`.

- **Capture the number with `(0x[0-9a-f]+)`.** Never write the number itself into the pattern (`(0xc4)`): such a
  recipe "proves" whatever number you typed, and keeps finding nothing after an update instead of the new number.
- The first capture group marks the result. Use `(?:...)` for every other group.
- Anchor on landmarks the listing shows by name: `call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv`,
  `call Msg`, `ret`, a global variable by name (`[mp_tournament]`, 64-bit only).
- **Texts are not in the pattern's listing.** `gamedata-utils disassemble` shows `; "item_whitelist"` after an
  instruction, but that note is not part of what the pattern sees: on 32-bit the line is `lea eax, [ebx-0x582d74]`,
  on 64-bit `lea rsi, [0x0000000001621ab3]`, numbers that change with every build. Anchor on the call that follows
  the text instead.
- Never match addresses (`0x00bd5a5c`), jump targets or the `[ebx-0x...]` numbers of 32-bit code: they change with
  every build.
- **Allow any register: `\w+`.** Name a register only where the calling convention fixes it: the return value right
  before `ret` (`[er]ax`; it matches `eax` and `rax`, so one pattern can fit both platforms), the 64-bit arguments
  (`rdi`, `rsi`, `edx`, ...), `ebp`. Registers the compiler picked (`esi`, `edi`, `ebx`, `r12`, ...) change from build
  to build, and a pattern that names them stops matching.
- On 32-bit, the function's arguments are read from `[ebp+0x8]`, `[ebp+0xc]`, ...: `\[(?!ebp)\w+\+` skips them.
- Skip a few instructions with `(?:.*\n){0,6}?`. Keep the gap small: a wide one bridges into unrelated code after an
  update.
- A call of a function that shares its address with another shows both names:
  `call _ZN9KeyValuesC1EPKc|_ZN9KeyValuesC2EPKc`. Write `call _ZN9KeyValuesC1EPKc[^\n]*\n` to allow that.
- The pattern must match exactly once in the function. When the same instruction is there several times (four
  `call Msg`), make the pattern longer first: add the instruction right before or after yours that the others do not
  have (`(call) Msg\nmov esi, \[esi\+0x14\]`). A member offset like `[esi+0x14]` is a fair second anchor next to a
  named call: it stays put until the class changes. Only when nothing nearby tells them apart, take `nth = 2` (the
  second match, counted from the start of the function).
- When the capture group holds a mnemonic, end it the way the line goes on: `(jz) ` with a space and then nothing,
  since the jump target that follows changes with every build; `(call) Msg$` with the called name.
- Write patterns in single quotes (TOML literal strings), so backslashes stay as they are. A single quote inside is
  `\x27`.

## add

`add = <number>` is added to what the pattern captures. Use it only when you can name why the number in the code is
not the number the file wants: the file's comments or the recipe file say so ("the offset counts from the
IHLTVDirector part, which starts 12 bytes in", `add = -12`), or the thunk names of the function show that distance
([member-offsets.md](member-offsets.md), "Offsets that count from a base class"). Never use `add` to bridge the gap
between a number you found and the file's number: that gap means you found the wrong number.

## Then

```
gamedata-check <dir> <file>
```

computes every recipe and compares. `ok` means the recipe computes the file's number. A line `failed ...` names the
recipe's problem: fix the recipe. A recipe you cannot make `ok` without guessing is removed, and the value goes into
the report.
