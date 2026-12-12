# Memory patches and addresses

Besides plain offsets, two kinds of gamedata entries hold numbers that move with every build: the patch positions of
SourceScramble's `"MemPatches"` and the first `"read"` or `"offset"` of SourceMod's `"Addresses"`. Both are positions inside a
function, counted in bytes from its start. Member recipes compute them with `value = "position"` or
`value = "operand"`.

**On this page**

- [Memory patches (SourceScramble)](#memory-patches-sourcescramble)
  - [What a patch entry looks like](#what-a-patch-entry-looks-like)
  - [A recipe for a patch](#a-recipe-for-a-patch)
  - [What the tools check](#what-the-tools-check)
  - [Rules for patch recipes](#rules-for-patch-recipes)
- [Addresses (SourceMod)](#addresses-sourcemod)
  - [What an address entry looks like](#what-an-address-entry-looks-like)
  - [A recipe for an address](#a-recipe-for-an-address)
  - [position or operand](#position-or-operand)
  - [Rules for address recipes](#rules-for-address-recipes)
- [How the signature's function is found](#how-the-signatures-function-is-found)

## Memory patches (SourceScramble)

The [SourceScramble](https://github.com/nosoop/SMExt-SourceScramble) extension patches bytes inside game functions. Its
`"MemPatches"` section names a signature and, per platform, the position of the instruction to patch.

### What a patch entry looks like

This entry from [tf2rue](https://github.com/sapphonie/tf2rue) replaces a conditional jump with six `nop`s:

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

| Key | Meaning |
|---|---|
| `"signature"` | The signature of the function to patch. Can stand in the entry or in a platform section |
| `"offset"` | Where the patch starts, in bytes from the function's start. **This is what a recipe computes** |
| `"verify"` | The bytes expected at that position before patching. `\x2A` matches any byte |
| `"patch"` | The bytes written there |

### A recipe for a patch

Find the instruction in the listing of the signature's function:

```
$ gamedata-check --disassemble ~/tf2-server server linux _ZN9CTFPlayer14GetLoadoutItemEiib
...
bd27ff  call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv
bd2804  add esp, 0x10
bd2807  test al, al
bd2809  jz 0x00bd275c
...
```

The jump to patch is the `jz` that tests the result of `IsInTournamentMode`. The recipe captures its mnemonic and
sets `value = "position"`:

```toml
["CTFPlayer::GetLoadoutItem::nopnop"]
# The branch on IsInTournamentMode's result.
library  = "server"
function = "_ZN9CTFPlayer14GetLoadoutItemEiib"
value    = "position"
pattern  = 'call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv\n(?:.*\n){0,3}?test al, al\n(jz) '
```

`value = "position"` yields the position of the instruction on whose line the capture group begins. The capture group
only marks the line; it can capture any part of it.

```
$ gamedata-check ~/tf2-server tf2.rue.txt
ok       linux    tf       MemPatches/CTFPlayer::GetLoadoutItem::nopnop: 149h
```

Patch entries appear in the report as `MemPatches/<name>`. When the position changes, `--write` keeps the file's
notation: `149h` becomes, for example, `14ch`, still hexadecimal with the `h` suffix. Uppercase digits are used when
the old value had them: `2DFh` becomes, for example, `2E7h`.

### What the tools check

Computing the position is not enough to make a patch safe. After a recipe has found it, the tools check the patch
against the binary:

1. The `"verify"` bytes must stand at the computed position. `\x2A` matches any byte.
2. The `"patch"` must end on an instruction boundary, so that it does not cut an instruction in half.

If either check fails, the value fails:

```
failed   linux    tf       MemPatches/CTFPlayer::GetLoadoutItem::nopnop: at 128h: the verify bytes are not there (byte 0 differs)
failed   linux    tf       MemPatches/CExample::nop: at 2fh: the patch ends inside an instruction
```

A failure like the first one usually means the compiler changed the code: the jump may now be a short `jz` (`\x74`)
instead of a near one (`\x0F\x84`). Then the patch bytes need a human decision; the tools never change `"verify"` or
`"patch"`.

### Rules for patch recipes

- Every recipe of a patch must have `value = "position"`.
- Its `function` must be the symbol the patch's signature names on that platform: the signature must be an `@symbol`
  signature, such as `"@_ZN9CTFPlayer14GetLoadoutItemEiib"`. Byte-pattern signatures cannot be used, because the
  tools cannot tell which function they find.
- All recipes of one patch must read the same `library`.
- Only `"offset"` keys inside a `linux` or `linux64` section are computed. A patch whose `"offset"` stands directly in
  the entry has no value for the tools, so its recipe fails with "has a recipe but no offset". Move the `"offset"` into
  the platform section or drop the recipe.
- Numbers are read the way SourceScramble reads them: a value ending in `h` or starting with `0x` is hexadecimal,
  anything else is decimal. `010` is ten.

The full set of recipes for tf2rue is in [`examples/tf2.rue.recipes.toml`](../examples/tf2.rue.recipes.toml).

## Addresses (SourceMod)

SourceMod's `"Addresses"` section describes how to reach a piece of memory: start at a signature, then read pointers
at given distances.

### What an address entry looks like

This entry from [SourceTV Manager](https://github.com/peace-maker/sourcetvmanager) finds the demo recorder inside the
SourceTV server:

```
"Addresses"
{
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
}
```

SourceMod resolves the signature to the start of `CHLTVServer::Shutdown` and reads at 24 bytes from there. The first
`"read"` is therefore a position inside that function. Here it is the position of a number encoded in an instruction:
the offset of `m_DemoRecorder` inside `CHLTVServer`.

An address can have several `"read"` keys and may end with an `"offset"` key, which is added rather than read.

### A recipe for an address

`CHLTVServer::Shutdown` stops the recorder first. To call `StopRecording` on it, it computes the recorder's address,
and that instruction holds the offset:

```
$ gamedata-check --disassemble ~/tf2-server engine linux _ZN11CHLTVServer8ShutdownEv
10a9d0  push ebp
...
10a9e6  lea eax, [esi+0x4dd4]
10a9ec  push eax
10a9ed  call _ZN17CHLTVDemoRecorder13StopRecordingEv
...
$ gamedata-check --disassemble ~/tf2-server engine linux64 _ZN11CHLTVServer8ShutdownEv
11b620  push rbp
...
11b628  add rdi, 0x8e78
11b62f  sub rsp, 0x8
11b633  call _ZN17CHLTVDemoRecorder13StopRecordingEv
```

The recipe captures the number and sets `value = "operand"`:

```toml
["CHLTVServer::m_DemoRecorder"]
# The offset of m_DemoRecorder in the lea (32-bit) or add (64-bit) that
# makes the this pointer for StopRecording.
library  = "engine"
function = "_ZN11CHLTVServer8ShutdownEv"
value    = "operand"
pattern  = '^(?:lea \w+, \[\w+\+|add rdi, )(0x[0-9a-f]+)\]?\n(?:.*\n){0,2}?call _ZN17CHLTVDemoRecorder13StopRecordingEv$'
```

`value = "operand"` yields the position of the bytes that encode the captured number:

- On 32-bit, `lea eax, [esi+0x4dd4]` starts at position `0x16` (22). Its displacement `0x4dd4` sits 2 bytes into the
  instruction, at position 24.
- On 64-bit, `add rdi, 0x8e78` starts at position 8. Its immediate sits 3 bytes in, at position 11.

```
$ gamedata-check ~/tf2-server sourcetvmanager.games.txt
ok       linux    tf       Addresses/CHLTVServer::m_DemoRecorder: 24
ok       linux64  tf       Addresses/CHLTVServer::m_DemoRecorder: 11
...
```

Address entries appear in the report as `Addresses/<name>`.

### position or operand

| `value` | Yields | Use it when the `"read"` points at |
|---|---|---|
| `"operand"` | position of the displacement or immediate that holds the captured number | a number encoded in an instruction, the usual case |
| `"position"` | position of the instruction on whose line the capture group begins | the start of an instruction |

For `"operand"`, the captured number must appear exactly once among the instruction's displacement and immediates.
An instruction such as `mov dword ptr [eax+0x8], 0x8` holds `0x8` twice, and the recipe fails. Relative jump and call
targets do not count as immediates. A 64-bit operand relative to the instruction (`[rip+...]`) counts as the address
it leads to, as the listing shows it: capturing that address yields the position of its displacement.

Immediates are compared as the instruction encodes them: a sign-extended immediate printed as `0xfffffff8` is encoded
as -8 and does not match the captured `0xfffffff8`. Use `"position"` with `add` for such an instruction.

`add` works as usual. `add = 1` moves the result one byte further.

### Rules for address recipes

- Every recipe of an address must have `value = "operand"` or `value = "position"`.
- Its `function` must be the symbol of the address's `@symbol` signature on that platform.
- All recipes of one address must read the same `library`.
- Only the **first** `"read"` or `"offset"` of a platform is computed, and only when it stands inside the `linux` or
  `linux64` section. The ones after it count from what the first read returned, not from the function, so a recipe
  cannot compute them. If the first one stands directly in the entry, the recipe fails with "has a recipe but no
  offset".
- Numbers are read the way SourceMod reads them: `0x18` is hexadecimal, `24` decimal, and a leading `0` means octal.

The full SourceTV Manager example is in
[`examples/sourcetvmanager.games.recipes.toml`](../examples/sourcetvmanager.games.recipes.toml).

## How the signature's function is found

Patch and address recipes must read the function their signature points to. The tools look the signature up by its
name as a TF2 server reads the file: the value for the same platform of the entry read last, among all game sections
the server reads (see [gamedata-check](gamedata-check.md#checking-a-gamedata-file)). That value must start with `@`;
the rest is the symbol the recipe's `function` must equal.

When it does not fit, the value fails with one of these messages:

```
the patch's signature is no @symbol on linux, so its function is unknown
a recipe reads _ZN9CTFPlayer14GetLoadoutItemEiib, the patch's signature is _ZN9CTFPlayer16GiveDefaultItemsEv
a patch's recipes must have value = "position"
an address's recipes must have value = "operand" or "position"
the patch's recipes read engine and server, its signature is in one of them
```

These checks run before any binary is read, so a misconfigured recipe fails the same way whether or not the binaries
are present.
