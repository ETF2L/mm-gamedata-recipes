---
name: linux-gamedata
description: Prove, repair or add the Linux values of a SourceMod gamedata file for Team Fortress 2 - "linux" and "linux64" vtable offsets, member offsets, SourceScramble MemPatches offsets, Addresses reads and numeric Keys - by writing recipes that compute them from the server binaries, with gamedata-check. Use whenever a gamedata file (.txt under gamedata/) has Linux numbers without recipes, its Linux values broke after a TF2 update, gamedata-check reports a failed Linux recipe, or someone asks to "write recipes", "find the Linux offset", "check the gamedata against the binaries" or "add linux64 values".
---

# Linux gamedata for Team Fortress 2

A gamedata file tells SourceMod where things are in the server binaries. On Linux the binaries name their functions,
so a signature is just the name: `"linux" "@_ZN9CTFPlayer14GetLoadoutItemEiib"`. The numbers are the work: the index
of a virtual function, where a member is in an object, the place of a memory patch. They change when Valve updates
the game, and a wrong one crashes the server.

You do not write those numbers. You write **recipes**: short descriptions of how a number is found, in
`<name>.recipes.toml` next to `<name>.txt` (the gamedata file's name with `.txt` replaced:
`sourcetvmanager.games.txt` gets `sourcetvmanager.games.recipes.toml`). The tool `gamedata-check` computes the
numbers from the recipes, compares them with the file and, after a game update, writes the new ones into it.

The numbers in the file are your proof. The plugin's author found them on the build they worked with, and the
plugin works with them. A recipe is right when it computes the number the file has.

You do not need to know assembly well. You need to follow the steps and never guess.

## The three rules

1. **Never type a Linux number into the gamedata file, and never change one by hand.** Numbers change only through
   `gamedata-check --write`, and only from a recipe that has proven itself: it computed the file's number before.
   A recipe you just wrote that computes **another** number than the file is wrong until shown otherwise (step 4);
   never let `--write` "fix" the file to fit it. The one exception is the placeholder `0` of a value the file does
   not have yet ([new-values.md](reference/new-values.md)), and only when the user asked for that value.
2. **The number comes from the listing, not from you.** A pattern captures the number out of the code; it never
   contains the number it is supposed to find, and `add` is only for the reasons
   [recipes.md](reference/recipes.md) names. Never change signatures, names, comments, `"verify"` or `"patch"`
   bytes or Windows values in the gamedata file, nor the Windows tables of recipes that exist. The one exception is
   adding what a new value needs (a `"linux64"` signature key, a `"linux64"` patch section with its bytes), when the
   user asked for it, exactly as [new-values.md](reference/new-values.md) says.
3. **You are done when `gamedata-check` says so** (step 6), not before.

## What you need

- `gamedata-check` and `gamedata-utils` on the PATH. Test: each prints its usage when run without arguments. If
  they are missing, install them from a release of
  [mm-gamedata-recipes](https://github.com/etf2l/mm-gamedata-recipes/releases), 1.2.0 or later (x86_64 Linux, no
  libraries needed):

  ```
  gh release download --repo etf2l/mm-gamedata-recipes --pattern 'gamedata-check-*-linux-x86_64.tar.gz'
  tar -xzf gamedata-check-*-linux-x86_64.tar.gz gamedata-check gamedata-utils
  install -m 755 gamedata-check gamedata-utils ~/.local/bin/
  ```

  Or build them from the repository: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build`, then
  use `build/gamedata-check` and `build/gamedata-utils`: when the tools are not on the PATH, call them by their
  full path in every command below. `gamedata-utils` reads Linux binaries alone for the commands this skill uses.
- A server folder with the Linux binaries:

  | Platform key | engine | server |
  |---|---|---|
  | `linux` | `bin/engine_srv.so` | `tf/bin/server_srv.so` |
  | `linux64` | `bin/linux64/engine_srv.so` | `tf/bin/linux64/server_srv.so` |

  A TF2 dedicated server install has them. From the mm-gamedata-recipes repository,
  `scripts/fetch-binaries.sh <server-dir>` downloads them (with the Windows ones, which you can ignore; no Steam login
  needed).

In the commands below, `<dir>` is the server folder and `<file>` the gamedata file.

## The procedure

### Step 1: get the recipes the tool can write itself

```
gamedata-utils propose <dir> <file>
```

It prints recipe text. For every value that has no recipe yet (and for a member offset whose recipe reads it in one
function, when it can prove a second), you get one of these:

| Output | What you do |
|---|---|
| A table, starting with `["<name>"]` or `[["<name>"]]` | Copy it into `<name>.recipes.toml` exactly as printed, with the comment line above it (and its `games` line, if it has one). If the file does not exist, create it. Tables of one name in double brackets belong together; copy them all. |
| `# <name>, <platforms>: no recipe. <why>` naming `linux` or `linux64` | Put it on your list for step 2. A name shown as `MemPatches/<name>`, `Addresses/<name>` or `Keys/<name>` is that section's entry `<name>`: the recipe's table is `["<name>"]`, without the prefix. |
| `# <name>, <platforms>: no recipe. <why>` naming only `windows` or `windows64` | A Windows value. Not your work: leave it. |
| `# ...: its name has a recipe already. Add this as another table of it` (or `Add these as more tables of it`), followed by one or more `[["<name>"]]` tables | Turn every table of that name into `[["<name>"]]` and add the printed tables after them, each with its comment line. |
| `# No binaries for windows and windows64 in <dir>: ...` | Your folder has only the Linux binaries. That is fine. |

