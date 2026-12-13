# Member offsets: where a member is in an object

An `"Offsets"` entry named after a member (`CBaseClient::m_NetChannel`) holds how many bytes into the object the
member is:

```
"CBaseClient::m_NetChannel"
{
	"linux"		"196"
	"linux64"	"224"
}
```

The binary has no table of members. You read the number out of code that uses the member: a function of the class
that reads or writes it. The file's number tells you which instruction that is; the recipe then finds the same
instruction on every build.

`gamedata-utils propose` (SKILL.md, step 1) writes the recipe by itself when the class has a plain getter or setter
named after the member (`m_NetChannel`: `GetNetChannel`) that returns or stores it, and a second one when a second
accessor does the same. You get here when it has none, when the getter does more than that, when the offset counts
from a base class part, or for a second recipe ("A second recipe" below).

## Step 1: which function shows the member?

In this order:

1. **The recipe file and the comments.** A recipe of the entry's name (for `windows`, say) or a comment above the
   entry often names the function the author read.

2. **A getter or setter named after the member.** For `m_NetChannel`, look for `GetNetChannel`; for `m_iHealth`,
   `GetHealth` or `SetHealth`; for `m_bRegenerating`, `IsRegenerating`:

   ```
   $ gamedata-utils symbols <dir> engine linux 'CBaseClient::(Get|Set|Is)NetChannel'
   symbol     _ZN11CBaseClient13GetNetChannelEv
              CBaseClient::GetNetChannel(), 14 bytes
   ```

   Small functions (under about 40 bytes) are the best: they do one thing.

3. **Any function of the class that uses the number.** Convert the file's number to hex (`printf '%x\n' 196` gives
   `c4`) and search the class's functions for it:

   ```
   for s in $(gamedata-utils symbols <dir> engine linux '^CBaseClient::[A-G]' | awk '/^symbol/{print $2}'); do
   	gamedata-check --disassemble <dir> engine linux "$s" | grep -q -E '\+0xc4\]' && echo "$s"
   done
   ```

   `symbols` prints at most 40 names ("more than 40 symbols match: narrow the pattern"), so split the class by the
   first letter of the method (`[A-G]`, `[H-O]`, `[P-Z]`). Every name it prints is a function that uses something at
   `+0xc4`; most of them for other objects. Prefer small functions whose name says what they do with the member.

Then prove that the function really shows the member: print it and find the file's **Linux** number.

```
$ gamedata-utils disassemble <dir> engine linux _ZN11CBaseClient13GetNetChannelEv
   3c2d0  +0     55                       push ebp
   3c2d1  +1     89 E5                    mov ebp, esp
   3c2d3  +3     8B 45 08                 mov eax, [ebp+0x8]
   3c2d6  +6     5D                       pop ebp
   3c2d7  +7     8B 80 C4 00 00 00        mov eax, [eax+0xc4]
   3c2dd  +d     C3                       ret
```

The file says 196, which is `0xc4`. The listing has `mov eax, [eax+0xc4]`, after `mov eax, [ebp+0x8]` loaded the
object: this is the instruction that reads the member. Say in one sentence what it does: "load the member into the
return value, then return".

Accept the function only if:

- the instruction works on the object of the member's class (`this`: `[ebp+0x8]` on 32-bit, `rdi` on 64-bit; see
  [reading-assembly.md](reading-assembly.md)), not on some other pointer it loaded;
- the function's name fits what the instruction does with the member (a getter reads it, a setter writes it);
- the number is in it once, or every place does the same job.

If the file's Linux number is nowhere in the function, it is the wrong function, or the number counts from a base
class ("Offsets that count from a base class" below). Do not go on with a function that does not show the number.

## Step 2: the 64-bit listing

If the file has a `linux64` value, print the same function from the 64-bit binary:

```
$ gamedata-utils disassemble <dir> engine linux64 _ZN11CBaseClient13GetNetChannelEv
   57d90  +0     48 8B 87 E0 00 00 00     mov rax, [rdi+0xe0]
   57d97  +7     C3                       ret
```

Find the instruction that does the same job: "load the member into the return value, then return". Here
`mov rax, [rdi+0xe0]`; `0xe0` is 224, the file's `linux64` value. If the file has no `linux64` value, skip this.

A 64-bit number that is not the file's means you have the wrong instruction on one of the two platforms. Look at
both again. Two platforms that agree with the file are strong proof.

## Step 3: write the recipe

The pattern captures the number in the instruction you found and anchors on what stands around it
([recipes.md](recipes.md)).
For a getter, the instruction is followed by `ret`:

