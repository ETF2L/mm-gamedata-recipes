# Vtable offsets: the index of a virtual function

An `"Offsets"` entry for a virtual function holds its index in the class's table of virtual functions (vtable):

```
"CNetChan::SendNetMsg"
{
	"linux"		"38"
	"linux64"	"38"
}
```

The binary knows every vtable and every function in it, so this needs no disassembly. You find the function's
mangled name, ask the tool in which vtables it is, and pick the vtable whose index is the file's number.

`gamedata-utils propose` (SKILL.md, step 1) does exactly this when the entry's name is `Class::Method` or `Method`
and the method is in the class or one it inherits from, also in the vtable of a base class part. You get here for
the rest: a name that is spelled otherwise, a value the tool found no slot for.

## Step 1: the function's mangled name

The entry's name is usually `Class::Method`. Search the Linux symbols of both libraries (an `"Offsets"` entry does not
say which; engine classes like `CBaseClient`, `CNetChan`, `CBaseServer`, `CHLTVServer` are in `engine`, game classes
like `CTFPlayer`, `CBaseEntity` in `server`):

```
$ gamedata-utils symbols <dir> engine linux 'CNetChan::SendNetMsg\('
symbol     _ZN8CNetChan10SendNetMsgER11INetMessagebb
           CNetChan::SendNetMsg(INetMessage&, bool, bool), 1006 bytes
```

- `result  no function symbol matches`: try the other library, then only the method's name (`'::SendNetMsg\('`): the
  file's class may be a subclass or a base of the class that has the function.
- Several symbols (overloads with other parameters): note them all; step 2 tells which one has the file's index.
- A `non-virtual thunk to ...` symbol (`_ZThn4_...`) belongs to the same function. `xrefs` on the thunk shows the
  `part` lines (step 3); `xrefs` on the function itself shows the primary vtable. A recipe's `method` is always the
  function, never the thunk.

## Step 2: where the function is in vtables

```
$ gamedata-utils xrefs <dir> engine linux _ZN8CNetChan10SendNetMsgER11INetMessagebb
target     _ZN8CNetChan10SendNetMsgER11INetMessagebb at 0x...
...
in vtable        CNetChan, index 38
```

The `in vtable` lines at the end are what you need (the lines above them are callers; ignore them). Each says a
class and the index in its vtable:

- `in vtable CNetChan, index 38`: in the class's own, primary vtable.
- `in vtable CHLTVServer, CBaseServer part, index 52`: in the vtable of the part of the object that the base class
  `CBaseServer` starts. See step 3.
- `in vtable CHLTVServer at +4, index 52`: in the vtable of a part that the tool cannot name by a base. Report the
  entry with that line.

Pick the line whose index equals the file's Linux number. That proves you have the right function and the right
class. If both a line without `part` and a `part` line have it, take the `part` line: both give the same Linux value,
and only the part's recipe also gives the Windows one. A function the class inherits shows the subclasses too
(`CBaseClient`, `CGameClient`, `CHLTVClient`): any of them with the file's index will do.

If no line has the file's number:

- try the other overloads of step 1;
- try the function of the class the file names, and of its bases (the same method name in another class);
- if none fits, the file's number may be out of date (SKILL.md, step 4). Do not write a recipe from a line that does
  not match.

## Step 3: the index is on a "part" line

The file's number is the index in a base class part of the object, not in the class's own vtable. A function that
the class overrides is in that part's vtable through its thunk, so run `xrefs` on the thunk:

```
$ gamedata-utils symbols <dir> engine linux 'CHLTVServer::ConnectClient\('
symbol     _ZN11CHLTVServer13ConnectClientER8netadr_siiiiPKcS3_S3_i
symbol     _ZThn4_N11CHLTVServer13ConnectClientER8netadr_siiiiPKcS3_S3_i
           non-virtual thunk to CHLTVServer::ConnectClient(...)
$ gamedata-utils xrefs <dir> engine linux _ZN11CHLTVServer13ConnectClientER8netadr_siiiiPKcS3_S3_i
in vtable        CHLTVServer, index 14
$ gamedata-utils xrefs <dir> engine linux _ZThn4_N11CHLTVServer13ConnectClientER8netadr_siiiiPKcS3_S3_i
in vtable        CHLTVServer, CBaseServer part, index 52
```

The file says 52: the index in `CHLTVServer`'s `CBaseServer` part. The recipe names that part with `part` (step 4).
A function the class inherits without overriding it shows the `part` line on `xrefs` of the function itself. If the
file's number is only on an `at +` line, the tool cannot name the part: report the entry with that line.

## Step 4: the recipe

```toml
["CNetChan::SendNetMsg"]
library = "engine"
vtable  = "CNetChan"                                    # the class of the "in vtable" line
method  = "_ZN8CNetChan10SendNetMsgER11INetMessagebb"   # the symbol you ran xrefs on
```

For step 3's case:

```toml
["CHLTVServer::ConnectClient"]
library = "engine"
vtable  = "CHLTVServer"                                              # the class of the "in vtable" line
part    = "CBaseServer"                                              # the base before "part"
method  = "_ZN11CHLTVServer13ConnectClientER8netadr_siiiiPKcS3_S3_i"   # the function, not the thunk
```

`method` is never a `_ZThn...` thunk: name the function itself. Then `gamedata-check <dir> <file>`:

```
ok       linux    tf       CNetChan::SendNetMsg: 38
ok       linux64  tf       CNetChan::SendNetMsg: 38
```

One recipe covers both platforms; the indices are usually the same. If `linux64` is not `ok`, run step 2 on the
64-bit binary (`xrefs <dir> engine linux64 ...`). If a line there (not an `at +` line) has the file's `linux64` number for
another class or method, give each platform its own table and keep only `library` at the top:

```toml
["CExample::Method"]
library = "server"
linux   = { vtable = "CExample", method = "_ZN8CExample6MethodEv" }
linux64 = { vtable = "CExampleBase", method = "_ZN12CExampleBase6MethodEv" }
```

If no line has it, report the `linux64` value (SKILL.md, step 4).

A vtable offset gets one recipe, unlike the other kinds: the tool counts the slots of the method's own symbol, so a
second recipe would count the same slots again ([recipes.md](recipes.md), "Two recipes for one value").

## When it fails

| Detail | Do |
|---|---|
| `... is not in the primary vtable _ZTV...` | `method` is not in that class's primary vtable: a subclass that overrides it, the thunk instead of the function, or a class that only has it in a part. Take the class, the part and the symbol from the `in vtable` line with the file's index. If the message ends with `add part = "<Base>"` and that index is the file's, add that line. |
| `... is not in the vtable of the <Base> part of _ZTV...` | The part's vtable has no slot of `method`. Run `xrefs` on the thunk (step 3) and take the part from its line. |
| `<Base> is no base class of <Class>` | Write `part` as the `in vtable` line names it. |
| `fills slots ... (functions folded into one)` | Several empty functions were merged into one, so the index is not unique in this class. Use the vtable of a class that overrides the method (another `in vtable` line, with an override's symbol). If there is none, report the entry. |
| `no symbol _ZTV...` | No vtable of that name. Write the class as `xrefs` prints it; for a class in a namespace or a template, write the `_ZTV` symbol itself. |
