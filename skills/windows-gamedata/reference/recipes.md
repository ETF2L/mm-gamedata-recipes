# Recipes: writing down how a Windows value is found

A value typed in by hand is checked by nobody, and wrong again after the next game update. A **recipe** says how to
find it, so `gamedata-check` can compute it, write it and recompute it on every build. Every Windows value comes
from a recipe.

Recipes are in `<name>.recipes.toml` next to `<name>.txt`. If the file exists, add to it; never change its `linux`
parts. If it does not exist, create it. The full format is in `docs/windows-recipes.md` of the mm-gamedata-recipes
repository; this page is the short version.

## The four shapes

**A signature** (a `"Signatures"` entry). The table is named like the entry:

```toml
["CTFPlayer::Regenerate"]
library   = "server"        # the entry's "library"; "server" when it has none
windows   = {}              # the function of the entry's linux symbol
windows64 = {}
```

When `find` gives no `strong` result, name the function another way:

```toml
# by a string that only this function uses (the whole string, exactly):
windows = { text = "Item Whitelist file '%s' could not be found. All items will be allowed.\n" }

# by a place where it is called: in the Windows counterpart of the Linux function "via",
# the call that the capture group of "via_pattern" begins in.
windows = { via = "_ZN9CDemoFile11WriteCmdHeaderEhi", via_pattern = 'push 0x8\n(?:.*\n){0,2}?(call) ' }
```

**A vtable index** (an `"Offsets"` entry of a virtual function):

```toml
["CNetChan::SendNetMsg"]
library   = "engine"
vtable    = "CNetChan"                                      # the class
method    = "_ZN8CNetChan10SendNetMsgER11INetMessagebb"     # the Linux symbol in the slot
windows   = {}
windows64 = {}
```

**A member offset** (an `"Offsets"` entry of a member): a function that shows it, and a pattern over its listing
with a capture group around the number.

```toml
["CBaseClient::m_NetChannel"]
library   = "engine"
function  = "_ZN11CBaseClient13GetNetChannelEv"
pattern   = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'       # Linux
windows   = { pattern = '^mov eax, \[ecx\+(0x[0-9a-f]+)\]\nret$' }
windows64 = { pattern = '^mov rax, \[rcx\+(0x[0-9a-f]+)\]\nret$' }
```

If the file has no Linux recipe for the entry, write only the Windows part: leave out the top-level `pattern` and
put `function` and `pattern` into the `windows` and `windows64` tables.

**A place in a function** (`"MemPatches"`, `"Addresses"`): `value = "position"` (the instruction) or
`value = "operand"` (a number inside the instruction, for `"read"`), and a pattern whose capture group is on the
instruction.

```toml
["CEconItemSystem::ReloadWhitelist::nopMsg"]
library = "server"

["CEconItemSystem::ReloadWhitelist::nopMsg".windows]
function = "_ZN15CEconItemSystem15ReloadWhitelistEv"
value    = "position"
pattern  = 'push " -> %s \x27%s\x27\\n"\n(call) \[Msg\]$'
```

A platform table is written inline on **one line** (`windows = { ... }`; TOML does not allow a line break inside
the braces) or, when it gets long, as a table of its own as above: `["<name>".windows]`.

The Windows section of the entry must already be in the gamedata file (with `"verify"` and `"patch"` for a patch);
the recipe computes its `"offset"` or first `"read"`.

## Two recipes for one value

A member offset, a patch or an address can have several recipes: write the name in double brackets, once per
table. All must compute the same value, or the value fails, so an update that makes one pattern find a wrong number
fails loudly instead. Give a value a second recipe when a second function shows it (a member offset) or a second
landmark finds the same place in the same function (a patch or an address); when there is none, one is fine. The
pages of the kinds say how. A signature and a vtable index get one recipe.

```toml
[["CBaseClient::m_NetChannel"]]
# GetNetChannel returns it.
library   = "engine"
function  = "_ZN11CBaseClient13GetNetChannelEv"
pattern   = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
windows   = { pattern = '^mov eax, \[ecx\+(0x[0-9a-f]+)\]\nret$' }

[["CBaseClient::m_NetChannel"]]
# The second function, Windows only.
library   = "engine"

["CBaseClient::m_NetChannel".windows]
function  = "<the second Linux symbol>"
pattern   = '<the pattern over its Windows listing>'
```

A table without its own `function` and `pattern` reads Windows only and leaves the Linux values alone. A
`["<name>".windows]` header after a `[["<name>"]]` table belongs to that table.

## Writing a pattern

The pattern is a regular expression over the Windows listing that `gamedata-utils disassemble` prints (the text
after the bytes column, one instruction per line, lines joined by `\n`).

- Anchor on landmarks, which the listing shows by name: `call \[Msg\]`, `push "item_whitelist"`,
  `call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv`, `vtable:CTFPlayer`.
- Never match on `sub_...`, on addresses like `0x10a7cec4`, or on jump targets.
- Allow any register where it does not matter: `\w+`.
- Skip a few instructions with `(?:.*\n){0,6}?`.
- The first capture group marks the result: the number (`(0x[0-9a-f]+)`), or anything on the line of the
  instruction for `position` (`(jz)`, `(call)`).
- The pattern must match exactly once in the function, or give `nth`.
- Write patterns in single quotes (TOML literal strings). A single quote inside is `\x27`. The `\n` inside a string
  of the listing is `\\n` in the pattern.

## Then

```
gamedata-check --write <dir> <file>
```

computes every recipe and writes the values. A line `failed ...` names the recipe's problem (the pattern matches 0
or 2 times, the counterpart has only weak evidence): fix the recipe. `ok` or `written` means the value is the one
its recipe computes.

A value you cannot write a recipe for (two instructions could be the one, no landmark nearby) is one you are
guessing: leave it out and report it.
