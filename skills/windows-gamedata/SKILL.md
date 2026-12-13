---
name: windows-gamedata
description: Create or repair the Windows side of a SourceMod gamedata file for Team Fortress 2 - "windows" and "windows64" byte signatures, vtable offsets, member offsets, SourceScramble MemPatches and Addresses - by writing recipes that compute them from the server binaries, with gamedata-check and gamedata-utils. Use whenever a gamedata file (.txt under gamedata/) lacks Windows values, its Windows signatures broke after a TF2 update, or someone asks to "add Windows support", "make a signature", "find the Windows offset" or "port gamedata to Windows".
---

# Windows gamedata for Team Fortress 2

A gamedata file tells SourceMod where things are in the server binaries. On Linux the binaries name their functions,
so the file says `"linux" "@_ZN9CTFPlayer14GetLoadoutItemEiib"`. Windows binaries have no names: the file needs a byte
signature (`"windows" "\x55\x8B\xEC..."`) and its own numbers.

You do not write those values. You write **recipes**: short descriptions of how a value is found, in
`<name>.recipes.toml` next to `<name>.txt` (the gamedata file's name with `.txt` replaced: `sourcetvmanager.games.txt`
gets `sourcetvmanager.games.recipes.toml`). The tool `gamedata-check` computes the values from the recipes and writes
them into the file, now and after every game update. The tool `gamedata-utils` is your workbench: it shows you the
Windows code and proposes the recipes it can work out by itself.

You do not need to know assembly well. You need to follow the steps and never guess.

## The three rules

1. **Every Windows value is written by `gamedata-check --write` from a recipe.** Never type a signature or a number
   into the gamedata file, and never invent, estimate or "adjust" one. If you cannot write a recipe for a value, the
   value stays out of the file and goes into your report. The one exception: the `"verify"` and `"patch"` bytes of a
   memory patch, which you copy from the tool's listing.
2. **The Linux side is the truth.** Never change `linux` or `linux64` values, names or comments in the gamedata
   file, nor the Linux parts of recipes that exist.
3. **You are done when `gamedata-check` says so** (step 5), not before.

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
  use `build/gamedata-check` and `build/gamedata-utils`.
- A server folder with the Linux **and** Windows binaries of the **same build**. From the mm-gamedata-recipes
  repository, `scripts/fetch-binaries.sh <server-dir>` downloads all eight (no Steam login needed). The layout:

  | Platform key | engine | server |
  |---|---|---|
  | `linux` | `bin/engine_srv.so` | `tf/bin/server_srv.so` |
  | `linux64` | `bin/linux64/engine_srv.so` | `tf/bin/linux64/server_srv.so` |
  | `windows` | `bin/engine.dll` | `tf/bin/server.dll` |
  | `windows64` | `bin/x64/engine.dll` | `tf/bin/x64/server.dll` |

  `windows` values are worked out against `linux`, `windows64` against `linux64`. In a file without `linux64` values,
  the `linux` symbols and indices are the reference for `windows64` as well.

In the commands below, `<dir>` is the server folder and `<file>` the gamedata file.

## The procedure

### Step 1: get the recipes the tool can write itself

```
gamedata-utils propose <dir> <file>
```

It prints recipe text. For every value that has no recipe yet, Linux and Windows, you get one of these:

| Output | What you do |
|---|---|
| A table, starting with `["<name>"]` or `[["<name>"]]` | Copy it into `<name>.recipes.toml` exactly as printed, with the comment line above it. If the file does not exist, create it. Tables of one name in double brackets belong together; copy them all. |
| `# <name>, <platforms>: no recipe. <why>` naming `windows` or `windows64` | Put it on your list for step 3. The text after "no recipe." says what stands in the way. |
| `# <name>, <platforms>: no recipe. <why>` naming only `linux` or `linux64` | A Linux value without a recipe. Not your work: leave it (the linux-gamedata skill handles it). |
| `# ...: its name has a recipe already. Add this as another table of it` (or `Add these as more tables of it`), followed by one or more `[["<name>"]]` tables | The name has a recipe already. Turn every table of that name into `[["<name>"]]` and add the printed tables after them, each with its comment line. |
| `# No binaries for windows and windows64 in <dir>: ...` | The folder lacks the Windows binaries. Fetch them (see above) and run it again. |

The tables may compute Linux values too (a vtable index, a getter); they are proven against the file's Linux values,
so copy them as they are. The last line counts both kinds.

### Step 2: let the checker write the values

```
gamedata-check --write <dir> <file>
```

It computes every recipe and writes the values into the gamedata file: `written` for each value it added or
corrected. You do not copy values by hand. See [gamedata-format.md](reference/gamedata-format.md) for what the
sections look like with Windows keys.

### Step 3: the values without a recipe

Take them one at a time. Which page to follow depends on the section of the entry:

| The comment names | It is | Follow |
|---|---|---|
| `Signatures/...` | a function to find | [signatures.md](reference/signatures.md) |
| a plain name whose value is the index of a virtual function | a vtable offset | [vtable-offsets.md](reference/vtable-offsets.md) |
| a plain name whose value is where a member is in an object (`m_...`) | a member offset | [member-offsets.md](reference/member-offsets.md) |
| `MemPatches/...` | a patch | [mempatches-and-addresses.md](reference/mempatches-and-addresses.md) |
| `Addresses/...` | an address | [mempatches-and-addresses.md](reference/mempatches-and-addresses.md) |

