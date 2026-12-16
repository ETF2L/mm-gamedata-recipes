# Vtable offsets: the index of a virtual function

An `"Offsets"` entry for a virtual function holds its index in the class's table of virtual functions (vtable):

```
"CNetChan::SendNetMsg"
{
	"windows"	"37"
	"linux"		"38"
}
```

The Windows index is usually a little lower than the Linux index (Linux has two slots for a destructor, Windows
one), and sometimes very different (overloads change places). Never compute it in your head: the tool has the rules.

## When propose does it for you

`gamedata-utils propose` recognizes an entry as a vtable index when its name is `Class::Method`, or only `Method`,
and the file's Linux value is the index of a function of that name in the Linux vtable of the class (or of a class
it inherits from). It then prints the recipe:

```toml
# The index of CBaseServer::ConnectClient(netadr_s&, ...) in the vtable of CBaseServer.
["CHLTVServer::ConnectClient"]
library   = "engine"
vtable    = "CBaseServer"
method    = "_ZN11CBaseServer13ConnectClientER8netadr_siiiiPKcS3_S3_i"
windows   = {}
windows64 = {}
```

Copy it into the recipe file. `gamedata-check --write` then writes the Windows index, and checks the Linux index
with the same recipe. A recipe with a `part` line counts in the vtable of that base's part of the class (see "The row
says no slot in this Windows vtable" below); copy it the same way.

## When propose prints no recipe

The name does not tell the class (`"GiveNamedItem"`), or it is not spelled like the function. Do it by hand:

1. Find the function's class and exact name. The file's comments often say it. Otherwise search the Linux symbols:

   ```
   $ gamedata-utils symbols <dir> server linux 'GiveNamedItem'
   symbol     _ZN9CTFPlayer13GiveNamedItemEPKciPK13CEconItemViewb
              CTFPlayer::GiveNamedItem(char const*, int, CEconItemView const*, bool), 1125 bytes
   ```

2. Print the rows of the class's vtable that match the method's name:

   ```
   $ gamedata-utils vtable <dir> server windows CTFPlayer 'GiveNamedItem'
   vtable     CTFPlayer, primary (Linux at +0, Windows at +0)
   slots      Linux 497, Windows 490
   translation  reliable: it accounts for every Windows slot
   linux  windows  windows function  linux function
   414    413      sub_102e4370      CBasePlayer::GiveNamedItem(char const*, int)  [_ZN11CBasePlayer13GiveNamedItemEPKci]
   494    487      sub_104f6270      CTFPlayer::GiveNamedItem(char const*, int, CEconItemView const*, bool)  [_ZN9CTFPlayer13...]
   ```

3. Pick the row whose `linux` column equals the file's Linux value. That proves you have the right function and the
   right class. Its `windows` column is the Windows value you expect.

   If no row has the file's Linux value: you have the wrong class (try the class the method is declared in, or a
   class that inherits from it), or the file's Linux value is out of date. Do not write a Windows value from a row
   that does not match; report the entry.

4. Write the vtable recipe with what the row shows: the class of the table (`vtable`) and the symbol in brackets
   (`method`). If the table's `vtable` line names a part (`vtable     CBaseClient, IClient part (...)`), add
   `part = "IClient"`, and take the symbol in brackets without its `Thn<number>_` (`_ZThn4_N11CBaseClient...`
   becomes `_ZN11CBaseClient...`, `_ZThn12_N13CHLTVDirector...` becomes `_ZN13CHLTVDirector...`): `method` names the
   function, not the thunk. A table whose `vtable` line says
   `of a second or later base class` names no part: report the entry with the row.

   ```toml
   ["GiveNamedItem"]
   library   = "server"
   vtable    = "CTFPlayer"
   method    = "_ZN9CTFPlayer13GiveNamedItemEPKciPK13CEconItemViewb"
   windows   = {}
   windows64 = {}
   ```

   `gamedata-check --write` writes the index, which must be the one you expected from the row. If the table's
   `translation` line said `NOT reliable`, the recipe fails ("the translation ... gives N slots, which no Windows
   vtable ... has"): the tool's rules do not explain this class, so no recipe can compute the index. Remove the
   Windows tables and report the entry, with the row you found.

For `windows64`, look at the same command with `windows64` and compare with the file's `linux64` value (or its
`linux` value, when the file has no `linux64` ones).

## The row says "no slot in this Windows vtable"

```
linux  windows  windows function  linux function
24     -        -                 CBaseClient::ClientPrintf(char const*, ...)  [...]  (no slot in this Windows vtable)
```

The function overrides a function of a second base class. Linux lists it in the class's first vtable as well,
Windows only in the vtable of that base, which the same command prints further down:

```
vtable     CBaseClient, IClient part (Linux at +4, Windows at +4)
linux  windows  windows function  linux function
31     30       sub_100822e0      non-virtual thunk to CBaseClient::ClientPrintf(char const*, ...)  [_ZThn4_N11CBaseClient12ClientPrintfEPKcz]
```

Which table counts depends on which pointer the plugin calls the function with, and the gamedata file cannot tell
you. Do this:

- If the file's Linux value equals the `linux` column of the row in the **second** table (31 here), the plugin uses
  that base's pointer, and the Windows value is that row's `windows` column (30). Write the recipe with the part the
  table names (step 4 above), which computes both:

  ```toml
  ["CBaseClient::ClientPrintf"]
  library   = "engine"
  vtable    = "CBaseClient"
  part      = "IClient"
  method    = "_ZN11CBaseClient12ClientPrintfEPKcz"
  windows   = {}
  windows64 = {}
  ```

  If the name has a Linux recipe without `part` already, replace it with this one: both give the file's Linux value.
- If the file's Linux value equals the row in the **primary** table (24 here), there is no Windows index for the
  same pointer. Write no Windows table and report: "CBaseClient::ClientPrintf is at index 30 of the vtable of the
  IClient part on Windows only; the plugin has to call it through that base". `gamedata-check` says the same for a
  Windows table without `part`: "has no slot in the Windows vtable ...; add part = "IClient" ...". Do not add the
  `part` then: it would change the Linux value.
- If the two indices are the same number, write the recipe with the part, as in the first case: it gives the same
  Linux value, and on Windows only the part has the function. `propose` does this by itself.

## Check

`gamedata-check <dir> <file>` says `ok` for an index its recipe computes, `differs  ... 40 -> 37` for a wrong one
and `missing` for one the file lacks; `--write` corrects both. A vtable index without a recipe is not checked.

A vtable index gets one recipe: the Windows index is translated from the method's own Linux slot, so a second recipe
would count the same slots again.
