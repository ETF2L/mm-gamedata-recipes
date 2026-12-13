# Values the file does not have yet

Follow this page only when the user asks for a value the gamedata file lacks: a `linux64` value next to a `linux`
one, or a new entry. Without such a request, a missing value is not your work.

`gamedata-check` computes a Linux value only where the file has one. So you put a placeholder into the file, `0`, let
the recipe compute the real number, check that it is the right one, and let `--write` replace the placeholder. The
placeholder is the only number you ever type into the file, and it never stays there.

Without a number in the file, nothing proves the recipe. The proof has to come from elsewhere, and this page says
from where for each case.

## A linux64 value next to a linux one

The `linux` value proves the recipe; the same recipe, on the 64-bit binary, gives the `linux64` value.

1. Write the recipe for the `linux` value first, by the page for its kind, until `gamedata-check` says `ok`.
2. Add the placeholder to the entry, written like the file's other numbers, after the `"linux"` line:

   ```
   "CBaseClient::m_NetChannel"
   {
   	"linux"		"196"
   	"linux64"	"0"
   }
   ```

3. Make sure the recipe applies to `linux64`: no platform tables, or one for `linux64` too ([recipes.md](recipes.md)).
   Run `gamedata-check <dir> <file>`:

   ```
   ok       linux    tf       CBaseClient::m_NetChannel: 196
   differs  linux64  tf       CBaseClient::m_NetChannel: 0 -> 224
   ```

4. Prove the 64-bit number: print the function from the 64-bit binary (`gamedata-utils disassemble <dir> <library>
   linux64 <symbol>`) and find the instruction the pattern matched. It must do the **same job** as the 32-bit one
   ("load the member into the return value, then return"). A pattern that matches some other instruction on 64-bit
   gives a number, but the wrong one. For a vtable index, `gamedata-utils xrefs <dir> <library> linux64 <symbol>`
   must list the class with that index.
5. When the only `differs` lines are your placeholders, run `gamedata-check --write <dir> <file>`. (`--write` writes
   every value that differs; if another value differs, stop and report it first.)

### A patch or an address

The `"linux64"` section of a patch or an address needs more than a number:

- The signature it counts from must have a `"linux64"` key. If it has none, check that the 64-bit binary has the same
  symbol (`gamedata-utils symbols <dir> <library> linux64 '<Class>::<Method>\('`) and add
  `"linux64"	"@<the same symbol>"` after its `"linux"` line. If the symbol is not there, stop and report.
- Copy the `"linux"` section as `"linux64"`, with the placeholder `0h` (or `0x0`, or `0`: as the Linux offset is
  written) for the first `"offset"` or `"read"`.
- For a patch, the `"verify"` and `"patch"` bytes may differ on 64-bit. Run `gamedata-check`: it names the place the
  recipe found (`at 13dh: the verify bytes are not there`). Print that place:

  ```
  $ gamedata-utils disassemble <dir> server linux64 _ZN9CTFPlayer14GetLoadoutItemEiib 132 13f
    fbabc2  +132   E8 19 77 E9 FF           call _ZN24CTeamplayRoundBasedRules18IsInTournamentModeEv
    fbabc7  +137   48 8B 55 C0              mov rdx, [rbp-0x40]
    fbabcb  +13b   84 C0                    test al, al
    fbabcd  +13d   74 92                    jz 0x0000000000fbab61
  ```

  The 32-bit `jz` is a near jump (`0F 84` and four distance bytes, 6 bytes); the 64-bit one is a short jump (`74 92`,
  2 bytes). Carry the patch over by this table, and only by it:

  | The linux patch | linux64 `"verify"` | linux64 `"patch"` |
  |---|---|---|
  | all `\x90` (removes the instruction) | the bytes that say what the instruction is: `\x74` for a short `jz`, `\x0F\x84` for a near one, `\xE8` for a `call`; each byte of a four-byte distance after it as `\x2A` (`\xE8\x2A\x2A\x2A\x2A`) or left out | as many `\x90` as the 64-bit instruction has bytes (`\x90\x90`) |
  | `\xEB` over a short `\x74`/`\x75` | the same, when the 64-bit instruction is a short `jz`/`jnz` too | `\xEB` |
  | `\x90\xE9` over a near `\x0F\x84`/`\x0F\x85` | the same, when the 64-bit instruction is a near `jz`/`jnz` too | `\x90\xE9` |
  | anything else, or the 64-bit instruction is of another kind | stop: the patch must be designed by its author; report it | |

  Never keep the real bytes of a four-byte address or distance in `"verify"`: they change with every build. These
  bytes are the only ones you type; `gamedata-check` proves them (`the verify bytes are not there`, `the patch ends
  inside an instruction` when they do not fit the place the recipe found).

  The 64-bit instruction must do the same job as the 32-bit one. Member offsets around it differ (pointers are 8
  bytes), so compare by the landmarks: the same named call or global before it, the same kind of test and jump. A
  chain like `mov eax, [eax+0x1c]` / `mov esi, [eax+0x30]` on 32-bit and `mov rax, [rax+0x38]` / `mov ecx,
  [rax+0x58]` on 64-bit after the same `mp_tournament` is the same job.

- `--write` changes the gamedata file: read it again before you edit it by hand once more.

## A new entry

The user names what they need ("the offset of `m_bRegenerating` in `CTFPlayer`", "the vtable index of
`CTFPlayer::GiveNamedItem`") and the name the plugin looks it up by.

1. Add the entry to the right section of the `"tf"` game section with the placeholder for each platform the user
   wants: `"linux" "0"`, `"linux64" "0"`.
2. Write the recipe by the page for its kind. Since the file's number cannot guide you, the proof is:
   - **a vtable index**: the method's own symbol in an `in vtable` line of `xrefs`, for the class the user named. The
     tool counts the slots; nothing to doubt.
   - **a member offset**: a getter or setter named after the member that does nothing else (`IsRegenerating`
     returning `movzx eax, byte ptr [...]`). Without one, report what you found and leave the placeholder out of
     the file. As for every value, add a second recipe in another function that computes the same number when one
     shows the member ([recipes.md](recipes.md), "Two recipes for one value"); without one, the getter's recipe is
     enough.
   - **a patch or an address**: the user must tell you which instruction and what the patch does; you find it by its
     landmarks ([mempatches-and-addresses.md](mempatches-and-addresses.md)) and must be able to say the landmark
     sentence. If the user cannot say which instruction, do not choose one.
3. `gamedata-check` shows `differs ... 0 -> <number>`. If the proof holds, `gamedata-check --write`. In the report,
   say how each new number is proven.
