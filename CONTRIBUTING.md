# Contributing

This page is for people who want to build the project from source, change it, or release it. To use the tools, see
the [README](README.md).

**On this page**

- [Repository layout](#repository-layout)
- [Building](#building)
- [Building the plugin](#building-the-plugin)
- [Building gamedata-check like a release](#building-gamedata-check-like-a-release)
- [Building the plugin like a release](#building-the-plugin-like-a-release)
- [Running the tests](#running-the-tests)
- [Continuous integration](#continuous-integration)
- [Conventions](#conventions)
- [Releasing](#releasing)

## Repository layout

| Path | Content |
|---|---|
| `include/gamedata_recipes/`, `src/` | The `gamedata_recipes` library: one header and one source file per module |
| `cli/` | `gamedata-check`: `main.cpp` and the report it prints (`report.cpp`) |
| `plugin/` | The Metamod:Source plugin and its build and install rules |
| `action.yml`, `action/` | The GitHub Action and the bash scripts its steps run |
| `tests/` | C++ test programs, one per library module except `elf`, plus `report_test` |
| `tests/action/` | Bash tests of the action's scripts |
| `scripts/build-release.sh` | Builds `gamedata-check` as releases ship it |
| `scripts/build-plugin-release.sh` | Builds the plugin archive as releases ship it |
| `examples/` | Recipe files for public gamedata files and a workflow for the action |
| `.github/workflows/` | CI (`ci.yml`) and releases (`release.yml`) |

The library's modules, roughly in the order data flows through them:

| Module | Responsibility |
|---|---|
| `platform` | The `linux`/`linux64` platforms and the `engine`/`server` libraries |
| `files` | Reading files, and replacing a file atomically |
| `elf` | A read-only view of an x86 or x86-64 ELF shared object: symbols, bytes, relocations, PLT stubs |
| `disassembly` | The listing of one function, decoded with Zydis |
| `pattern` | PCRE2 patterns with match limits |
| `recipes` | Parsing recipe files; evaluating vtable and member recipes |
| `gamedata` | Parsing gamedata files like SourceMod does; writing values in place; rendering overrides |
| `offsets` | Selecting the entries recipes compute, validating, combining readings, verifying patches |
| `check` | Checking a gamedata file against its recipes, shared by the tool and the plugin |
| `overrides` | The plugin's override files in `custom/` |

## Building

You need CMake 3.20 or newer, a C++17 compiler (GCC or Clang) and network access on the first configure. The
dependencies are downloaded by CMake's FetchContent as release tarballs, each pinned by its SHA-256:

| Dependency | Version | Used for |
|---|---|---|
| [Zydis](https://github.com/zyantific/zydis) with [Zycore](https://github.com/zyantific/zycore-c) | 4.1.1, 1.5.2 | disassembling functions |
| [toml++](https://github.com/marzer/tomlplusplus) | 3.4.0 | reading recipe files |
| [PCRE2](https://github.com/PCRE2Project/pcre2) | 10.49 | matching patterns |

Build the library and `gamedata-check`:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The tool is then at `build/gamedata-check`. Ninja is optional; leave out `-G Ninja` to use Make.

| CMake option | Default | Effect |
|---|---|---|
| `GDR_BUILD_CLI` | `ON` | Build `gamedata-check` |
| `GDR_BUILD_PLUGIN` | `OFF` | Build the Metamod:Source plugin. Needs `MMS_PATH` |
| `GDR_BUILD_TESTS` | `OFF` | Build the tests, run with `ctest` |
| `MMS_PATH` | empty | Path of a Metamod:Source checkout, for the plugin |

Every build writes `THIRD-PARTY-NOTICES.txt` into the build directory, assembled from the licences of the fetched
dependencies. It must ship next to every binary built from this project.

## Building the plugin

The plugin needs the headers of a Metamod:Source checkout. It uses no engine interface, so it builds without an
hl2sdk. Releases and CI build against a commit of Metamod:Source's `1.12-dev` branch, pinned in
`scripts/build-plugin-release.sh`; for a local build, its head will do:

```
git clone --depth 1 --branch 1.12-dev https://github.com/alliedmodders/metamod-source ../metamod-source
```

The plugin is built for the compiler's target. A plain configure on a 64-bit host gives the 64-bit plugin,
`gamedata_recipes_mm.x64.so`:

```
cmake -S . -B build-64 -DCMAKE_BUILD_TYPE=Release -DGDR_BUILD_CLI=OFF -DGDR_BUILD_PLUGIN=ON \
	-DMMS_PATH=../metamod-source
cmake --build build-64 --target gamedata_recipes_mm
```

The 32-bit plugin, `gamedata_recipes_mm_i486.so`, needs `-m32` and a multilib toolchain (`g++-multilib` on Debian
and Ubuntu), in a build directory of its own:

```
cmake -S . -B build-32 -DCMAKE_BUILD_TYPE=Release -DGDR_BUILD_CLI=OFF -DGDR_BUILD_PLUGIN=ON \
	-DMMS_PATH=../metamod-source -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32
cmake --build build-32 --target gamedata_recipes_mm
```

The install rules lay the plugin out the way it goes below `tf/` on a server. Install both into one folder:

```
cmake --install build-32 --component plugin --strip --prefix dist
cmake --install build-64 --component plugin --strip --prefix dist
```

```
dist/addons/gamedata_recipes/THIRD-PARTY-NOTICES.txt
dist/addons/gamedata_recipes/bin/gamedata_recipes_mm_i486.so
dist/addons/gamedata_recipes/bin/gamedata_recipes_mm.x64.so
dist/addons/metamod/gamedata_recipes.vdf
```

Use `--component plugin`: without it, the fetched dependencies install their own headers and libraries as well.

The plugin links libstdc++ statically and exports only its entry point, so it cannot clash with other copies of the
C++ runtime in the server process. Installing it on a server is described in [Metamod:Source plugin](docs/plugin.md).

## Building gamedata-check like a release

```
scripts/build-release.sh <out-dir>
```

The script:

1. builds `gamedata-check` statically linked and stripped in `build-release/`;
2. runs all C++ tests of that build;
3. checks that the binary really is static and that the notices are there;
4. packs `gamedata-check` and `THIRD-PARTY-NOTICES.txt` into `<out-dir>/gamedata-check-<version>-linux-x86_64.tar.gz`.

It prints the project version on standard output. Both CI and the release workflow build with it.

## Building the plugin like a release

```
scripts/build-plugin-release.sh <out-dir>
```

The script needs git, network access and the 32-bit toolchain (`g++-multilib`). It:

1. fetches the pinned Metamod:Source commit into `build-release-plugin-metamod/`;
2. builds the plugin for 32-bit and 64-bit in `build-release-plugin-32/` and `build-release-plugin-64/`;
3. installs both into `build-release-plugin-dist/` and checks that it holds exactly the files listed in
   [Building the plugin](#building-the-plugin);
4. packs that tree into `<out-dir>/gamedata_recipes_mm-<version>-linux.tar.gz`.

It prints the project version on standard output.

The plugin is built on the runner's distribution and needs a glibc at least as new as the one it was built with. Both
CI and the release workflow build with it.

## Running the tests

**C++ tests.** One test program per library module (`<module>_test`, every module except `elf`) and one for the
report of `gamedata-check` (`report_test`). They are plain programs that print each failed check with its file and line and exit non-zero:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGDR_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests need no server binaries. `overrides_test` builds a small shared library of its own to compute a value from.

**Action script tests.** Plain bash under `tests/action/`. They run the scripts on temporary git repositories, with
stubs in place of `gamedata-check` and `gh`. Each test file runs on its own and exits non-zero when a test failed:

```
tests/action/run-check_test.sh
tests/action/open-pr_test.sh
```

**Linters.** CI runs [shellcheck](https://github.com/koalaman/shellcheck) on all shell scripts and
[actionlint](https://github.com/rhysd/actionlint) on the workflows. To run them locally:

```
shellcheck action/*.sh scripts/*.sh tests/action/*.sh
actionlint .github/workflows/*.yml examples/gamedata-update.yml
```

## Continuous integration

`.github/workflows/ci.yml` runs on every push and pull request:

| Job | What it does |
|---|---|
| `gamedata-check` | `scripts/build-release.sh`: static build and all C++ tests |
| `plugin` | `scripts/build-plugin-release.sh`: the plugin for 32-bit and 64-bit and its installed layout |
| `action-scripts` | Runs the tests under `tests/action/` |
| `lint` | shellcheck and actionlint, at pinned versions verified by SHA-256 |

The workflows pin every action they use to a full commit SHA.

## Conventions

- C++17, formatted with tabs. Each module throws its own exception type (`RecipeError`, `ElfError`, ...) and documents
  what it throws in its header.
- Every source file starts with the copyright line `// Copyright <year> ETF2L Contributors, davenonymous` (or `#` in
  scripts and YAML).
- The action's scripts are bash and must pass shellcheck. Their shared helpers are in `action/lib.sh`.
- The tests of a library module are in `tests/<module>_test.cpp`, written with the small helpers in
  `tests/check.hpp`.
- Behaviour that users see is documented under `docs/`. A change to it updates the docs in the same pull request.

## Releasing

Releases are made by pushing a version tag. The release workflow builds and publishes `gamedata-check` and the
plugin; the action downloads `gamedata-check` from there.

1. Set the version in `CMakeLists.txt`: `project(mm-gamedata-recipes VERSION 1.2.3 ...)`. The plugin reports this
   version as well.
2. Commit, then tag and push:

   ```
   git tag v1.2.3
   git push origin v1.2.3
   ```

`.github/workflows/release.yml` then:

1. Fails unless the tag has the form `vX.Y.Z`.
2. Builds `gamedata-check` and runs the tests with `scripts/build-release.sh`, in a job with read-only access, and
   fails unless the tag matches the version in `CMakeLists.txt`. Builds the plugin with
   `scripts/build-plugin-release.sh` in the same job.
3. Creates build provenance attestations for both archives.
4. Creates the release `v1.2.3` with `gamedata-check-1.2.3-linux-x86_64`, `gamedata_recipes_mm-1.2.3-linux.tar.gz` and
   `THIRD-PARTY-NOTICES.txt` attached and generated release notes.
5. Moves the major tag `v1` to the same commit, but only if `v1.2.3` is the highest `v1.x.y` release. A fix release
   for an older minor version never moves `v1` back.

Only `vX.Y.Z` tags have releases. `v1` is a moving tag without a release of its own; the action finds the release of
the `vX.Y.Z` tag at the commit `v1` points to. Releases run one at a time.
