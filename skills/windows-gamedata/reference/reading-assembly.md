# Reading the listings

`gamedata-windows disassemble` prints one instruction per line:

```
103c26e2  +1a2   68 50 9C 82 10           push " -> %s '%s'\n"
address   offset bytes                    instruction      ; what it refers to
```

- **address**: where the instruction is in the binary. Changes with every build. Never write it into a file.
- **+offset**: bytes from the start of the function, in hex. This is what `"offset"` and `"read"` count.
- **bytes**: the instruction as it is stored, in hex. `verify` and `patch` are made of these.
- **instruction**: Intel syntax, the destination first: `mov eax, [ecx+0xc0]` loads from memory into `eax`.
- **note** after `;`: on Linux the text of a string and the name of a variable; on Windows the readable name of a
  called function. In a Windows listing the text of a string stands in the instruction itself (`push "text"`), as
  does the Linux symbol of a called function the tool has identified (`call _ZN...`).

Numbers in instructions are hex (`0xc0`). Convert with the shell: `printf '%d\n' 0xc0` gives 192,
`printf '%x\n' 192` gives c0.

## The same function looks different on each system

| | Linux 32-bit (`linux`) | Windows 32-bit (`windows`) | Linux 64-bit (`linux64`) | Windows 64-bit (`windows64`) |
|---|---|---|---|---|
| The object (`this`) | first argument on the stack: `[ebp+0x8]` | `ecx` | `rdi` | `rcx` |
| Other arguments | on the stack: `[ebp+0xc]`, `[ebp+0x10]`, ... | on the stack: `[ebp+0x8]`, `[ebp+0xc]`, ... | `rsi`, `rdx`, `rcx`, `r8`, `r9` | `rdx`, `r8`, `r9`, then the stack |
| Return value | `eax` | `eax` | `rax` | `rax` |
| A member of the object | `[eax+0xc4]` after `mov eax, [ebp+0x8]` | `[ecx+0xc0]`, or `[esi+0xc0]` after `mov esi, ecx` | `[rdi+0xe0]` | `[rcx+0xd8]` |
| A call of a function in the same binary | `call _ZN...` (the name) | `call _ZN...` when the tool knows its Linux name, else `call sub_10322050` | the name | `call sub_180...` |
| A call of an imported function (`Msg`, `Warning`) | `call Msg` | `call [Msg]` | `call Msg` | `call [Msg]` |
| A text | `lea eax, [ebx-0x582d74]  ; "text"` | `push "text"` | `lea rdi, [0x...]  ; "text"` | `lea rcx, [0x...]  ; "text"` |
| A global variable | `[ebx+0x118bc0]  ; name` | `[0x10a7cec4]` (no name) | `[name]` | `[0x180...]` (no name) |
| First lines of a function | `push ebp` / `mov ebp, esp` / `call __x86.get_pc_thunk...` | `push ebp` / `mov ebp, esp`, or none | `push rbp` / `mov rbp, rsp` | `sub rsp, 0x28` or `mov [rsp+0x8], rbx` |

Things that are **only** on Linux 32-bit and have no counterpart: `call __x86.get_pc_thunk.bx` followed by
`add ebx, 0x...` (it loads the address of the data), and `sub esp, 0xc` / `add esp, 0x10` around calls.

## What stays the same: landmarks

Compilers reorder and rewrite code, but they cannot change what the code refers to:

| Landmark | Example | Use |
|---|---|---|
| A text | `; "Item Whitelist file '%s' could not be found..."` | The best. The same text is in both binaries. |
| A call of an imported function | `call Msg` / `call [Msg]` | Good, when there are few of them. |
| A call of a named function | `call _ZN9KeyValuesC1EPKc` on both systems | Good, when the Windows listing names it (not `call sub_...`). |
| An unusual number | `cmp eax, 0x3e8`, `push 0x447a0000` | Good. Not small numbers (0, 1, 2, 4, 8, 0xc, 0x10, -1). |
| A member offset | `[esi+0x4de8]` | **No.** Differs between the systems. |
| An address or jump target | `0x10829c50`, `jz 0x103c25fa` | **No.** Differs with every build. |
| The order of blocks | "the third `jz`" | **No.** Compilers reorder. Count only between two landmarks. |

To find a place, name it by its landmarks ("the `jz` after the call that follows the text `item_whitelist`"), then
look for the same landmarks in the other listing.

## Typical shapes

A getter, on Linux and on Windows:

```
mov eax, [ebp+0x8]          mov eax, [ecx+0xc0]
mov eax, [eax+0xc4]         ret
ret
```

A test of a call's result that skips code:

```
call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv      call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv
test al, al                                                   test al, al
jz 0x00f17c60                                                 jz 0x104d3301
```

A message with a text:

```
lea eax, [ebx-0x582d74]  ; " -> %s '%s'\n"                    push " -> %s '%s'\n"
push eax                                                      call [Msg]
call Msg
```

## Long listings

A big function has thousands of lines. Do not read them all:

```
gamedata-windows disassemble <dir> server windows sub_103c2540 | grep -n -C 6 'item_whitelist'
gamedata-windows disassemble <dir> server windows sub_103c2540 190 1c0
```

The first shows 6 lines around every line with that text; the second only the instructions from offset `+190` to
`+1c0`.
