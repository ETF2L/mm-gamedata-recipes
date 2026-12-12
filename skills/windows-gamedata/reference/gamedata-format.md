# Where Windows values go in a gamedata file

A gamedata file is nested sections in braces with `"key" "value"` pairs. Comments start with `//`. Everything is
inside `"Games" { "<game>" { ... } }`; the game is `"tf"` for Team Fortress 2 or `"#default"` for every game.

You only ever add or change keys named `"windows"` and `"windows64"`, in entries that already exist. Keep the
file's indentation (tabs or spaces) and its way of writing numbers. Do not reorder, rename or delete anything.

## Signatures

```
"Signatures"
{
	"CTFPlayer::GetLoadoutItem"
	{
		"library"	"server"
		"linux"		"@_ZN9CTFPlayer14GetLoadoutItemEiib"
		"linux64"	"@_ZN9CTFPlayer14GetLoadoutItemEiib"
		"windows"	"\x55\x8B\xEC\x83\xEC\x10\x53\x56\x8B\xF1\x8B\x0D\x2A\x2A\x2A\x2A"
		"windows64"	"\x48\x89\x5C\x24\x08\x57\x48\x83\xEC\x30"
	}
}
```

- `"library"` says which binary: `server` (the default when the key is missing) or `engine`.
- The Windows value is written exactly as the tool prints it: `\x` and two hex digits per byte, no spaces.
- `\x2A` matches any byte.

## Offsets

```
"Offsets"
{
	"CNetChan::SendNetMsg"
	{
		"windows"	"37"
		"windows64"	"37"
		"linux"		"38"
		"linux64"	"38"
	}
}
```

Numbers are decimal, or hex with `0x` when the file writes its Linux values that way.

## MemPatches (SourceScramble)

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

- `"signature"` is the name of an entry in `"Signatures"`, not bytes. That entry needs its Windows value first.
- A platform is a section of its own with `"offset"`, `"verify"` and `"patch"`. Add a whole `"windows"` section
  next to the `"linux"` one.
- `"offset"`: `48h` (hex with `h`), `0x48` or decimal `72`. Write it like the file's Linux offset.

## Addresses

```
"Addresses"
{
	"CHLTVServer::m_DemoRecorder"
	{
		"windows"
		{
			"signature"	"CHLTVServer::Shutdown"
			"read"		"5"
		}
		"linux"
		{
			"signature"	"CHLTVServer::Shutdown"
			"read"		"24"
		}
	}
}
```

- A platform section has `"signature"` (the name of a `"Signatures"` entry) and one or more `"read"` or `"offset"`
  keys. Copy the structure of the Linux section: the same keys in the same order, with the Windows numbers.
- When the Linux section has several `"read"`/`"offset"` keys, only the first is a place in the function. The
  later ones are applied to what was read (they are member offsets or further reads) and need the methods for those
  values: report them if you cannot derive them.

## Keys

`"Keys"` holds whatever the plugin wants: text, numbers. The tool does not know what they mean. Leave them alone
and mention them in the report.

## A quick syntax test

After editing, `gamedata-check <dir> <file>` fails with `line N: ...` when a brace or quote is missing.
Fix that first.