```toml
["CBaseClient::m_NetChannel"]
# GetNetChannel returns it.
library  = "engine"
function = "_ZN11CBaseClient13GetNetChannelEv"
pattern  = '^mov [er]ax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
```

- `[er]ax` matches `eax` (32-bit) and `rax` (64-bit), so one pattern fits both.
- `(?!ebp)` keeps the pattern off `mov eax, [ebp+0x8]`, which loads the argument, not the member.
- `\w+` allows any register for the object.

Write it against `gamedata-check --disassemble` output, which is what the pattern sees. When the two platforms look
too different for one pattern, give each its own in a platform table:

```toml
["CBaseClient::m_nSignonState"]
# SetSignonState_Internal stores its argument into it.
library  = "engine"
function = "_ZN11CBaseClient23SetSignonState_InternalEi"
linux    = { pattern = '^mov edx, \[ebp\+0xc\]\n(?:.*\n){0,2}?mov \[\w+\+(0x[0-9a-f]+)\], edx$' }
linux64  = { pattern = '^mov \[rdi\+(0x[0-9a-f]+)\], esi$' }
```

Then `gamedata-check <dir> <file>`:

```
ok       linux    tf       CBaseClient::m_NetChannel: 196
ok       linux64  tf       CBaseClient::m_NetChannel: 224
```

If it says the pattern matches 0 or 2 times, adjust the pattern to the listing: anchor it on what stands next to the
instruction (`ret` after it, a named call before it), never on addresses.

## A member at offset 0

The first member of an object is read without a displacement: `mov eax, [eax]`, `movups [rdi], xmm0`. Make the
displacement optional; a capture group that takes no part in the match gives 0:

```toml
pattern = '^mov eax, \[eax(?:\+(0x[0-9a-f]+))?\]\nret$'
```

Such a pattern needs a strong landmark (`ret` of a getter, a named call), since `[reg]` without a number is
everywhere. If you have none, report the entry.

## The size of an array element

An entry like `CFrameSnapshotEntry::size` holds the step from one element of an array to the next. Where the code
reaches one element by its index, the size is hidden in arithmetic (`lea eax, [eax+eax*2]` and then `[ecx+eax*4]`
is index times 12): no number to capture there. Look instead for a loop that walks the array with a pointer: it
moves the pointer by the size in one instruction, `add <register>, <size>`. Such loops are where the array is made
and cleared (right after a `new[]`, which the listing shows as `call _Znaj` on 32-bit and `call _Znam` on 64-bit, in
functions named `Create...`, `Init...` or `Alloc...`), copied or freed.

Search the functions of the class that owns the array for the size in hex, as in step 1 (12 is `0xc`, 24 is `0x18`):

```
for s in $(gamedata-utils symbols <dir> engine linux 'CFrameSnapshotManager::' | awk '/^symbol/{print $2}'); do
	out=$(gamedata-check --disassemble <dir> engine linux "$s" | grep -E 'add \w+, 0xc$' | grep -v esp)
	if [ -n "$out" ]; then echo "$s"; echo "$out"; fi
done
```

(`add esp, 0xc` cleans up the stack after a call on 32-bit: not it.) Most lines it prints are something else: the
address of a member (`add eax, 0xc` right before a `push` and a `call` is `this + 12` passed on), a loop over another
array. Print each candidate around the line and keep only a loop over the elements: the pointer it moves is used for
stores or loads into the element, and a `cmp` and a jump back to the top of the loop follow:

```
$ gamedata-check --disassemble <dir> engine linux64 _ZN21CFrameSnapshotManager19CreateEmptySnapshotEiij
...
a8f61  call _Znam
...
a8f80  mov qword ptr [rax], 0x0
a8f87  add rax, 0x18
a8f8b  mov dword ptr [rax-0x10], 0xffffffff
a8f92  mov qword ptr [rax-0x8], 0x0
a8f9a  cmp rdx, rax
a8f9d  jnz 0x00000000000a8f80
```

The new array is cleared element by element: 0 into the first member, then the pointer moves on by `0x18`, 24, the
file's `linux64` value. The 32-bit listing has the same loop:

```
91e63  add eax, 0x1
91e66  mov dword ptr [ecx], 0x0
91e6c  add ecx, 0xc
91e6f  movq [ecx-0x8], xmm0
91e74  cmp edx, eax
91e76  jnle 0x00091e63
```
The recipe:

