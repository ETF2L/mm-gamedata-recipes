# Troubleshooting

This page lists the messages of `gamedata-check`, the plugin and the GitHub Action, what causes them and what to do.
Search it for the text of your message. Parts in angle brackets, like `<name>`, stand for the names and numbers in
your message.

**On this page**

- [After a game update](#after-a-game-update)
- [Errors in a recipe file](#errors-in-a-recipe-file)
- [Errors on the command line](#errors-on-the-command-line)
- [Errors in a gamedata file](#errors-in-a-gamedata-file)
- [Failed values: patterns](#failed-values-patterns)
- [Failed values: vtables](#failed-values-vtables)
- [Failed values: symbols and binaries](#failed-values-symbols-and-binaries)
- [Failed values: memory patches and addresses](#failed-values-memory-patches-and-addresses)
- [Other report lines](#other-report-lines)
- [GitHub Action](#github-action)
- [Windows values](#windows-values)
- [gamedata-utils](#gamedata-utils)

## After a game update

When recipes that used to work start failing after an update, the compiler has usually changed the code they read.

1. Print the function's listing with
   [`gamedata-check --disassemble`](gamedata-check.md#printing-a-functions-disassembly) and compare it with what the
   pattern expects.
2. If the function is gone or renamed, find the new name with `nm` on the binary.
3. Adjust the pattern, check it against the new build and, if you have them, against older builds.
4. Commit the recipe change. In a repository with the GitHub Action, the next run picks it up.

A value that `failed` is never changed: the gamedata file keeps its old value until the recipe works again.

## Errors in a recipe file

These stop `gamedata-check` with exit code 2 before any value is computed. The message starts with the path of the
recipe file and usually names the recipe, for example:

```
gamedata-check: gamedata/mystats.games.recipes.toml: recipe "CBaseClient::m_NetChannel": unknown key "patern"
```

| Message | Cause and fix |
|---|---|
| `line <n>: <description>` | The file is not valid TOML. Common causes: a pattern in double quotes, where `\` starts an escape (use single quotes), or a table name with `::` that is not quoted (`["A::b"]`, not `[A::b]`) |
| `unknown key "<key>"` | A misspelled key. Valid keys are listed in [Keys](recipes.md#keys) |
| `"library" is missing` | Every recipe needs `library`, at the top or in each platform table |
| `unknown library "<name>" (known: engine, server)` | `library` must be `"engine"` or `"server"` |
| `give either "vtable" and "method" or "function" and "pattern"` | The recipe has keys of both kinds, or of neither. With platform tables, remember that their keys add to the top-level ones |
| `a vtable recipe needs "vtable" and "method"` | One of the two is missing; `part` alone makes a vtable recipe |
| `a member recipe needs "function" and "pattern"` | One of the two is missing. `nth`, `add` and `value` alone make a member recipe |
| `"pattern" is not a valid regex: <why> at offset <n>` | PCRE2 cannot compile the pattern. The offset counts bytes from the pattern's start |
| `"pattern" needs a capture group around the value` | Put parentheses around the number: `(0x[0-9a-f]+)` |
| `"value" must be "number", "position" or "operand"` | Misspelled `value` |
| `"nth" must be a whole number from 1 to <max>` | `nth` counts from 1 |
| `"add" must be a whole number` | `add` must be a whole number, not a string or a number with a fractional part |
| `"vtable" must be a plain class name or a _ZTV symbol, not "<name>"` | For a class in a namespace or a template, give the vtable's mangled `_ZTV` symbol |
| `"part" must be a plain class name or a _ZTI symbol, not "<name>"` | For a base in a namespace or a template, give its mangled `_ZTI` symbol |
| `"<key>" must be a non-empty string` | A string key is empty or not a string |
| `"linux" must be a table` / `"linux64" must be a table` | Write `linux = { ... }` or a `["CBaseClient::m_NetChannel".linux]` subtable |
| `must be a table` (as `recipe "<name>" #<n>: must be a table`) | An element of a `[[...]]` array is not a table |
| `must be a table or an array of tables` | A top-level key that is not a recipe table. Only `games` may stand at the top level |
| `"games" must be a non-empty array of game section names` | Write `games = ["tf"]` |
| `"games" must hold non-empty strings, the names of game sections` | An entry of `games` is empty or not a string |
| `"games" applies to the whole recipe, not to one platform` | Move `games` out of the `linux` or `linux64` table |
| `a second signature for "<platform>": a name has one signature per platform` | Two tables of a [recipe with several readings](recipes.md#several-recipes-for-one-value) compute the Windows signature of its name. Keep one; the others must have a `pattern` or a `vtable` |
| `"games" differs from that of an earlier table of the recipe` | All tables of a [recipe with several readings](recipes.md#several-recipes-for-one-value) that give `games` must give the same list |
| `cannot read <path>: No such file or directory` | The recipe file `<name>.recipes.toml` is not next to `<name>.txt` |

## Errors on the command line

| Message | Cause and fix |
|---|---|
| `usage: gamedata-check [--write] <server-dir> <path/name.txt> ...` | Wrong arguments. Options go first: `--write` and `--disassemble` must be the first argument |
| `gamedata-check: <path> is missing` | `--disassemble` needs the binary of that library and platform, which is not in the server folder |
| `gamedata-check: unknown platform "<x>" (known: linux, linux64)` | Misspelled platform for `--disassemble` |
| `gamedata-check: unknown library "<x>" (known: engine, server)` | Misspelled library for `--disassemble` |

## Errors in a gamedata file

These also stop `gamedata-check` with exit code 2. The message names the file and the line.

| Message | Cause and fix |
|---|---|
| `line <n>: unterminated string` | A quoted string is still open at the end of the file. A quote left open at the end of a line is accepted, as SourceMod does, and the string ends there |
| `line <n>: '}' without an open section` | One `}` too many |
| `line <n>: '{' without a section name` | A `{` that does not follow a name |
| `line <n>: key "<key>" without a value or section` | A key at the end of a section or file, with nothing after it |
| `line <n>: section "<name>" is not closed` | A `{` without its `}`; the line is that of the section's name |
| `<path> does not end in .txt` | `gamedata-check` was given a file whose name does not end in `.txt` |

The file is read the way SourceMod reads it: `//`, `;` and `/* */` are comments, and a UTF-8 byte order mark at the
start is skipped.

## Failed values: patterns

These appear as `failed` lines in the report. Only the value concerned fails.

| Message | Cause and fix |
|---|---|
| `pattern <p> matches 0 time(s) in <function>, once without "nth"` | The pattern finds nothing. Print the listing and compare. After an update, the code has probably changed |
| `pattern <p> matches <n> time(s) in <function>, once without "nth"` | The pattern is ambiguous. Make it more precise, or add `nth` if several matches are expected |
| `pattern <p> matches <n> time(s) in <function>, match <k> was asked for` | `nth` is larger than the number of matches |
| `pattern <p> fails in <function>: match limit exceeded` | The pattern backtracks too much. Replace unbounded repetitions like `(?:.*\n)*` with bounded, lazy ones like `(?:.*\n){0,6}?`. Similar messages mention the depth or heap limit |
| `pattern <p> captured "<text>", not a whole number` | The capture group caught something that is not a number. Capture only the number: `(0x[0-9a-f]+)` |
| `pattern <p> matched without its capture group, which marks the instruction` | With `value = "position"` or `"operand"`, the capture group must take part in the match. Make it non-optional |

## Failed values: vtables

| Message | Cause and fix |
|---|---|
| `<method> is not in the primary vtable <_ZTV...>` | The class neither declares nor inherits that method in its primary vtable, or the class overrides it and `method` names the base class's version. Use the overriding function's name, or another class |
| `<method> is not in the primary vtable <_ZTV...>; it is at index <n> of the vtable of the <Base> part: add part = "<Base>"` | The method is only in the vtable of a second base's part, as a function the class inherits from that base without overriding it. If the file's value is that index, add the [`part`](recipes.md#the-vtable-of-a-second-base-part) the message names |
| `<method> is not in the primary vtable <_ZTV...>; it is at index <n> of the vtable of the part at +<offset>, which no base names` | The method is only in the vtable of a part that no base names alone (a base the class holds twice). No recipe can count there |
| `<method> is not in the vtable of the <Base> part of <_ZTV...>` | That part's vtable has no slot of the method. Check that the method belongs to that base, or drop `part` |
| `<Base> is no base class of <Class>` | `part` names a class that `<Class>` does not inherit from, directly or through others. Check the name with `gamedata-utils vtable`, which names the part of each vtable |
| `<Base> is a virtual base of <Class>: its part has no fixed place, so no recipe can count in its vtable` | Virtual inheritance places the part differently in each class; no recipe can compute its index |
| `<Class> holds <Base> more than once (at +<a>, +<b>), so it names no single part` | Two bases of the class each inherit `<Base>`. Name the base in between, which starts the part you want |
| `the binary has no typeinfo <_ZTI...>, which names the bases of <Class>` | Without the class's typeinfo the tool cannot find its parts. Use a subclass that has one |
| `<_ZTV...> has no vtable for its part at +<n>` | The class has no vtable at the place where the base starts. The base declares no virtual function of its own: use the base whose part has the method |
| `<method> fills slots <a>, <b> of the primary vtable <_ZTV...> (functions folded into one); use the vtable of a class that overrides it` (with `part`: `of the vtable of the <Base> part of <_ZTV...>`) | The linker merged identical functions, so the name appears in several slots. Pick a class whose vtable has its own version of the method |
| `<_ZTV...> has no typeinfo pointer, so its slots cannot be told apart` | The vtable symbol is not a regular vtable. Check the class name |
| `no symbol <_ZTV...>` | The class has no vtable in this binary, or the name is wrong. Abstract classes sometimes have none: use a concrete subclass |

## Failed values: symbols and binaries

| Message | Cause and fix |
|---|---|
| `no symbol <name>` | The function is not in the binary's symbol table. Check `library` and the mangled name with `nm`. After an update, the function may have been renamed, inlined or removed |
| `symbol <name> is defined at several addresses` | Several local functions share the name. Pick another function |
| `<name> is not a function with a size` | The symbol is data or has no recorded size, so it cannot be disassembled |
| `cannot decode <function> at offset <n>` / `cannot format <function> at offset <n>` | The function contains bytes the disassembler cannot handle. This is rare; pick another function |
| `no file contents at address <n>` | The symbol points to memory without contents in the file. Pick another function |
| `<path> is not a file` / `cannot read <path>` / `cannot inspect <path>: <reason>` | The binary exists but cannot be read |
| `<path> is neither an ELF nor a PE file` | The file at the binary's path is no server binary. Download it again |
| `<path> is a Windows binary, not one for <platform>` / `<path> is a Linux binary, not one for <platform>` | A Linux path holds a DLL, or a Windows path an ELF file. Check the layout of the server folder |
| `<path>: not an ELF file` / `<path>: not a little-endian x86 or x86-64 ELF file` | The file at the binary's path is not a Linux x86 shared object |
| `<path>: truncated ELF file: ...` | The binary is incomplete, for example from an interrupted download. Download it again |

## Failed values: memory patches and addresses

See [Memory patches and addresses](mempatches-and-addresses.md) for background.

| Message | Cause and fix |
|---|---|
| `a patch's recipes must have value = "position"` | Add `value = "position"` to the patch's recipe |
| `an address's recipes must have value = "operand" or "position"` | Add `value = "operand"` (or `"position"`) to the address's recipe |
| `the patch's signature is no @symbol on <platform>, so its function is unknown` (or `the address's ...`) | The signature for that platform is a byte pattern or is missing. Recipes need an `@symbol` signature |
| `a recipe reads <function>, the patch's signature is <symbol>` (or `the address's ...`) | `function` must be exactly the symbol of the signature, without the `@` |
| `the patch's recipes read engine and server, its signature is in one of them` (or `the address's ...`) | All recipes of one entry must use the same `library` |
| `at <position>: the verify bytes are not there (byte <n> differs)` | The bytes at the computed position are not the `"verify"` bytes. Either the recipe found the wrong instruction, or the code changed and the patch itself needs updating by hand |
| `at <position>: the patch ends inside an instruction` | The `"patch"` bytes would cut an instruction in half. The recipe probably found the wrong instruction |
| `pattern <p> captured <x> in "<instruction>", which holds it <n> time(s) as displacement or immediate, once for "operand"` | With `value = "operand"`, the captured number must appear exactly once in the instruction. If it appears twice, or 0 times because it is a sign-extended immediate such as `0xfffffff8` (encoded as -8), use `value = "position"` with `add` instead |

## Other report lines

| Line | Meaning |
|---|---|
| `skipped ... no engine binary for linux64` | The binary is not in the server folder. Add it, or ignore the line: skipped values do not change the exit code |
| `failed - - <name>: has a recipe but no offset in <file>` | The recipe's name does not match any value of the gamedata file in the game sections it applies to. Check the spelling and the recipe's `games` |
| `failed - - <name>: has a recipe but no signature in <file>` | The recipe has a [signature table](windows-recipes.md#signature-recipes), but the gamedata file has no `"Signatures"` entry of its name in the game sections it applies to. Add the entry with its `"library"` and Linux values; `--write` then adds the Windows ones |
| `failed ... "<text>" is not a whole number` | The value in the gamedata file is not a number |
| `failed ... <old> -> <new>, not written: <reason>` | `--write` could not write the file. It is unchanged |
| `differs ... Keys/<name>: <old> -> <new> (a key of every platform, never written)` | A key without platform sections differs from the binaries. It holds the Windows value too, so change it by hand, or give it platform sections |
| `failed ... the recipes disagree: #1: <a>; #2: <b>` | A value with several recipes got different results. At least one recipe found the wrong instruction. For a patch or an address on Windows, the readings also disagree when they find places in different functions, and each reading then names its function: `#1: <a> into the function at <address>` |

A recipe without [Windows tables](windows-recipes.md) for a value that has only `windows` entries in the gamedata
file produces no line at all.

## GitHub Action

These appear as errors in the job log.

| Message | Cause and fix |
|---|---|
| `The action runs on x86_64 Linux runners only, not on <os> <arch>` | Use `runs-on: ubuntu-latest` or another x86_64 Linux runner |
| `The runner lacks <tool>, which the action needs` | Install `gh`, `curl`, `unzip`, `tar` and `git` on the self-hosted runner |
| `mode must be update or check, not "<mode>"` | Misspelled `mode` input |
| `cannot look up the repository <repo>` | The action's repository could not be read through the GitHub API with `token`. Check that the token can read public repositories |
| `no release tag vX.Y.Z of <repo> is at commit <sha> (<ref>): use the action at a release, @v1, @v1.2.3 or that release's commit` | The action is used at a branch or an unreleased commit. Use `@v1` |
| `release <version> of <repo> has no gamedata-check-<X.Y.Z>-linux-x86_64.tar.gz` | The release is incomplete. Use another release |
| `gamedata-check-<X.Y.Z>-linux-x86_64.tar.gz of release <version> has no valid build provenance ...` | The downloaded archive could not be verified. Do not work around this; report it |
| `found no gamedata file with recipes (*.recipes.toml next to <name>.txt) to check` | No tracked recipe file matches. Check that the recipe files are committed and that `files` matches the gamedata files' paths |
| `<recipes> has no gamedata file <gamedata> next to it` | A recipe file without its gamedata file. Rename or remove it |
| `the workflow must run on a branch to open a pull request against it, not on <ref>` | Update mode ran on a tag or a pull request. Run update mode only on `schedule`, `workflow_dispatch` or `push` to a branch |
| `pr-branch must differ from the branch the workflow runs on (<branch>)` | Choose another `pr-branch` |
| `GitHub Actions is not permitted to create or approve pull requests` | Turn on the repository setting, see [Requirements](github-action.md#requirements) |
| `Recipes failed on this build, see the job summary` | At least one value failed or was skipped. The job summary lists them |
| `The gamedata values differ from this build, see the job summary` | Check mode found out-of-date values. Run update mode, or update them with `gamedata-check --write` |
| `Keys without a platform differ from this build and are never written, see the job summary` | Update mode found a key without platform sections out of date. Change it by hand, or give it platform sections so that the action can write it |
| `<path> is not tracked by git, so its computed values are not committed` | A warning: the gamedata file is not committed to the repository |

**The checks of my repository do not run on the action's pull request.** That is how GitHub treats the default token.
See [Letting your checks run on the action's pull requests](github-action.md#letting-your-checks-run-on-the-actions-pull-requests).

**I closed the pull request, and it does not come back.** That is intended, see
[Declining an update](github-action.md#declining-an-update). Delete the branch `gamedata-recipes/update` (or your
`pr-branch`) to get it back.

## Windows values

Lines of `gamedata-check` for the Windows values of recipes with [Windows tables](windows-recipes.md):

| Detail | Cause | Fix |
|---|---|---|
| `missing ... <value>` | The recipe computes a value the file does not have | `gamedata-check --write` adds it |
| `differs ... the file's matches nowhere -> <signature>` | The function changed in a game update, or the signature was mistyped | `--write` replaces it |
| `differs ... the file's matches <n> times -> <signature>` | The file's signature is too short | `--write` replaces it |
| `differs ... the file's is no signature (...) -> <signature>` | The file's value is empty or not written as `\xHH` bytes | `--write` replaces it |
| `differs ... the file's has fixed bytes on an address that Windows relocates -> <signature>` | The file's signature spells out an absolute address, which differs on every start of the server | `--write` replaces it with one that has `\x2A` there |
| `differs ... the file's matches at <address>, not at sub_A -> <signature>` | The file's signature leads to another place than the start of the function the recipe names | `--write` replaces it; if you are sure of yours, the recipe names the wrong function |
| `skipped ... no <library> binary for <platform>` | A Windows value needs the Windows binary and the Linux one of the same word size | Fetch all eight binaries of one build: `scripts/fetch-binaries.sh <server-dir>` |
| `failed ... only weak evidence for the Windows counterpart of <symbol> (best: sub_A, ...)` | The tool cannot prove which Windows function the Linux symbol is | Confirm `sub_A` by comparing the listings (`gamedata-utils disassemble`), then name the function by `text` or `via` |
| `failed ... the Linux binary has no function <symbol>` | The recipe names its function by a Linux symbol that is not in the Linux binary of the same word size | Check the mangled name with `gamedata-utils symbols`; the `linux64` symbol may differ from the `linux` one |
| `failed ... symbol <symbol> is defined at several addresses` | Several local Linux functions share the symbol, so it names no one function | Name the Windows function by `text` or `via` |
| `failed ... nothing points to a Windows counterpart of <symbol>` | No evidence at all; the function may be inlined on Windows | Name it by `text` or `via`, or drop the Windows table when the function does not exist on Windows |
| `failed ... <n> Windows functions refer to the text "..."` | `text` must be the whole string and have exactly one user | Check it with `gamedata-utils strings`; choose another text or `via` |
| `failed ... "via_pattern" in sub_A marks "<instruction>", which calls no function directly` | The capture group is not on a `call` or `jmp` to a function | Put the group on the call: `(call) ` |
| `failed ... pattern ... matched <n> times` | As for Linux patterns, see [Failed values: patterns](#failed-values-patterns) | Print the Windows listing with `gamedata-utils disassemble` and adjust |
| `failed ... the translation of <vtable> gives <n> slots, which no Windows vtable of <class> has` | The vtable rules do not explain this class | Drop the Windows table, take the index from `gamedata-utils vtable` after confirming the function, and maintain it by hand |
| `failed ... has no slot in the Windows vtable of <class>` | The method overrides a function of a second base class: Windows has it only in that base's vtable | If the message ends with `add part = "<Base>" to count in that base's vtable`, the file's Windows value counts there only when the plugin calls the method through that base: compare the file's Linux value with the indices `gamedata-utils vtable` gives, and add the [`part`](recipes.md#the-vtable-of-a-second-base-part) when it is the part's. Otherwise see [vtable](gamedata-utils.md#vtable-indices-on-both-systems) |
| `failed ... <method> fills <n> slots of <vtable>, not one` (`<vtable>` may be `the <Base> part of <_ZTV...>`) | The vtable (of the part) has no slot of the method, or several | Check `method` and `part` with `gamedata-utils vtable` |
| `failed ... its signature "<name>" must match once in sub_A, at or before the place the recipe finds` | A patch or address counts from its signature, which is missing, broken or of another function | Give the signature a recipe (`--write` then writes it first), or fix it by hand |
| `failed ... its recipe finds it <n> bytes (...) into sub_A, but the file has no "<platform>" section for it` | The recipe found the place, but the patch or address has no Windows section | Add the section with `"verify"` and `"patch"`, then run `--write` |
| `failed ... at <position>: the verify bytes are not there (byte <n> differs)` / `at <position>: the patch ends inside an instruction` | The patch's bytes do not fit the instruction at the place | Take `"verify"` and the length of `"patch"` from the Windows listing |
| `failed ... the recipe reads <library>, SourceMod looks the signature up in <library>` | The signature recipe's `library` is not the `"library"` of the `"Signatures"` entry the server reads the platform's value from | Make the two agree |
| `failed ... its recipe reads <library>, its signature "<name>" is in <library>` | A patch or address counts from a signature that SourceMod looks up in another library than the one its recipe reads | Make the recipe's `library` that of the signature |
| `failed ... the code of sub_A is in the binary <n> times: it has no unique signature` | The function is byte for byte like others | There is no signature for it |
| `failed ... cannot decode <function> at offset <n>` / `cannot format <function> at offset <n>` | The function contains bytes the disassembler cannot handle. This is rare | Name another function, by `text` or `via` |

## gamedata-utils

Messages of [`gamedata-utils`](gamedata-utils.md). They are prefixed with `gamedata-utils:` and exit with 2.

| Message | Cause | Fix |
|---|---|---|
| `<path> is missing` | The server directory has no such binary | Fetch the Linux and Windows binaries of one build, see [The server directory](gamedata-utils.md#the-server-directory) |
| `<path> is neither an ELF nor a PE file` | The file is no server binary | Download it again |
| `unknown Windows platform "<x>" (known: windows, windows64)` | The command compares a Windows binary with its Linux partner and needs the Windows platform | Give `windows` or `windows64` |
| `unknown platform "<x>" (known: linux, linux64, windows, windows64)` | A misspelled platform | Give one of the four |
| `unknown library "<x>" (known: engine, server)` | A misspelled library | Give `engine` or `server` |
| `no symbol "<x>" (give the mangled name, ...)` | The Linux binary has no function symbol of that name | Search it: `gamedata-utils symbols <server-dir> <library> linux '<part>'` |
| `symbol <x> is defined at several addresses` | Several local functions of the Linux binary share the symbol | Give the address of the one you mean instead |
| `"<x>" is no address (...) and no signature` | A Windows function is named by an address or a signature | Give `sub_10398640`, `0x10398640` or a signature in single quotes |
| `the signature matches nowhere` / `more than once` | A signature given as `<function>` must match exactly once | Check it with `gamedata-utils scan` |
| `no function at 0x<address>` | The address is not in the code of any function | Check the address |
| `symbols are in the Linux binaries only` | `symbols` was run on a Windows platform | Give `linux` or `linux64` |
| `the Linux binary has no vtable of a class "<x>"` | No `_ZTV` symbol of that class | Check the spelling; classes in namespaces are written `Outer::Inner` |
| `<path>: line <n>: ...` | The gamedata file or, for `propose`, its recipe file has a syntax error | See [Errors in a gamedata file](#errors-in-a-gamedata-file) and [Errors in a recipe file](#errors-in-a-recipe-file) |
