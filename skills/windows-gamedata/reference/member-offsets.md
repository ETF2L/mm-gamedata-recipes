# Member offsets: where a member is in an object

An `"Offsets"` entry named after a member (`CBaseClient::m_NetChannel`) holds how many bytes into the object the
member is:

```
"CBaseClient::m_NetChannel"
{
	"windows"	"192"
	"linux"		"196"
}
```

Linux and Windows lay objects out differently. The Windows number is often close to the Linux one, and **never** to
be derived from it. You read it from Windows code that uses the member.

## The idea

Some function reads or writes the member. On Linux, that function has a name. Its Windows counterpart uses the same
member, at the Windows offset. So: find a small Linux function that uses the member, find its Windows counterpart,
read the number there.

## Step 1: which Linux function shows the member?

In this order:

1. **The recipe file.** If `<name>.recipes.toml` next to the gamedata file has a recipe of the entry's name, its
   `function` is the Linux function, and its `pattern` shows which instruction holds the number:

   ```toml
   ["CBaseClient::m_NetChannel"]
   library  = "engine"
   function = "_ZN11CBaseClient13GetNetChannelEv"
   pattern  = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
   ```

2. **Comments in the gamedata file** above the entry. Authors usually write where they got the number.

3. **A getter or setter named after the member.** For `m_NetChannel`, look for `GetNetChannel`; for `m_iHealth`,
   `GetHealth` or `SetHealth`:

   ```
   gamedata-windows symbols <dir> engine linux 'CBaseClient::(Get|Set)NetChannel'
   ```

Then prove that the function really shows the member: print it and look for the file's **Linux** value.

```
$ gamedata-windows disassemble <dir> engine linux _ZN11CBaseClient13GetNetChannelEv
   3c2d0  +0     55                       push ebp
   3c2d1  +1     89 E5                    mov ebp, esp
   3c2d3  +3     8B 45 08                 mov eax, [ebp+0x8]
   3c2d6  +6     5D                       pop ebp
   3c2d7  +7     8B 80 C4 00 00 00        mov eax, [eax+0xc4]
   3c2dd  +d     C3                       ret
```

The file says Linux 196. 196 is `0xc4` in hex (`printf '%x\n' 196`). The listing has `[eax+0xc4]`: this is the
instruction that reads the member. Remember what it does: "load the member into the return value, then return".

If the file's Linux value is nowhere in the function, it is the wrong function (or the Linux value counts from a
base class: see "Offsets that count from a base class" below). Do not go on with a function that does not show the
Linux value.

## Step 2: the Windows counterpart

```
$ gamedata-windows find <dir> engine windows _ZN11CBaseClient13GetNetChannelEv
candidate  sub_10083270  strong
result     strong: sub_10083270 is the Windows function
```

You need a `strong` result, or a weak one you confirmed ([signatures.md](signatures.md)). Without the right
function, there is no value.

## Step 3: read the Windows number

```
$ gamedata-windows disassemble <dir> engine windows sub_10083270
10083270  +0     8B 81 C0 00 00 00        mov eax, [ecx+0xc0]
10083276  +6     C3                       ret
```

Find the instruction that does the same job as the Linux one: "load the member into the return value, then return".
Here `mov eax, [ecx+0xc0]`. On Windows the object is in `ecx` (32-bit) or `rcx` (64-bit); on Linux 32-bit it comes
from `[ebp+0x8]`, on Linux 64-bit it is in `rdi`. See [reading-assembly.md](reading-assembly.md).

`0xc0` is 192 (`printf '%d\n' 0xc0`): the value you expect. Do not write it into the file; write the recipe that
finds it (step 4).

In a longer function, match the instruction by its surroundings, not by its position: the same call before it, the
same comparison after it, the same text nearby. If two instructions could be the one, you have no value: report the
entry.

For `windows64`: the same with `linux64` and `windows64`. The example gives `mov rax, [rcx+0xd8]`: 216.

## Offsets that count from a base class

Some offsets are counted from a part of the object, not from its start. The recipe or the comments say so
("the offset counts from the IHLTVDirector part, which starts 12 bytes in"), and the Linux listing then shows the
file's value **plus** that distance (file says 16, listing says `[eax+0x1c]` = 28 = 16 + 12).

On Windows the function that is called through that base gets a pointer to that part already, so the listing
usually shows the value directly:

```
$ gamedata-windows find <dir> server windows _ZN13CHLTVDirector12GetPVSEntityEv
candidate  sub_101c7c00  strong
           - vtable of CHLTVDirector at +12: Linux index 6, Windows index 5
$ gamedata-windows disassemble <dir> server windows sub_101c7c00
101c7c00  +0     8B 41 10                 mov eax, [ecx+0x10]
101c7c03  +3     C3                       ret
```

The evidence line says `vtable of CHLTVDirector at +12`: this function belongs to the base that starts 12 bytes
into the object, and `ecx` points there. `0x10` is 16: the Windows value is 16, with nothing to subtract.

If the evidence line has no `at +N` (the function belongs to the class itself), `ecx` points to the start of the
object: subtract the base's Windows offset, which the `vtable` command prints as `Windows at +N`, with `add` in the
recipe (`windows = { pattern = '...', add = -12 }`). If you are not sure which case you have, report the entry
instead of guessing.

## Step 4: write the recipe

Add a `windows` and a `windows64` table to the entry's recipe, each with a pattern over the **Windows** listing
whose capture group is around the number. If the entry has no recipe yet, write one with the function and the
patterns inside the Windows tables ([recipes.md](recipes.md), "A member offset").

```toml
["CBaseClient::m_NetChannel"]
library   = "engine"
function  = "_ZN11CBaseClient13GetNetChannelEv"
pattern   = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
windows   = { pattern = '^mov eax, \[ecx\+(0x[0-9a-f]+)\]\nret$' }
windows64 = { pattern = '^mov rax, \[rcx\+(0x[0-9a-f]+)\]\nret$' }
```

The function of a Windows table is the counterpart of `function`; it must have a `strong` result in `find`. If it
has not, name it by `text` or `via` ([signatures.md](signatures.md)). When the member is easier to see in another
function on Windows, give the Windows table its own `function`.

Then `gamedata-check --write <dir> <file>` writes the number, which must be the one you read in step 3:

```
written  windows  tf       CBaseClient::m_NetChannel: 192
```

If it says the pattern matches 0 or 2 times, adjust the pattern to the listing: anchor it on what stands next to
the instruction (the `ret` after it, a named call before it), never on addresses or `sub_...`.
