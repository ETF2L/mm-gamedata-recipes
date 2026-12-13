# Where Linux values are in a gamedata file

A gamedata file is nested sections in braces with `"key" "value"` pairs. Comments start with `//`. Everything is
inside `"Games" { "<game>" { ... } }`; the game is `"tf"` for Team Fortress 2 or `"#default"` for every game.

The Linux values are under the keys `"linux"` (32-bit) and `"linux64"` (64-bit). Your recipes check them; you do not
edit them. Only `gamedata-check --write` changes a number, and the only key you ever add by hand is a placeholder
for a value the file does not have yet ([new-values.md](new-values.md)).

## Signatures

```
"Signatures"
{
	"CTFPlayer::GetLoadoutItem"
	{
		"library"	"server"
		"linux"		"@_ZN9CTFPlayer14GetLoadoutItemEiib"
		"linux64"	"@_ZN9CTFPlayer14GetLoadoutItemEiib"
	}
}
```

- `"library"` says which binary: `server` (the default when the key is missing) or `engine`.
- `@` followed by a mangled name: the function of that name. Nothing to compute. You need the name for patches and
  addresses, which count from it, and for the commands that print a function (without the `@`).
- A Linux value that is bytes (`"\x55\x89\xE5..."`) instead of `@name` is rare. The tool cannot tell which function
  it finds, so patches and addresses that count from it get no recipe.

## Offsets

```
"Offsets"
{
	"CNetChan::SendNetMsg"
	{
		"windows"	"37"
		"linux"		"38"
		"linux64"	"38"
	}
	"CBaseClient::m_NetChannel"
	{
		"windows"	"192"
		"linux"		"196"
		"linux64"	"224"
	}
}
```

Two kinds, which the name usually tells apart:

- **A vtable index**, named after a function (`CNetChan::SendNetMsg`): the position of a virtual function in its
  class's table. Usually the same on `linux` and `linux64`.
- **A member offset**, named after a member (`m_NetChannel`): how many bytes into the object the member is. Usually
  bigger on `linux64`, where pointers take 8 bytes instead of 4.

Numbers are decimal or hex with `0x`. Both mean the same to the tool.

## MemPatches (SourceScramble)

```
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

- `"signature"` is the name of an entry in `"Signatures"`, not bytes. Its `@name` is the function the patch is in.
- `"offset"`: where the patch starts, in bytes from the start of the function. `149h` is hex (the `h`), as is
  `0x149`; `329` is decimal. **This is the value a recipe computes.**
- `"verify"`: the bytes that must be there before patching. `"patch"`: the bytes written there. Not computed; never
  change them.

## Addresses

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

- A platform section has `"signature"` (the name of a `"Signatures"` entry) and one or more `"read"` or `"offset"`
  keys.
- The **first** `"read"` or `"offset"` is a place in the signature's function, in bytes from its start: the value a
  recipe computes. `"read" "24"` means "24 bytes into the function, read the number stored there".
- Later `"read"` and `"offset"` keys count from what the first one read, not from the function. No recipe computes
  them: leave them out of your list and mention them in the report.

## Keys

`"Keys"` holds whatever the plugin wants: text or numbers. Two forms:

```
"Keys"
{
	"CTakeDamageInfo::m_flDamage"
	{
		"linux"		"48"
		"linux64"	"48"
	}
	"ServerBits"	"32"
}
```

- With platform sections: handled like an offset. If the name says what it is (a member, a function), write a
  recipe as for an offset.
- Without platform sections (`"ServerBits" "32"`): one value for every platform, Windows included. A recipe checks
  it on `linux` and `linux64`, but `--write` never changes it; a `differs` stays for you to report.
- Text, or a number whose meaning the name and comments do not tell: no recipe. Mention it in the report.

## Game sections

```
"Games"
{
	"#default"
	{
		"#supported" { "game" "tf" ... }
		"Offsets" { ... }
	}
	"tf"
	{
		"Offsets" { ... }
	}
	"left4dead"
	{
		"Offsets" { ... }
	}
}
```

A TF2 server reads the `"tf"` section, and the `"#default"` sections whose `"#supported"` block names TF2 (or that
have no such block). Values of other games are not yours. When a name is in `"#default"` and in `"tf"`, the one in
`"tf"` is the one to prove: start the recipe file with `games = ["tf"]`.

## A quick syntax test

`gamedata-check <dir> <file>` fails with `line N: ...` when a brace or quote is missing in either file. Fix that first.
