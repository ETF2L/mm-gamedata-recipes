# MemPatches and Addresses: a place inside a function

Both name a function by a signature of the `"Signatures"` section and a place in it, counted in bytes from where the
signature matches:

```
"MemPatches"
{
	"CEconItemSystem::ReloadWhitelist::nopnop"
	{
		"signature"	"CEconItemSystem::ReloadWhitelist"
		"linux"
		{
			"offset"	"48h"
			"verify"	"\x74\x64"
			"patch"		"\x90\x90"
		}
		"windows"
		{
			"offset"	"45h"
			"verify"	"\x74\x73"
			"patch"		"\x90\x90"
		}
	}
}
```

The Windows function is other machine code than the Linux one: other offsets, often other instructions. You find the
instruction that does the **same job**.

**First make sure the signature itself has a recipe and its Windows value** ([signatures.md](signatures.md)).
Without it there is nothing to count from.

The place is computed by a recipe, like every Windows value. What you write by hand is the Windows section of the
entry with its `"verify"` and `"patch"` bytes; the recipe then puts the right `"offset"` (or `"read"`) into it.

## Step 1: see what the Linux place is

Print the Linux function around the file's Linux offset (the symbol is the `linux` value of the signature entry,
without the `@`; offsets in hex, as in the `+` column). For the offset `216h`:

```
$ gamedata-utils disassemble <dir> server linux _ZN15CEconItemSystem15ReloadWhitelistEv 200 220
... +20d  push edx
... +20e  push eax
... +20f  lea eax, [ebx-0x582d74]  ; " -> %s '%s'\n"
... +215  push eax
... +216  call Msg
... +21b  mov esi, [esi+0x14]
```

Say in one sentence what the instruction is, by its **landmarks**: "the `call Msg` right after the text
` -> %s '%s'\n` is pushed". Landmarks are texts, named calls and unusual numbers. Offsets are not landmarks.

If the few lines do not have a landmark, print a wider range.

## Step 2: find the same place on Windows

Print the Windows function. Use the signature's Windows value from the gamedata file, in single quotes. Search the
**whole** listing for your landmark with `grep` before you conclude that the place is not there: the Windows
function often has its parts in another order.

```
$ gamedata-utils disassemble <dir> server windows sub_103c2540 | grep -n -C 4 "%s '%s'"
103c26e1  +1a1   50                       push eax
103c26e2  +1a2   68 50 9C 82 10           push " -> %s '%s'\n"
103c26e7  +1a7   FF 15 EC 52 74 10        call [Msg]
103c26ed  +1ad   83 C4 0C                 add esp, 0xc
```

The same landmark, and right after it the call of `Msg`: `+1a7` is the place. Rules:

- The instruction need not look the same. Linux `call Msg` (5 bytes, `E8 ...`) is Windows `call [Msg]` (6 bytes,
  `FF 15 ...`). Linux `jz` may be Windows `jnz` with the two branches swapped; then the patch has to do the opposite,
  which is not yours to decide: report the entry.
- If the landmark appears several times, each with such an instruction after it, look at more context on both
  sides (what comes before the landmark) until only one place fits. If you cannot tell, report the entry.
- If the Linux place is the second of two alike (`nth = 2` in a recipe, "the second call of Msg" in a comment), take
  the second on Windows only when the code around both is in the same order. Check both.

## Step 3: the values of a patch

From the Windows line `103c26e7  +1a7   FF 15 EC 52 74 10        call [Msg]`:

| Key | Value | How |
|---|---|---|
| `"offset"` | `"0h"` | A placeholder, written the way the file writes the Linux offset (`216h` style: `0h`; `0x1a7` style: `0x0`; decimal: `0`). The recipe of step 5 replaces it; you expect `1a7h`, the `+` column. |
| `"verify"` | `"\xFF\x15"` | The first bytes of the instruction from the bytes column. Leave out bytes that are an address or a distance (see below), or write them as `\x2A`. |
| `"patch"` | `"\x90\x90\x90\x90\x90\x90"` | What the Linux patch does, done to the Windows instruction (table below). |

Which bytes to keep? The first one or two bytes of an instruction say what it does; the rest is a number. Keep the
first bytes. Leave out a number of four bytes (an address or a long distance: it changes with every build and
Windows may relocate it). The one distance byte of a short jump may stay:

| Instruction (bytes) | Keep in `verify` | Do not keep |
|---|---|---|
| `74 73` (short `jz`, `75` `jnz`, `EB` `jmp`: 2 bytes) | both bytes | - |
| `0F 84 xx xx xx xx` (near `jz`, 6 bytes) | `\x0F\x84` | the 4 distance bytes |
| `E8 xx xx xx xx` (`call`, 5 bytes) | `\xE8` | the 4 distance bytes |
| `FF 15 xx xx xx xx` (`call [import]`, 6 bytes) | `\xFF\x15` | the 4 address bytes |
| `E9 xx xx xx xx` (near `jmp`, 5 bytes) | `\xE9` | the 4 distance bytes |

What the patch does, carried over:

