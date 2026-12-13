# Signatures: finding a function in the Windows binary

A `"Signatures"` entry names a function. On Linux by its symbol, on Windows by the bytes it starts with:

```
"CTFPlayer::GetLoadoutItem"
{
	"library"	"server"
	"linux"		"@_ZN9CTFPlayer14GetLoadoutItemEiib"
	"windows"	"\x55\x8B\xEC\x83\xEC\x10\x53\x56\x8B\xF1\x8B\x0D\x2A\x2A\x2A\x2A"
}
```

`\x2A` stands for "any byte". The job: find the Windows function that is the same function as the Linux symbol, then
let the tool make a signature that matches only there.

## Step 1: find

Take the Linux symbol without the `@`, the entry's library (`server` if the entry has no `"library"` key) and the
Windows platform:

```
$ gamedata-utils find <dir> engine windows _ZN11CBaseClient13GetNetChannelEv
linux      _ZN11CBaseClient13GetNetChannelEv
           CBaseClient::GetNetChannel()
           at 0x3c2d0, 14 bytes
candidate  sub_10083270  strong
           at 0x10083270, 7 bytes
           - vtable of CBaseClient at +4: Linux index 19, Windows index 18
           - vtable of CGameClient at +4: Linux index 19, Windows index 18
           signature  \x8B\x81\xC0\x00\x00\x00\xC3  (unique)
result     strong: sub_10083270 is the Windows function
```

Read the last line, `result`:

| `result` | Meaning | Do |
|---|---|---|
| `strong: sub_... is the Windows function` | Proven. | Step 2 with that candidate. |
| `weak: compare the candidates ...` | The tool has hints, no proof. | "When the result is weak" below. |
| `none: nothing points to a Windows function` | No hints. | "When find finds nothing" below. |

The lines under a candidate say why the tool thinks so:

| Evidence line | How much it is worth |
|---|---|
| `vtable of X: Linux index n, Windows index m` | Proof: both binaries name the class of the vtable. |
| `the only function with "..." in both binaries` | Strong, unless the function was inlined into another one on Windows. |
| `has "..." (a Linux functions, b Windows functions have it)` | A hint. |
| `shares n of m identified callers and callees ... (p% alike)` | Above about 70% with several shared: strong. Below: a hint. |

For `windows64`, run the same command with `windows64`: the tool then compares with the `linux64` binary. The symbol
is usually the same; if `find` says `no symbol`, take the `linux64` symbol of the entry.

## Step 2: write the recipe

A strong result needs the shortest recipe there is: a table named like the entry, with the entry's library and an
empty table per Windows platform. The function is then "the counterpart of the entry's Linux symbol", which is what
`find` just proved.

```toml
["CBaseClient::GetNetChannel"]
library   = "engine"
windows   = {}
windows64 = {}
```

`gamedata-utils propose` prints exactly this for every entry with a strong result, so you rarely write it
yourself. Then `gamedata-check --write <dir> <file>` computes the signature and writes it into the gamedata file:

```
written  windows  tf       Signatures/CBaseClient::GetNetChannel: \x8B\x81\xC0\x00\x00\x00\xC3
```

Never type, shorten, extend or edit a signature by hand.

A signature gets one recipe: a name has one signature per platform, and a second signature table of the name is an
error.

## When the result is weak

The tool lists up to five candidates. You decide by comparing each with the Linux function. Work through this
checklist; it takes a few minutes per function.

1. Print the Linux function and write down its **landmarks**:

   ```
   gamedata-utils disassemble <dir> <library> linux <symbol>
   ```

   Landmarks are what both compilers must keep:
   - texts: notes like `; "Item Whitelist file '%s' could not be found..."`
   - calls to named functions: `call _ZN9KeyValuesC1EPKc`, `call Msg`
   - unusual numbers: `0x3e8`, `0x7fffffff`, a float like `0x447a0000` (not small ones like 0, 1, 4, 8)
   - the size: a 20 byte function is not the counterpart of a 2000 byte one

2. Print each candidate, best first:

   ```
   gamedata-utils disassemble <dir> <library> windows sub_10530590
   ```

   In a Windows listing, the tool names what it knows: `call [Msg]` is an imported function; a note like
   `; CTFPlayer::Regenerate(bool)` after `call sub_...` is the Linux name of that function.

   **Look at the second line of the Windows listing.** `; is CTFGameRules::IsHolidayActive(int) const` means the tool
   has already identified this function as another Linux function. If that name is not your symbol, it is not your
   function, however alike the code looks: your function was most likely inlined into it. Do not take it; report
   "inlined on Windows into <that name>".

3. Accept a candidate only if **all** of this holds:
   - the listing does not name it as another function (see above);
   - at least two different landmarks of the Linux function are in it (two texts, or a text and a named call, or a
     named call and an unusual number);
   - no landmark of the Linux function is missing from it without a reason you can name (a text missing because the
     Linux listing shows it in the `.cold` part is fine);
   - no other candidate fits as well.

