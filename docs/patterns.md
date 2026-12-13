# Disassembly and patterns

A member recipe runs a regular expression over the disassembly of one function. This page describes exactly what that
disassembly looks like, how patterns are matched, and how to write patterns that keep working across game updates.

**On this page**

- [Printing a listing](#printing-a-listing)
- [The listing format](#the-listing-format)
- [Symbols in the listing](#symbols-in-the-listing)
- [How patterns are matched](#how-patterns-are-matched)
- [The capture group](#the-capture-group)
- [Writing patterns that survive updates](#writing-patterns-that-survive-updates)
- [Pattern cookbook](#pattern-cookbook)

## Printing a listing

Print the listing a recipe sees with `gamedata-check --disassemble`:

```
$ gamedata-check --disassemble ~/tf2-server server linux _ZN13CHLTVDirector12GetPVSEntityEv
b89600  push ebp
b89601  mov ebp, esp
b89603  mov eax, [ebp+0x8]
b89606  pop ebp
b89607  mov eax, [eax+0x1c]
b8960a  ret
```

The arguments are the server folder, the library (`engine` or `server`), the platform (`linux` or `linux64`) and the
mangled function name.

The address in front of each line is only printed for your orientation. **The pattern never sees it.** What the
pattern sees is the text after the two spaces, one line per instruction:

```
push ebp
mov ebp, esp
mov eax, [ebp+0x8]
pop ebp
mov eax, [eax+0x1c]
ret
```

## The listing format

| Property | Example |
|---|---|
| One instruction per line, each line ends in `\n` | `mov eax, [eax+0x1c]\n` |
| Intel syntax: destination first | `mov eax, [eax+0x1c]` loads from memory into `eax` |
| Lowercase hexadecimal with `0x`, no leading zeros (except unnamed addresses, see below) | `0x1c`, not `0x0000001C` or `1Ch` |
| A space after each comma | `cmp edx, 0x86dff0` |
| Negative displacements with a minus sign | `mov [ebp-0x1c], eax` |
| Memory operand size when it cannot be told from the other operand or differs from it | `movzx eax, byte ptr [eax+0xc58]`, `movq xmm0, qword ptr [rdi+0x34]` |
| 64-bit code uses 64-bit register names | `mov rax, [rdi+0xe0]` |

The listing covers the whole function, from its symbol's address to its end as recorded in the symbol table. Code
that GCC moved into a separate `<function>.cold` symbol, typically error paths, is not part of it.

## Symbols in the listing

Absolute addresses are replaced by the names of the symbols at them. This is what makes patterns readable and stable:

| What | 32-bit example | 64-bit example |
|---|---|---|
| Call of a function in the same binary | `call _ZN19CClientFrameManager14GetClientFrameEib` | same |
| Call of an imported function | `call Msg` | `call Msg` |
| Jump to another function (tail call) | `jmp _ZN19CTFInventoryManager19GetBaseItemForClassEii` | same |
| Global variable | `mov eax, [g_pGameRules]` (code built without `-fPIC` only) | `lea r14, [g_pGameRules]` (rip-relative) |

Details:

- Imported functions show their own name whether the call goes through a PLT stub (in `.plt`, or `.plt.got` for
  functions whose address is also taken) or, in code built without `-fPIC` like older 32-bit builds of `server_srv.so`,
  through a call displacement the loader fills in.
- 32-bit code built with `-fPIC` reaches globals relative to a register that holds the GOT address, as in
  `lea eax, [ebx+0xabba4]`. These operands show no names and their numbers change with every build: anchor elsewhere.
- When several symbols share an address, all names are shown, sorted and joined by `|`.
- An address without a symbol, such as a jump target inside the same function, is shown as a number padded to the
  pointer size: `jnz 0x00f17c50` in 32-bit code, `jnz 0x0000000000fb9df8` in 64-bit code. These numbers change with
  every build. Never match on them.

## How patterns are matched

Patterns are [PCRE2](https://www.pcre.org/current/doc/html/pcre2pattern.html) regular expressions with Perl syntax,
compiled in multiline mode:

| Construct | Meaning in a listing |
|---|---|
| `^` | start of an instruction's line |
| `$` | end of an instruction's line |
| `\n` | the line break between two instructions |
| `.` | any character except the line break, so `.*` never leaves the line |
| `(?:.*\n){0,6}?` | skip zero to six whole instructions, as few as possible |

All matches in the function are collected, left to right, without overlapping. Without `nth`, there must be exactly
one. With `nth = n`, the nth match counts. See [Choosing a match with nth](recipes.md#choosing-a-match-with-nth).

Matching is limited, so that a pattern that backtracks badly fails instead of hanging the tool or the server. A
pattern containing `(?:(?:.*\n)*)*` fails its recipe with a message like "match limit exceeded". Bound your repetitions:
`(?:.*\n){0,6}?` instead of `(?:.*\n)*`.

## The capture group

The **first** capture group, the one whose opening parenthesis comes first, marks the result. Use non-capturing groups
`(?:...)` for everything else, or make sure they come after the value:

```toml
# Wrong: the first group captures "lea" or "add", not the number.
pattern = '^(lea|add) \w+, (0x[0-9a-f]+)$'

# Right: the alternation is a non-capturing group.
pattern = '^(?:lea|add) \w+, (0x[0-9a-f]+)$'
```

What the group must capture depends on the recipe's `value`:

| `value` | The group should capture |
|---|---|
| `"number"` | the number, such as `0xc4`. If the group does not take part in the match, the value is 0 |
| `"position"` | anything on the line of the instruction you want, usually its mnemonic: `(jz)`, `(call)` |
| `"operand"` | the number as it appears in the instruction: displacement or immediate (sign-extended immediates do not work, see [position or operand](mempatches-and-addresses.md#position-or-operand)). For a 64-bit operand relative to the instruction, the address the listing shows: `(0x[0-9a-f]+)` in `mov rax, [0x1d3f8c0]` |

To capture a negative displacement, include the sign: `\[\w+\+?(-?0x[0-9a-f]+)\]` captures `-0x1c` from
`[ebp-0x1c]`.

## Writing patterns that survive updates

A recipe is only useful if it still finds the right number after Valve rebuilds the game. Compilers reorder code,
pick other registers and inline functions differently between builds. These habits help:

**Anchor on names.** A call to a named function or a global variable is the most stable landmark in a listing. Find
the instruction you need relative to such a call:

```toml
pattern = 'call _ZN19CClientFrameManager14GetClientFrameEib\n(?:.*\n){0,6}?cmp \[\w+\+(0x[0-9a-f]+)\], [er]ax$'
```

A call of a function that shares its address with another shows both names, as in
`call _ZN9KeyValuesC1EPKc|_ZN9KeyValuesC2EPKc`. An anchor like `call _ZN9KeyValuesC1EPKc\n` then fails; write
`call _ZN9KeyValuesC1EPKc[^\n]*\n` to allow further names.

**Allow any register.** Write `\w+` instead of `eax` unless the register is fixed by the calling convention, such as
the return value in `eax`/`rax` or the first argument in `rdi` on 64-bit.

**Skip stack arguments on 32-bit.** 32-bit code loads its arguments from `[ebp+0x8]` and up. `(?!ebp)` after the
opening bracket excludes them:

```toml
pattern = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

**Cover both platforms in one pattern** where the code has the same shape: `[er]ax` matches `eax` and `rax`. Where the
shapes differ, give each platform its own pattern in a
[platform table](recipes.md#platform-tables-linux-and-linux64).

**Keep gaps small and lazy.** `(?:.*\n){0,3}?` skips up to three instructions. A wide gap like `{0,50}` can bridge into
unrelated code after an update.

**Prefer exactly one match.** Leave out `nth` when you can. A pattern that must match once fails loudly when it
becomes ambiguous; `nth = 2` silently follows whatever comes second.

**Add a second recipe wherever you can.** Two recipes that read the same member in different functions protect
each other, see [Several recipes for one value](recipes.md#several-recipes-for-one-value). When only one function
shows the value, one recipe is fine.

**Test against older builds.** If you can get binaries of earlier builds, run `gamedata-check` against each. A pattern
that worked across the last few updates is likely to survive the next one. Older builds can be downloaded with
DepotDownloader and a manifest ID from [SteamDB](https://steamdb.info/depot/232256/manifests/); older manifests need a Steam login.
See [gamedata-check examples](gamedata-check.md#examples) for the command.

## Pattern cookbook

Starting points for common situations. Adjust them to the listing you actually see.

### A getter that returns a member

```
mov eax, [ebp+0x8]
mov eax, [eax+0xc4]
ret
```

```toml
pattern = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

### A getter that returns the address of a member or base class

```
mov eax, [ebp+0x8]
add eax, 0x4
ret
```

On 64-bit the same function is often `lea rax, [rdi+0x8]` followed by `ret`. One pattern for both:

```toml
pattern = '^(?:add eax, |lea rax, \[rdi\+)(0x[0-9a-f]+)\]?\nret$'
```

### A member compared with a global

`CHLTVDirector::StartDelayMessage` compares `m_nNextShotTick` with `gpGlobals->tickcount`, which is at `0x18`:

```
mov edx, [eax]
mov eax, [edx+0x18]
cmp [esi+0x34], eax
```

```toml
pattern = 'mov \w+, \[\w+\+0x18\]\ncmp \[\w+\+(0x[0-9a-f]+)\], \w+$'
```

### A member used right after a call

```
call _ZN19CClientFrameManager14GetClientFrameEib
add esp, 0x10
test eax, eax
jz 0x00107630
mov edx, [ebp+0x8]
cmp [edx+0x5354], eax
```

```toml
pattern = 'call _ZN19CClientFrameManager14GetClientFrameEib\n(?:.*\n){0,6}?cmp \[\w+\+(0x[0-9a-f]+)\], [er]ax$'
```

### A Vector returned in registers (64-bit)

```
push rbp
mov rbp, rsp
mov eax, [rdi+0x3c]
movq xmm0, qword ptr [rdi+0x34]
```

```toml
linux64 = { pattern = '^movq xmm0, qword ptr \[rdi\+(0x[0-9a-f]+)\]$' }
```

### An access with no displacement

The first member of an object is read as `[eax]`, without `+0x...`. Make the displacement optional; an unmatched
capture group gives 0:

```toml
pattern = '^mov eax, \[eax(?:\+(0x[0-9a-f]+))?\]\nret$'
```

### An instruction to patch

For `value = "position"`, capture the mnemonic of the instruction:

```
call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv
test al, al
jz 0x00f17c60
```

```toml
value   = "position"
pattern = 'call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv\n(?:.*\n){0,3}?test al, al\n(jz) '
```

More on patches in [Memory patches and addresses](mempatches-and-addresses.md).