| The Linux patch | On Windows |
|---|---|
| all `\x90` (removes the instruction) | as many `\x90` as the **Windows** instruction has bytes (count the bytes column) |
| `\xEB` over a `\x74` or `\x75` (makes a short jump unconditional) | `\xEB` if the Windows instruction is a short `jz`/`jnz` too (2 bytes) |
| `\x90\xE9` over `\x0F\x84` (makes a near jump unconditional) | `\x90\xE9` if the Windows instruction is a near `jz`/`jnz` (6 bytes, `0F 84`/`0F 85`) |
| anything else, or the Windows instruction is of another kind than the Linux one | Stop. Report the entry: the patch must be designed by its author. |

A patch must never be longer than the instruction it replaces, and never end in the middle of one.

## Step 4: the values of an address

An `"Addresses"` entry reads a value out of the function's code:

```
"CHLTVServer::m_DemoRecorder"
{
	"windows"
	{
		"signature"	"CHLTVServer::Shutdown"
		"read"		"5"
	}
}
```

`"read" "5"` means: 5 bytes after the signature's match, read the number that is stored in the instruction there.
`"offset"` instead of `"read"` means: just go there.

Find the instruction as in steps 1 and 2. It must do the same job as the Linux one, not merely hold the same
number. Linux has `lea eax, [esi+0x4dd4]` before `call ...StopRecording`: it takes the **address** of the member.
The Windows function has:

```
10180ff0  +0     56                       push esi
10180ff1  +1     8B F1                    mov esi, ecx
10180ff3  +3     8B 86 E8 4D 00 00        mov eax, [esi+0x4de8]
10180ff9  +9     8D 8E E8 4D 00 00        lea ecx, [esi+0x4de8]
10180fff  +f     FF 50 1C                 call [eax+0x1c]
```

The `lea ecx, [esi+0x4de8]` at `+9` takes the address of the member, as on Linux. Its number `0x4de8` is in the
instruction as the bytes `E8 4D 00 00` (lowest byte first). They start after the bytes `8D 8E`, at 9 + 2 = `11`:
the `"read"` value you expect. (The `mov` at `+3` holds the same number; when two instructions hold it, take the
one that does the Linux instruction's job.)

Write the Windows section with a placeholder, `"read" "0"`; the recipe of step 5 replaces it. You do not count
bytes yourself: a recipe with `value = "operand"` and the capture group around the number gives the place where
the number starts.

## Step 5: write the recipe

The recipe names the instruction by its landmarks, with a pattern over the **Windows** listing
([recipes.md](recipes.md), "A place in a function"). The capture group is anywhere on the line of the
instruction; `value = "position"` gives where the instruction starts:

```toml
["CEconItemSystem::ReloadWhitelist::nopMsg"]
library = "server"
windows = { function = "_ZN15CEconItemSystem15ReloadWhitelistEv", value = "position", pattern = 'push " -> %s \x27%s\x27\\n"\n(?:.*\n){0,3}?(call) \[Msg\]$' }
```

For an address, capture the number and use `value = "operand"`:

```toml
["CHLTVServer::m_DemoRecorder"]
library = "engine"
windows = { function = "_ZN11CHLTVServer8ShutdownEv", value = "operand", pattern = 'lea ecx, \[esi\+(0x[0-9a-f]+)\]\ncall \[eax\+0x1c\]' }
```

If the entry has a recipe for Linux already, add only the `windows` and `windows64` tables to it. Then:

```
$ gamedata-check --write <dir> <file>
written  windows  tf       MemPatches/CEconItemSystem::ReloadWhitelist::nopMsg: 0h -> 1a7h
```

The value must be the one you expected in step 3 or 4. What `failed` says, and what to do:

| Detail | Do |
|---|---|
| `pattern ... matched 0 times` / `N times` | Adjust the pattern to the listing. |
| `its signature "..." must match once in sub_..., at or before the place the recipe finds` | The signature entry has no working Windows value. Give it a recipe first ([signatures.md](signatures.md)). |
| `... but the file has no "windows" section for it` | Write the section with `"verify"`, `"patch"` and the placeholder (step 3 or 4). |
| `the verify bytes are not there` | Your `"verify"` bytes are not the first bytes of the instruction the recipe found. Take them from the bytes column of that line. |
| `the patch ends inside an instruction` | Your `"patch"` is shorter or longer than the instruction. Count the bytes column. |

## A second recipe

When the Windows place has a second landmark, one the first pattern does not use (a named call or a text before it
and another after it), write a second recipe that finds the same instruction by that landmark: another table of the
name with the same `function` (or `text`, `via`) and `value` in its Windows tables, and a pattern on the other
landmark. Both must give the same place; an update that moves one landmark away then fails loudly instead of
patching the wrong instruction. If the name's recipe has Linux keys of its own, the second table has none: it names
the function inside its Windows tables, so it leaves the Linux values alone. Write every table of the name as
`[["<name>"]]`, each with a comment that says its landmark. When the place has only one landmark, keep one recipe and
say so in the report.

In your report, give the landmark sentence for each place:

> `...::nopMsg` windows offset 1A7h: `call [Msg]` right after the text ` -> %s '%s'\n` is pushed, as on Linux
> (`call Msg` at 216h after the same text).