```toml
["CFrameSnapshotEntry::size"]
# CreateEmptySnapshot clears each entry of the new array: the pointer steps by
# the size of an entry after storing 0 into its first member.
library  = "engine"
function = "_ZN21CFrameSnapshotManager19CreateEmptySnapshotEiij"
pattern  = '^mov (?:dword|qword) ptr \[\w+\], 0x0\nadd \w+, (0x[0-9a-f]+)$'
```

If no loop moves a pointer by the file's number, report the entry. If a second loop over the elements moves its
pointer by the same number (where the array is copied or freed), give it a second recipe ("A second recipe" below).

## A member of a member

For a member inside an embedded object (the count of a `CUtlVector` inside the object), prefer a getter of exactly
that value (`GetNumRecipients`) over the vector's offset with an `add`.

## A second recipe

Once the first recipe is `ok`, look for a second function that shows the member, and give it a second recipe
([recipes.md](recipes.md), "Two recipes for one value"). This also holds when the first recipe came from
`gamedata-utils propose`. Where to look:

1. the other accessors of step 1, item 2 (a setter next to the getter, the accessor of a base class);
2. the other functions of step 1, item 3, that use the number: run the search if you have not, and take the next
   function that passes the checks of step 1 ("Accept the function only if").

Prove it like the first (steps 1 to 3); both must compute the same number. When no other function passes, keep the
one recipe and name the value in the report as having one recipe. A second recipe costs a few minutes and catches
the update that changes one of the two functions so that its pattern finds a wrong number.

## Distances to a base class part

Some entries are no member but the distance from the start of an object to a part of it: the part of a base class
other than the first (`IServer_from_CHLTVServer`: where the `IServer` part of a `CHLTVServer` starts). Two things
show it:

- **The thunk names.** `_ZThn4_N11CHLTVServer...` is entered with a pointer 4 bytes into the object. They show the
  number, but a recipe cannot read a name.
- **A function that returns the part.** Methods named `GetBaseServer`, `GetBaseEntity`, `GetIServer` and the like
  turn the object's pointer into the part's pointer by adding the distance:

  ```
  $ gamedata-check --disassemble <dir> engine linux _ZN11CHLTVServer13GetBaseServerEv
  104110  push ebp
  104111  mov ebp, esp
  104113  mov eax, [ebp+0x8]
  104116  pop ebp
  104117  add eax, 0x4
  10411a  ret
  $ gamedata-check --disassemble <dir> engine linux64 _ZN11CHLTVServer13GetBaseServerEv
  1155c0  lea rax, [rdi+0x8]
  1155c4  ret
  ```

  `add eax, 0x4` and `lea rax, [rdi+0x8]`: the file's 4 and 8. One pattern for both:

  ```toml
  ["IServer_from_CHLTVServer"]
  # GetBaseServer returns the CBaseServer (IServer) part of the CHLTVServer.
  library  = "engine"
  function = "_ZN11CHLTVServer13GetBaseServerEv"
  pattern  = '^(?:add eax, |lea rax, \[rdi\+)(0x[0-9a-f]+)\]?\nret$'
  ```

Find such a function with `gamedata-utils symbols <dir> <library> linux '<Class>::Get'` and look for one that
returns the part's class. If none exists, the thunk names are the only evidence: no recipe, report the entry with
the thunk names.

## Offsets that count from a base class

Some offsets are counted from a part of the object, not from its start. The comments or the recipe file say so ("the
offset counts from the IHLTVDirector part, which starts 12 bytes in"). The listing then shows the file's number
**plus** that distance (file says 16, listing says `[eax+0x1c]` = 28 = 16 + 12). Write `add` with the distance from
the comment, per platform when it differs:

```toml
["CHLTVDirector::m_iPVSEntity"]
# GetPVSEntity returns it. The offset counts from the IHLTVDirector part,
# 12 bytes (24 on 64-bit) into the CHLTVDirector.
library  = "server"
function = "_ZN13CHLTVDirector12GetPVSEntityEv"
pattern  = '^mov eax, \[(?!ebp)\w+\+(0x[0-9a-f]+)\]\nret$'
linux    = { add = -12 }
linux64  = { add = -24 }
```

Where does such a distance come from, when nothing says it? The names of `non-virtual thunk to ...` symbols carry it:
`_ZThn12_N13CHLTVDirector12GetPVSEntityEv` is entered with a pointer 12 bytes into the object. If the gap between
the listing and the file is exactly such a distance, and the plugin gets the object through that base (an interface
like `IHLTVDirector`), it is the reason. If you cannot name the reason, it is not one: report the entry.