The tool proposes vtable indices and member offsets that a plain getter or setter named after the member shows, and
only when the recipe computes the number the file has: its tables are proven. When a getter and a setter both show
the member, it prints a table for each: copy both. Then run:

```
gamedata-check <dir> <file>
```

Every line of the tables you copied must say `ok`. The values of your list are your work for step 2.

What the list can hold, and what is never on it: [gamedata-format.md](reference/gamedata-format.md). Not on it are
`"Signatures"` (a Linux signature is a name, not a number), keys that hold text or one value for every platform, an
`"Addresses"` section with a `"signature"` but no `"read"` or `"offset"`, and sections of other games.

When you write a recipe yourself in a file that has a `"tf"` section **and** other sections next to it
(`"#default"`, other games): the TF2 values are the ones in `"tf"`, so give your recipe `games = ["tf"]` as the
tables of the tool have it, or put `games = ["tf"]` at the very top of the recipe file, before the first table
([recipes.md](reference/recipes.md)). A file with only a `"tf"` section needs no `games` line.

### Step 2: write a recipe per value

Take them one at a time. Which page to follow depends on the value:

| The value | It is | Follow |
|---|---|---|
| `"Offsets"`, named after a function (`CBaseServer::Shutdown`, `GiveNamedItem`) | a vtable offset | [vtable-offsets.md](reference/vtable-offsets.md) |
| `"Offsets"` or `"Keys"`, named after a member (`CBaseClient::m_NetChannel`) or saying where something is in an object | a member offset | [member-offsets.md](reference/member-offsets.md) |
| `"MemPatches"` | a patch | [mempatches-and-addresses.md](reference/mempatches-and-addresses.md) |
| `"Addresses"` | an address | [mempatches-and-addresses.md](reference/mempatches-and-addresses.md) |
| `"Offsets"`, the distance from an object to a part of it (`IServer_from_CHLTVServer`, a base class) | a member offset | [member-offsets.md](reference/member-offsets.md), "Distances to a base class part" |
| the size of an array element (`CFrameSnapshotEntry::size`) | a size | [member-offsets.md](reference/member-offsets.md), "The size of an array element" |
| anything else (the plugin's own constant like `"ServerBits"`, a number the comments call the plugin's own) | unknown | Write no recipe. Put it in the report. |
| a value the file does not have, which the user asked for (a `linux64` value, a new entry) | a new value | [new-values.md](reference/new-values.md) |

**Two recipes where you can.** Every value except a vtable offset gets a second recipe when a second function shows
it; for a patch or an address, a second landmark in the same function. The page of the value's kind says where to
look. When there is none, one recipe is fine. A vtable offset gets one recipe: the tool counts the slots of the
method's own symbol, and a second recipe would count the same slots again. A value that the tool's table already
covers gets your second recipe too, when you find one.

Read only the pages you need:

- every kind: [recipes.md](reference/recipes.md), the shapes of recipes and how to write a pattern;
- member offsets, patches and addresses: [reading-assembly.md](reference/reading-assembly.md), the cheat sheet for
  listings, once before the first of them;
- the page of the value's kind from the table above.

### Step 3: check the recipe

After each recipe, run:

```
gamedata-check <dir> <file>
```

**Without `--write`.** Look at the lines of your value:

| Status | Meaning | What you do |
|---|---|---|
| `ok` | The recipe computes the file's number: it is proven. | Next value. |
| `differs` | The recipe computes another number: `<file's> -> <computed>`. | Step 4. Never `--write` it. |
| `failed` | The recipe cannot compute a number. The detail says why (the pattern matches 0 or 2 times, `no symbol ...`). | Fix the recipe ("Things that go wrong" below). |

A recipe applies to `linux` and `linux64` alike. When one platform is `ok` and the other is not, the 64-bit code has
another shape: give that platform its own pattern in a platform table ([recipes.md](reference/recipes.md)). When the
file has no `linux64` value, the recipe only gets a `linux` line; that is fine.

### Step 4: when the recipe computes another number

