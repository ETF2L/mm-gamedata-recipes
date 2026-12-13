# Reading the listings

Two commands print a function. Read with the first, write patterns against the second.

`gamedata-utils disassemble <dir> <library> <linux|linux64> <symbol>` prints one instruction per line with
everything you need to understand it:

```
  876dcf  +20f   8D 83 8C D2 A7 FF        lea eax, [ebx-0x582d74]  ; " -> %s '%s'\n"
address   offset bytes                    instruction              ; what it refers to
```

- **address**: where the instruction is in the binary. Changes with every build. Never write it into a file.
- **+offset**: bytes from the start of the function, in hex. This is what a patch's `"offset"` and an address's
  `"read"` count.
- **bytes**: the instruction as it is stored, in hex. A patch's `"verify"` bytes are the first of these.
- **instruction**: Intel syntax, the destination first: `mov eax, [ecx+0xc0]` loads from memory into `eax`.
- **note** after `;`: the text of a string, or the name of the function or variable behind an address.

`gamedata-check --disassemble <dir> <library> <linux|linux64> <symbol>` prints only the address and the instruction:
exactly the text a pattern sees. The note is **not** part of it.

Numbers in instructions are hex (`0xc4`). Convert with the shell: `printf '%d\n' 0xc4` gives 196,
`printf '%x\n' 196` gives c4.

## 32-bit and 64-bit look different

| | Linux 32-bit (`linux`) | Linux 64-bit (`linux64`) |
|---|---|---|
| The object (`this`) | first argument on the stack: `mov eax, [ebp+0x8]` | `rdi` |
| Other arguments | on the stack: `[ebp+0xc]`, `[ebp+0x10]`, ... | `rsi`, `rdx`, `rcx`, `r8`, `r9` |
| Return value | `eax` (`al` for a bool) | `rax` (`eax`, `al` for smaller types) |
| A member of the object | `[eax+0xc4]` after `mov eax, [ebp+0x8]` | `[rdi+0xe0]` |
| A call of a function in the same binary | `call _ZN...` (the name) | `call _ZN...` |
| A call of an imported function | `call Msg` | `call Msg` |
| A text | `lea eax, [ebx-0x582d74]  ; "text"` | `lea rsi, [0x0000000001621ab3]  ; "text"` |
| A global variable | `lea eax, [ebx+0xabd68]  ; filesystem` (the name only in the note) | `lea rax, [mp_tournament]` (the name) |
| First lines of a function | `push ebp` / `mov ebp, esp` / `call __x86.get_pc_thunk.bx` / `add ebx, 0x...` | `push rbp` / `mov rbp, rsp`, or none |

Things that are **only** on 32-bit: `call __x86.get_pc_thunk.bx` followed by `add ebx, 0x...` (it loads the address
of the data), `sub esp, 0xc` / `add esp, 0x10` around calls, and `push` of the arguments before a call.

Member offsets differ between the two: a pointer takes 4 bytes on 32-bit and 8 on 64-bit, so everything after the
first pointer in an object moves. Never derive a `linux64` member offset from the `linux` one; read it from the
64-bit listing.

## What stays the same between builds: landmarks

Compilers reorder and rewrite code from one build to the next, but they cannot change what the code refers to:

| Landmark | Example | In a pattern? |
|---|---|---|
| A call of a named function | `call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv` | Yes. The best. |
| A call of an imported function | `call Msg`, `call Warning` | Yes, when there are few of them. |
| A named global variable | `lea rax, [mp_tournament]` (64-bit) | Yes, on 64-bit. On 32-bit the name is only in the note. |
| `ret` | the end of a getter | Yes. |
| An unusual number | `cmp eax, 0x3e8`, a float like `0x447a0000` | Yes. Not small numbers (0, 1, 2, 4, 8, 0xc, 0x10, -1). |
| A text | `; " -> %s '%s'\n"` | **No**, the note is not in the pattern's listing. Use it to find your way, and anchor the pattern on a call next to it. |
| An address or jump target | `0x00bd5a5c`, `jz 0x00bd5a43`, `[ebx-0x582d74]` | **No.** Differs with every build. |
| The order of blocks | "the third `jz`" | **No.** Compilers reorder. Count only between two landmarks. |

To find a place, name it by its landmarks ("the `jz` right after `test al, al` after the call of
`IsInTournamentMode`").

## Typical shapes

A getter (`CBaseClient::GetNetChannel`), 32-bit on the left, 64-bit on the right:

```
mov eax, [ebp+0x8]                     mov rax, [rdi+0xe0]
pop ebp                                ret
mov eax, [eax+0xc4]
ret
```

A getter of a bool (`CTFPlayer::IsRegenerating`):

```
mov eax, [ebp+0x8]                     movzx eax, byte ptr [rdi+0x2703]
pop ebp                                ret
movzx eax, byte ptr [eax+0x2287]
ret
```

A setter (`CBaseClient::SetSignonState_Internal`; the new value is the second argument):

```
mov eax, [ebp+0x8]                     mov [rdi+0xe8], esi
mov edx, [ebp+0xc]                     mov dword ptr [rdi+0xec], 0x0
mov dword ptr [eax+0xcc], 0x0          ret
mov [eax+0xc8], edx
pop ebp
ret
```

The two platforms do the same two stores in another order. Match the store of the argument (`edx` from `[ebp+0xc]`,
`esi`), not the position.

A test of a call's result that skips code:

```
call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv
add esp, 0x10
test al, al
jz 0x00bd5a5c
```

A message with a text, 32-bit:

```
lea eax, [ebx-0x582d74]  ; " -> %s '%s'\n"
push eax
call Msg
```

## Long listings

A big function has thousands of lines. Do not read them all:

```
gamedata-utils disassemble <dir> server linux _ZN15CEconItemSystem15ReloadWhitelistEv | grep -n -C 6 'item_whitelist'
gamedata-utils disassemble <dir> server linux _ZN15CEconItemSystem15ReloadWhitelistEv 200 220
```

The first shows 6 lines around every line with that text; the second only the instructions from offset `+200` to
`+220`. Without offsets, `gamedata-utils disassemble` appends the function's `.cold` part (error paths the compiler
moved out); a pattern does not see that part.
