# MemPatches and Addresses: a place inside a function

Both name a function by a signature of the `"Signatures"` section and a place in it, counted in bytes from the
function's start:

```
"Signatures"
{
	"CTFPlayer::GetLoadoutItem"
	{
		"library"	"server"
		"linux"		"@_ZN9CTFPlayer14GetLoadoutItemEiib"
	}
}
"MemPatches"
{
	"CTFPlayer::GetLoadoutItem::nopnop"
	{
		"signature"	"CTFPlayer::GetLoadoutItem"
		"linux"
		{
			"offset"	"149h"
			"verify"	"\x0F\x84"
			"patch"		"\x90\x90\x90\x90\x90\x90"
		}
	}
}
```

The recipe computes the place (`"offset"` of a patch, first `"read"` of an address). It must read the signature's
function: `function` is the signature's `linux` value without the `@`, `library` its `"library"` (`server` when it
has none). A signature that is bytes instead of `@name` cannot be used: report the entry.

## Step 1: see what is at the file's place

Convert the file's number to hex as the listing shows it: `149h` and `0x149` are hex already (`149`); a decimal
number like `24` is `printf '%x\n' 24`, `18`. Print the function from a little before to a little after it:

```
$ gamedata-utils disassemble <dir> server linux _ZN9CTFPlayer14GetLoadoutItemEiib 130 160
  bd5af4  +134   0F 85 62 FF FF FF        jnz 0x00bd5a5c
  bd5afa  +13a   83 EC 0C                 sub esp, 0xc
  bd5afd  +13d   FF 37                    push [edi]
  bd5aff  +13f   E8 0C 82 E7 FF           call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv
  bd5b04  +144   83 C4 10                 add esp, 0x10
  bd5b07  +147   84 C0                    test al, al
  bd5b09  +149   0F 84 4D FF FF FF        jz 0x00bd5a5c
  bd5b0f  +14f   80 7D E4 00              cmp byte ptr [ebp-0x1c], 0x0
```

For a **patch**: an instruction must start exactly at the file's offset (`+149`), and its bytes must begin with the
`"verify"` bytes (`0F 84` = `\x0F\x84`; `\x2A` in `"verify"` matches any byte). Here they do: the place is proven.

For an **address**: the first `"read"` points at a number stored inside an instruction (next section).

If no instruction starts at the place, or its bytes are not the `"verify"` bytes, the file's number is not for this
build. Do not look for "the nearest" instruction: go to SKILL.md, step 4.

## Step 2: name the place by its landmarks

Say in one sentence what the instruction is, by what stands around it: "the `jz` right after `test al, al`, after
the call of `IsInTournamentMode`". Landmarks are named calls (`call _ZN...`, `call Msg`), named globals (64-bit) and
unusual numbers. Offsets and jump targets are not landmarks. If the few lines do not have a landmark, print a wider
range.

**Texts do not count for the pattern.** A note like `; " -> %s '%s'\n"` helps you find your way, but the pattern
does not see it ([recipes.md](recipes.md)). Use the call that follows the text:

```
  876dcf  +20f   8D 83 8C D2 A7 FF        lea eax, [ebx-0x582d74]  ; " -> %s '%s'\n"
  876dd5  +215   50                       push eax
  876dd6  +216   E8 75 5E 9C FF           call Msg
```

The `call Msg` is the landmark. When the function calls `Msg` several times, look at what stands right after (or
before) yours and not after the others: here `mov esi, [esi+0x14]`. Anchor on that pair ([recipes.md](recipes.md),
"Writing a pattern"). Only if every `call Msg` looks the same around it, count which one it is with `nth`.

## Step 3: write the recipe for a patch

`value = "position"` gives where the instruction on the line of the capture group starts. Capture anything on that
line, usually its name:

```toml
["CTFPlayer::GetLoadoutItem::nopnop"]
# The branch on IsInTournamentMode's result.
library  = "server"
function = "_ZN9CTFPlayer14GetLoadoutItemEiib"
value    = "position"
pattern  = 'call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv\n(?:.*\n){0,3}?test al, al\n(jz) '
```

The gap `(?:.*\n){0,3}?` skips `add esp, 0x10` on 32-bit and `mov rdx, [rbp-0x40]` on 64-bit, so the pattern fits
both. The jump target after `(jz) ` is left out on purpose: it changes with every build.

```
$ gamedata-check <dir> <file>
ok       linux    tf       MemPatches/CTFPlayer::GetLoadoutItem::nopnop: 149h
```

The tool also checks the patch: the `"verify"` bytes must be at the computed place, and the `"patch"` must end where
an instruction ends.

When the 64-bit code needs another pattern, use platform tables as for any recipe; `value` and `function` stay at
the top:

```toml
["CEconItemSystem::ReloadWhitelist::nopnop"]
# The jz on the value of mp_tournament, right after the KeyValues are made.
library  = "server"
function = "_ZN15CEconItemSystem15ReloadWhitelistEv"
value    = "position"
linux    = { pattern = 'call _ZN9KeyValuesC1EPKc[^\n]*\n(?:.*\n){0,8}?test \w+, \w+\n(jz) ' }
linux64  = { pattern = 'lea \w+, \[mp_tournament\]\n(?:.*\n){0,3}?test \w+, \w+\n(jz) ' }
```

## Step 4: an address

```
"CHLTVServer::m_DemoRecorder"
{
	"linux"
	{
		"signature"	"CHLTVServer::Shutdown"
		"read"		"24"
	}
	"linux64"
	{
		"signature"	"CHLTVServer::Shutdown"
		"read"		"11"
	}
}
```

`"read" "24"` means: 24 bytes into the function, read the number stored there. 24 is `0x18`. Find the instruction
whose bytes cover `+18`:

```
$ gamedata-utils disassemble <dir> engine linux _ZN11CHLTVServer8ShutdownEv 10 22
  10adb3  +13    83 EC 0C                 sub esp, 0xc
  10adb6  +16    8D 86 D4 4D 00 00        lea eax, [esi+0x4dd4]
  10adbc  +1c    50                       push eax
  10adbd  +1d    E8 EE 7D FF FF           call _ZN17CHLTVDemoRecorder13StopRecordingEv
```

`lea eax, [esi+0x4dd4]` starts at `+16` with the bytes `8D 86 D4 4D 00 00`. `+16` is `8D`, `+17` is `86`, `+18` is
`D4`: from there, `D4 4D 00 00` is `0x4dd4` stored lowest byte first. The read takes the number in the instruction,
the offset of the demo recorder in the object, which the next line passes to `StopRecording`. If the place is not
the first byte of a number in an instruction, the file's number is not for this build: SKILL.md, step 4.

64-bit, `"read" "11"` (`0xb`):

```
$ gamedata-utils disassemble <dir> engine linux64 _ZN11CHLTVServer8ShutdownEv 0 14
  11b978  +8     48 81 C7 78 8E 00 00     add rdi, 0x8e78
  11b97f  +f     48 83 EC 08              sub rsp, 0x8
  11b983  +13    E8 08 89 FF FF           call _ZN17CHLTVDemoRecorder13StopRecordingEv
```

`add rdi, 0x8e78` at `+8`: `48 81 C7` and then `78 8E 00 00` from `+b`. The same job: make the pointer to the
recorder for `StopRecording`.

`value = "operand"` gives where the captured number is stored in its instruction. Capture the number:

```toml
["CHLTVServer::m_DemoRecorder"]
# The offset of m_DemoRecorder in the lea (32-bit) or add (64-bit) that makes
# the pointer for StopRecording.
library  = "engine"
function = "_ZN11CHLTVServer8ShutdownEv"
value    = "operand"
pattern  = '^(?:lea \w+, \[\w+\+|add rdi, )(0x[0-9a-f]+)\]?\n(?:.*\n){0,2}?call _ZN17CHLTVDemoRecorder13StopRecordingEv$'
```

```
ok       linux    tf       Addresses/CHLTVServer::m_DemoRecorder: 24
ok       linux64  tf       Addresses/CHLTVServer::m_DemoRecorder: 11
```

When the `"read"` points at the start of an instruction rather than at a number inside one, use `value = "position"`
as for a patch. Only the first `"read"` or `"offset"` is computed; later ones count from what it read.

## A second recipe

When the place has a second landmark, one the first pattern does not use (a named call before it and another after
it, a named global next to it), write a second recipe that finds the same instruction by that landmark
([recipes.md](recipes.md), "Two recipes for one value"). It must read the same function with the same `value`;
both must give the same place. An update that moves the first landmark away from the place then fails loudly instead
of patching the wrong instruction. Write both tables as `[["<name>"]]`, each with its own comment that says its
landmark. When the place has only one landmark, keep one recipe and say so in the report.

## When it fails

| Detail | Do |
|---|---|
| `pattern ... matched 0 times` / `N times` | Adjust the pattern to the listing of `gamedata-check --disassemble`. |
| `the verify bytes are not there` | The recipe found another instruction than the file's. Fix the pattern; never change `"verify"`. |
| `the patch ends inside an instruction` | The recipe found another instruction than the file's: the file's `"patch"` fits the right one. Fix the pattern. |
| `the patch's signature is no @symbol on linux` | No recipe is possible. Remove it and report the entry. |
| `a recipe reads X, the patch's signature is Y` | `function` must be the signature's symbol. |
| `a patch's recipes must have value = "position"` / `an address's recipes must have value = "operand" or "position"` | Add the `value` key. |
| `has a recipe but no offset in <file>` | The `"offset"` or `"read"` stands directly in the entry, not inside a `"linux"` section: no recipe can compute it. Remove the recipe and report the entry. |

In your report, give the landmark sentence for each place:

> `CTFPlayer::GetLoadoutItem::nopnop` linux offset 149h: the `jz` right after `test al, al`, after the call of
> `IsInTournamentMode`.