Most often the recipe found the wrong instruction or the wrong function. Go back to the page of step 2 and check
each point again: is the function the right one, does the instruction do the job, does the listing hold the file's
number somewhere else.

Sometimes the file's number is out of date: it is from an older build, and the plugin's author has not updated it.
You may say so only with proof:

- If you have older builds (a folder with one server folder per build), run `gamedata-check <older-build> <file>` on
  them. If the recipe gives the file's number on an older build, the recipe is proven and the file is out of date.
- Without older builds, you have no proof. Do not keep the recipe as "probably right".

Either way, do not write the number. Keep a proven recipe in the file, and report the value with both numbers
(step 7); the user decides whether to update it. Remove a recipe you could not prove, and report the value.

### Step 5: make the recipes survive updates

A recipe that says `ok` today is only useful if it still finds its instruction after the next game update. Compilers
pick other registers and shuffle instructions from build to build. Go through every pattern you wrote:

1. **Every register is `\w+`**, except a register the calling convention fixes: the return value right before `ret`
   (`[er]ax`, `al`), the arguments on 64-bit (`rdi`, `rsi`, `edx`, ...), and `ebp` in `(?!ebp)` and `[ebp+0xc]`.
   `mov \[edi\+(0x[0-9a-f]+)\], eax` becomes `mov \[\w+\+(0x[0-9a-f]+)\], \w+`. When unsure, write `\w+`: it
   never makes a pattern miss.
2. **It has a landmark** within a few instructions: a named call, `ret`, a named global (64-bit), an unusual number.
   A pattern of plain instructions alone (`mov`, `test`, `cmp` with registers) breaks first. If the function has a
   named call near the instruction, anchor on it. A small function without any named call is its own landmark: there
   the shape around the instruction (the `test` and the kind of jump after it, the `ret`) is what you have; keep it to
   the instructions that belong to the job.
3. **No neighbour that is only there by chance.** `mov rdi, rax` between two instructions you need is the
   compiler's choice of the day: skip it with `(?:.*\n){0,3}?` instead of naming it.

After loosening, run `gamedata-check <dir> <file>` again: every value must still be `ok`. If a loosened pattern now
matches twice, add a landmark rather than going back to fixed registers.

If you have older builds (one server folder per build), run each of them, or from the mm-gamedata-recipes repository
`scripts/check-builds.sh <builds-dir> <file>` (it prints only the lines that are not `ok` or `skipped`, and exits 1 when
a recipe failed on some build for another reason than the `"verify"` bytes; set `GAMEDATA_CHECK` to the tool's path when
it is not on the PATH). On an older build, `differs` is expected (the number was another then; the update changed it).
So is `no symbol _ZN...` when that build has the function under another mangled name (`symbols` finds it with other
parameters): mention it in the report; a recipe names the function of the current build. To be sure the pattern found
the same instruction there, print the function from that build and check that the matched instruction does the same job;
neighbouring members that all moved by the same amount are a sign of a layout change. `failed ... the verify bytes are
not there` is expected there too: the recipe found its place, and the file's bytes are those of the current build (a
jump's distance byte differs). Any other `failed` line means the pattern is too strict for that build: loosen it until
it computes there too, without making it match twice on the current build.

### Step 6: the gate

```
gamedata-check <dir> <file>
```

One line per value that has a recipe: `<status> <platform> <game> <name>: <detail>`.

| Status | Meaning | What you do |
|---|---|---|
| `ok` | The file's value is what its recipe computes. | Nothing. |
| `skipped` | A binary is missing. | Get it; a skipped value is not checked. |
| `differs` | The recipe computes another value. | A recipe you wrote: step 4. A recipe that was there before: see "After a game update". |
| `failed` | The recipe cannot compute the value. | Fix the recipe. Never leave a `failed` line of yours. |

Every value of your list has a recipe that says `ok`, or is on your report list with the reason. A missing recipe is
fine. A recipe that "fits" by accident is not: the next update turns it into a wrong number on someone's server.

Count the lines: a value the file has for `linux` and `linux64` needs a line for each. A recipe with a platform
table only for `linux64 = { ... }` covers only `linux64`; give the other platform a table too (`linux = {}` when it
needs nothing of its own).

You are done when every line of a Linux value is `ok`, or `differs` with the proof of step 4 in your report. Lines
for `windows` and `windows64` come from Windows tables of the recipe file, which are not yours: leave them, and
mention any that is not `ok`.

### Step 7: report

Tell the user, in this order:

1. How many Linux values the recipes prove (`ok`), per platform.
2. What you could not write a recipe for, and why (how far you got).
3. Values whose recipe computes another number than the file, with both numbers and the proof (step 4).
4. Values other than vtable offsets that have one recipe, because no second function (or landmark) shows them.

## After a game update

A file whose recipes were all `ok` on the last build is repaired with the tool, not by hand:

```
gamedata-check <dir> <file>
```

- `differs` on a recipe that was there before: the update moved the number, and the recipe, proven on the last
  build, computes the new one. Run `gamedata-check --write <dir> <file>`. That is what recipes are for.
- `failed`: the update changed the code so that the recipe no longer finds its instruction. Print the listing again
  and fix the pattern so it finds **the same** instruction by the same landmarks (the page of step 2 says how). The
  fixed recipe must give the file's number on the previous build, if you have it. Then `--write`. If you cannot tell
  which instruction it is now, leave the recipe failing and report it: the failure tells the plugin's author that
  this value needs them.
- `no symbol _ZN...`: the function of the recipe was renamed or removed. See "Things that go wrong".

## Things that go wrong

| You see | It means | Do |
|---|---|---|
| `cannot read ...recipes.toml` | The recipe file has the wrong name. | Name it like the gamedata file, with `.txt` replaced by `.recipes.toml` (`stvcameras.games.txt`: `stvcameras.games.recipes.toml`). |
| `... is missing` or `skipped ... no <library> binary for <platform>` | The server folder lacks that binary. | Get the binaries (see above). |
| `no symbol _ZN...` | The function is not in this build: renamed or removed. | Search it: `gamedata-utils symbols <dir> <library> linux '<part of the name>'`. A member offset recipe may read another function that shows the member. A patch or an address must read its signature's function: if the signature's symbol is gone, report it; never edit a signature (a new name often means new parameters, which the plugin must handle). |
| `has a recipe but no offset in <file>` | No value of that name in the sections the recipe applies to: a typo in the name, or a `games` line that leaves the value's section out. | Copy the name from the file. Check the `games` line. |
| `pattern ... matched 0 times` / `N times` | The pattern does not fit the listing. | Print the listing with `gamedata-check --disassemble` and adjust the pattern ([recipes.md](reference/recipes.md)). |
| `... is not in the primary vtable _ZTV...` | The method is not in that class's first vtable, or `method` names another function than the slot holds. | [vtable-offsets.md](reference/vtable-offsets.md). |
| `fills slots ... (functions folded into one)` | Several empty functions were merged into one; the index is ambiguous in this class. | Use the vtable of a class that overrides the method ([vtable-offsets.md](reference/vtable-offsets.md)). |
| `the patch's signature is no @symbol on linux` | The signature is a byte pattern, so the tool cannot tell its function. | No recipe is possible. Remove it and report the value. |
| `a recipe reads X, the patch's signature is Y` | A patch or address recipe must read the function its signature names. | Set `function` to the signature's symbol (without the `@`). |
| `the verify bytes are not there` | The place the recipe found does not hold the patch's `"verify"` bytes. | A new recipe found the wrong instruction: fix the pattern. Never change `"verify"`. |
| `match limit exceeded` | The pattern backtracks too much. | Bound every repetition: `(?:.*\n){0,6}?`, never `(?:.*\n)*`. |
| `line N: ...` from a recipe file | A TOML error. A table in braces (`linux = { ... }`) must be on one line. | Put it on one line, or write it as `["<name>".linux]` with its keys below. |
| Lines for `#default` or another game you did not mean | The recipe applies to every game section of the file. | Add `games = ["tf"]` at the top of the recipe file (step 1). |
| The tool's numbers differ from numbers in comments of the file | Comments are from older builds. | Trust the file's values and the tool. Do not edit comments. |

## Command summary

```
gamedata-check [--write]     <dir> <file>
gamedata-check --disassemble <dir> <library> <linux|linux64> <symbol>
gamedata-utils propose       <dir> <file>
gamedata-utils disassemble   <dir> <library> <linux|linux64> <symbol> [<first-offset> [<last-offset>]]
gamedata-utils symbols       <dir> <library> <linux|linux64> <regex>
gamedata-utils xrefs         <dir> <library> <linux|linux64> <symbol>
gamedata-utils strings       <dir> <library> <linux|linux64> <regex>
```

- `<library>` is `engine` or `server`: `engine` for `engine_srv.so`, `server` for `server_srv.so`. A signature entry
  names it in its `"library"` key (`server` when it has none).
- `<symbol>` is the mangled name (`_ZN9CTFPlayer5SpawnEv`), without the `@` a signature puts before it.
- `gamedata-check --disassemble` prints exactly the text a pattern sees. `gamedata-utils disassemble` prints the
  same instructions with their offsets, bytes and a note (the text of a string, the name behind an address); use it
  to read, and the other to write patterns.
- Put regexes and patterns in single quotes so the shell leaves the backslashes alone.
- Listings can be thousands of lines. Give `gamedata-utils disassemble` a range of offsets (hex, as in the
  `+offset` column), or pipe it through `grep -n -C 8 '<landmark>'`.