**Two recipes where you can.** A member offset gets a second recipe when a second Linux function that uses the
member has a Windows counterpart you can read the number in; a patch or an address, when the place has a second
landmark in the same function. The page of the entry's kind says how. When there is none, one recipe is fine. A
signature and a vtable offset get one: a name has one signature per platform (a second is an error), and a vtable
index is counted from the method's own slot, which a second recipe would count again.

All of them need you to read a little disassembly. [reading-assembly.md](reference/reading-assembly.md) is the cheat
sheet; read it once before your first manual entry. Each page ends in a recipe; [recipes.md](reference/recipes.md)
has the shapes and how to write a pattern.

After each recipe, run step 2 again. `written` or `ok` means the recipe computes the value. `failed` names the
recipe's problem (the pattern matches 0 or 2 times, the function is not found): fix the recipe, not the value.

If a page's procedure ends without a recipe, stop working on that entry, leave its Windows value out and put it in
the report with what you found. A missing value is fine. A wrong value crashes servers.

### Step 4: ask again what has no recipe

```
gamedata-utils propose <dir> <file>
```

Only the entries you decided to report should be left as `no recipe` comments for `windows` and `windows64`.

### Step 5: the gate

```
gamedata-check <dir> <file>
```

One line per value that has a recipe, Linux and Windows: `<status> <platform> <game> <name>: <detail>`.

| Status | Meaning | What you do |
|---|---|---|
| `ok` | The file's value is what its recipe computes. | Nothing. |
| `skipped` | A binary is missing. | Fetch it; a skipped value is not checked. |
| `differs` | The recipe computes another value: `<old> -> <new>`. | Run `gamedata-check --write`. |
| `missing` | The recipe computes a value the file does not have. | Run `gamedata-check --write`. |
| `failed` | The recipe cannot compute the value, or what it computes does not fit (a patch without a Windows section, `verify` bytes that are not there). | Fix the recipe or the patch section. Never leave a `failed` line. |

You are done when every line is `ok`. A `differs` on a **Linux** value means the file's Linux value is out of date:
do not write it away; report it.

### Step 6: test against older builds, if you have them

A recipe that computes on older game builds will survive the next update. If a folder with older builds exists
(one server folder per build), run `scripts/check-builds.sh <builds-dir> <file>` from the mm-gamedata-recipes
repository. On an older build, `differs` and `missing` are expected. A `failed` line (other than "the verify bytes
are not there") means the recipe's pattern is too strict for that build: loosen it (any register, optional
instructions) without making it match twice on the current build.

### Step 7: report

Tell the user, in this order:

1. How many Windows values the recipes compute and `gamedata-check` reports `ok`, per platform.
2. What you could not write a recipe for, and why (the `no recipe` comment and how far you got).
3. Member offsets, patches and addresses that have one Windows recipe, because no second function (or landmark)
   shows them.
4. Anything about the Linux side you noticed (a Linux value that `differs`).

## Things that go wrong

| You see | It means | Do |
|---|---|---|
| `... is missing` or `skipped ... no <library> binary for <platform>` | The server folder lacks that binary. | Fetch the binaries (see above). Linux and Windows must be the same build. |
| `no symbol "..."` | The Linux symbol is not in this build: the function was renamed or removed. | Search for it: `gamedata-utils symbols <dir> <library> linux '<part of the name>'`. If it is gone, report the entry. |
| `only weak evidence for the Windows counterpart of ...` | The tool has candidates but no proof. | [signatures.md](reference/signatures.md), "When the result is weak". |
| `nothing points to a Windows counterpart of ...` | No evidence. The function may be inlined on Windows (it then does not exist as a function). | [signatures.md](reference/signatures.md), "When find finds nothing". |
| `... is in the binary N times: it has no unique signature` | The function is byte for byte like others. No signature can single it out. | [signatures.md](reference/signatures.md), "When there is no unique signature". |
| `line N: ...` from a recipe file | A TOML error. A table in braces (`windows = { ... }`) must be on one line. | Put it on one line, or write it as `["<name>".windows]` with its keys below. |
| Only `"#default"` and other games' sections | The tools read the `"tf"` and `"*"` sections and the `"#default"` sections that are for TF2; everything else is ignored. | Nothing. |
| The tool's numbers differ from numbers in comments of the file | Comments are from older builds. | Trust the tool. Do not edit comments. |

## Command summary

```
gamedata-check [--write]     <dir> <file>
gamedata-utils propose       <dir> <file>
gamedata-utils find          <dir> <library> <windows|windows64> <linux-symbol>
gamedata-utils vtable        <dir> <library> <windows|windows64> <class> [<regex>]
gamedata-utils disassemble   <dir> <library> <platform> <function> [<first-offset> [<last-offset>]]
gamedata-utils signature     <dir> <library> <windows|windows64> <address>
gamedata-utils scan          <dir> <library> <windows|windows64> <signature>
gamedata-utils symbols       <dir> <library> <linux|linux64> <regex>
gamedata-utils strings       <dir> <library> <platform> <regex>
gamedata-utils xrefs         <dir> <library> <platform> <function or variable>
```

- `<library>` is `engine` or `server`: the `"library"` key of the signature entry (`server` when it has none).
- `<platform>` is `linux`, `linux64`, `windows` or `windows64`.
- `<function>`: on Linux the mangled symbol without the `@` (`_ZN9CTFPlayer5SpawnEv`). On Windows an address as the
  tool prints it (`sub_104f5200`) or a signature in single quotes (`'\x55\x8B\xEC...'`).
- Put signatures and regexes in single quotes so the shell leaves the backslashes alone.
- Listings can be thousands of lines. Give `disassemble` a range of offsets (hex, as in the `+offset` column), or
  pipe it through `grep -n -C 8 '<landmark>'`.