4. If one candidate passes: the tool still cannot prove it by itself, so the recipe must name the function another
   way. Use a landmark that only this function has ([recipes.md](recipes.md), "A signature"):
   - a text only it uses: `windows = { text = "<the whole string>" }`. Check with
     `gamedata-utils strings <dir> <library> windows '<part of it>'` that exactly one function uses it;
   - or a place where it is called: `via` and `via_pattern`, see "When find finds nothing".

   `gamedata-check --write` then writes its signature. Say in your report which landmarks matched.

5. If none passes, or two pass: go on with "When find finds nothing". If that ends without a function, leave the
   Windows key out and report the entry.

## When find finds nothing

Small functions without texts leave no traces of their own. Find them through a function that calls them.

Two things to know before you start. The best weak candidate can simply be wrong. And a function can be inlined on
one system only: if the Linux binary has no call of it where the source would have one (its body is inside the
caller there), take a function that uses it on Linux, `find` that function's Windows counterpart (it must be
`strong`), and look in the **Windows** listing for the call that does the job; the `via_pattern` is then anchored
on the Windows surroundings alone.

1. Who calls it on Linux?

   ```
   gamedata-utils xrefs <dir> <library> linux <symbol>
   ```

   Pick a caller with a distinctive name, preferably a big one.

2. Find that caller on Windows: `gamedata-utils find <dir> <library> windows <caller-symbol>`. You need a `strong`
   result. If it is not, try the next caller.

3. Print both callers and find the call:

   ```
   gamedata-utils disassemble <dir> <library> linux <caller-symbol> | grep -n -C 6 '<symbol>'
   gamedata-utils disassemble <dir> <library> windows <caller sub_...>
   ```

   In the Linux listing, note what stands right before and after the call of your function: a text, another named
   call, a number. In the Windows listing, find the same surroundings. The `call sub_...` between them is your
   function.

4. Check the function you found: print it, compare it with the Linux function (the checklist above, step 3,
   including the `; is ...` line: a function the tool names as something else is not yours). For a
   tiny function, the instructions themselves must mean the same: a Linux `mov eax, [eax+0xc4]` / `ret` and a
   Windows `mov eax, [ecx+0xc0]` / `ret` are the same getter.

5. Write the recipe that names the function by this call, so the tool finds it again on every build: `via` is the
   Linux symbol of the caller, `via_pattern` a pattern over the caller's **Windows** listing whose capture group is on
   the call, anchored on the surroundings you found in step 3.

   ```toml
   ["CDemoFile::WriteRawData"]
   library = "engine"
   windows = { via = "_ZN17CHLTVDemoRecorder13WriteMessagesE...", via_pattern = 'push "landmark text"\n(?:.*\n){0,4}?(call) sub_' }
   ```

   `gamedata-check --write` then writes the signature. If it says the pattern matches 0 or 2 times, look at the
   listing again and adjust the pattern. If the caller itself has only weak evidence, name the caller by a call in
   turn (`via` as a table, see [recipes.md](recipes.md)).

**The function may not exist on Windows.** Compilers put small functions inside their callers (inlining). Signs: in
step 3 the Windows caller has no call at that place, but the landmarks of your function appear inside the caller
itself. Then there is nothing to sign. Write no recipe for it, add nothing in its place, and report "inlined on
Windows, in sub_... (the Windows <caller name>)". The plugin's author must decide what to do instead.

A second way in, when the function has a text that `find` did not use: search it and look who uses it.

```
gamedata-utils strings <dir> <library> windows 'part of the text'
```

## When the Linux symbol is not a function

`find` says `no symbol` although the file has it, and `gamedata-utils symbols` does not list it: the symbol names
a variable (`host_client`, `g_pGameRules`), not a function. Windows has no name for it, and a signature cannot
point at data. Such entries are done with a signature of a **function that uses the variable** plus an
`"Addresses"` entry that reads the variable's address out of that function, which is a design decision of the
plugin's author. Leave the Windows key out and report it.

## When there is no unique signature

`signature  none: the code of this function is in the binary N times` means the function is byte for byte like N-1
others (empty functions, identical getters). SourceMod cannot tell them apart either. `gamedata-check` then says
`failed ... it has no unique signature` for its recipe: remove the Windows table of that platform and report the
entry. A signature that matches several times is worse than none: SourceMod takes the first match, which is a
different function.

## Repairing a broken signature

After a game update, `gamedata-check` says `differs` for a signature whose recipe still finds the function: the
detail names what is wrong with the file's (`matches nowhere`, `matches N times`, `has fixed bytes on an address
that Windows relocates`, `matches at 0x..., not at sub_...`) and the new signature after `->`. Run
`gamedata-check --write`. There is nothing to do by hand.

A signature without a recipe is not checked at all. Give it one (step 1 and 2), and it is repaired the same way from
then on.

`failed` for a signature means its recipe no longer finds the function: the function lost its text, moved out of
the caller the recipe names, or was inlined. Go through this page again for that function and write a recipe that
holds.
