# Scripts

Helpers for building and testing Tau Parser Library.

Run any script from the project root via `./dev`:

```bash
./dev <SCRIPT> [SCRIPT_OPTIONS...]
```

`./dev help` lists available scripts (everything in `scripts/*.sh`).

## How `./dev` handles arguments

[`dev`](../dev) runs `scripts/*.sh`. CMake drivers [`build.sh`](build.sh) and
[`preset.sh`](preset.sh) source [`devrc`](devrc). `build_entry` and
`preset_entry` call `dev_entry` internally; use `dev_entry` when you only need
parsed args and `TAU_BUILD_JOBS`. `test_entry` runs a legacy build + `ctest`;
pass CMake `-D` flags as arguments (e.g. `-DTAU_PARSER_BUILD_TESTS=ON`).

When embedded in **tau-lang**, the same `devrc` file is sourced from
`external/parser/scripts/` (tau sets `DEV_ROOT` to the parser submodule path).

All of the following may appear **in any order** on the command line
(`normalize_args` in `devrc` is the single parser):

| Token | Effect |
|-------|--------|
| `-D…` | CMake definition (via `DEV_CMAKE`) |
| `Debug` / `Release` / `RelWithDebInfo` / `Coverage` | legacy build type |
| `-v` | verbose build |
| `--target NAME` | build only these targets: repeat the flag, or give several names separated by commas, for example `--target tgf,doctest_tgf` |
| `--keep-cache` | preset only: keep the CMake cache of the build directory instead of a fresh configure |
| `-G NAME` | sets `GENERATOR` (not `DEV_CMAKE`); legacy build defaults to Ninja; preset uses preset generator unless `-G` is passed |
| preset name (e.g. `release-tests`) | preset to configure |
| `run` | after preset build: run tests or `tgf` |
| `--` | start of program args |

Examples:

```bash
./dev preset release-tests run -DTAU_PARSER_BUILD_TESTS=ON
./dev preset -DTAU_PARSER_BUILD_TESTS=ON release-tests run
./dev build -v Debug --target test_parser -DTAU_PARSER_BUILD_TESTS=ON
```

Use `--` to pass arguments to a program run by a script (e.g. `tgf`):

```bash
./dev preset release-tgf run -- --help
```

## Parallel build jobs (`TAU_BUILD_JOBS`)

`./dev` sets **`TAU_BUILD_JOBS`** (and `CMAKE_BUILD_PARALLEL_LEVEL`) for every
script. Resolution order:

1. `-DTAU_BUILD_JOBS=N` on the command line (any position)
2. `TAU_BUILD_JOBS` already in the environment
3. Half of detected logical CPU cores (auto)

Examples:

```bash
./dev preset release-tests run -DTAU_BUILD_JOBS=14
TAU_BUILD_JOBS=14 ./dev preset release-tests run
export TAU_BUILD_JOBS=10
./dev release
```

`-DTAU_BUILD_JOBS` is stripped before `cmake --preset` (CMake rejects it there);
the value is applied via the exported environment. Other `-D` options are passed
to CMake as usual.

CMake configure also reads `$ENV{TAU_BUILD_JOBS}` when the cache value is `0`
(see [`CMakeLists.txt`](../CMakeLists.txt)). A machine-local
[`CMakeLocalLists.txt`](../CMakeLocalLists.txt) may override this.

## Dual build directories

Two layouts coexist on purpose:

| Path | Used by | Example |
|------|---------|---------|
| `build-${BUILD_TYPE}` | [`build.sh`](build.sh), `debug`, `release`, `packages`, … | `build-Release`, `build-Debug` |
| `build/<lowercase>` | [`preset.sh`](preset.sh), `cmake --preset` | `build/release`, `build/debug` |

| CMake `BUILD_TYPE` | Legacy (`./dev build`) | Preset `binaryDir` |
|--------------------|------------------------|---------------------|
| `Release` | `build-Release` | `build/release` |
| `Debug` | `build-Debug` | `build/debug` |
| `RelWithDebInfo` | `build-RelWithDebInfo` | `build/relwithdebinfo` |
| w64 Release | `build-Release` + toolchain `-D` | `build/release-w64` |
| wasm Release | `build-Release` + `-D` | `build/release-wasm` |

Legacy wrappers are unchanged. Prefer presets for new work; use the matching
`build/…` tree when running `cpack` after a preset build.

## Cleaning

- `clean [all]` — remove debugging artifacts; with `all`, also remove `build`,
  `build-*`, and preset trees under `build/`.

## Building

Building scripts run CMake with different options. Extra `-D` options from
`./dev` are passed through to CMake.

- `build [<BUILD_TYPE> [<CMAKE_OPTIONS>]]` — legacy tree (`build-Release`, …)
- `debug`, `release`, `relwithdebinfo` — shorthand for `build` with matching type
- `w64-debug`, `w64-release` — Windows cross-build (legacy tree + mingw toolchain)

### CMake presets

`preset [<PRESET>] [run] [<CMAKE_OPTIONS>]` — configure (fresh), build, and
optionally test or run `tgf` via
[`CMakePresets.json`](../CMakePresets.json).

```bash
./dev preset release-tests run
./dev preset release-all run
./dev preset all
./dev preset release-examples
./dev preset release-packages
./dev preset release-w64-packages
./dev preset relwithdebinfo
./dev preset release-measure
./dev preset release-tgf run -- --version
./dev preset release-wasm
```

Default preset name is `release` if omitted. Every build-type preset has
`release-`, `devel-` and `debug-` twins; package presets are release only.

The presets that build the net library, `tgf serve` or `tgf connect` set
`TAU_PARSER_DEPS_FROM_STORE=ON`. For example, `release-tests`, `release-all`,
`release-tgf-serve` and `release-tgf-connect` do this. These presets resolve
BoringSSL and the Boost headers from the dependency store.

#### The Python interpreter of a preset run

A preset run uses one interpreter for the configure, the producers and the
tests. It exports this interpreter as `TAU_PYTHON` and gives it to CMake as
`-DPython3_EXECUTABLE`.

- A `-DPython_EXECUTABLE=<file>` or `-DPython3_EXECUTABLE=<file>` value names
  the interpreter. A typed value such as `-DPython_EXECUTABLE:FILEPATH=<file>`
  works too. The value is an absolute path, for example
  `/opt/venv/bin/python3`, or `C:/venv/Scripts/python.exe` on MSYS2. The
  run stops on a relative path.
- The run stops before the configure when the two values name different
  files. The run also stops when a set `TAU_PYTHON` names another file. A
  symbolic link and its target count as one file.
- Without such a value, a set `TAU_PYTHON` stays. Else the run takes the
  venv of `$TAU_SHARED_PREFIX/py312`, then `python3.12` on PATH, then a
  `python3` that runs.

```bash
./dev preset release-tests -DPython_EXECUTABLE=$HOME/venv/bin/python3
```

#### Preset reference

| Preset | Builds | `binaryDir` |
|--------|--------|-------------|
| `release`, `debug` | header-only library (default) | `build/release`, `build/debug` |
| `release-tests`, `debug-tests` | + tests, the net library, `tgf serve` and `tgf connect` (BoringSSL from the store) | same |
| `release-tgf`, `debug-tgf` | + TGF | same |
| `release-tgf-serve` | + TGF with `tgf serve` and `tgf connect` (the Boost headers and BoringSSL from the store) | `build/release` |
| `release-tgf-connect` | the `tgf-connect` client only, no TGF (the Boost headers and BoringSSL from the store) | `build/release` |
| `release-tgf-clang`, `debug-tgf-clang` | + TGF (clang) | `build/release`, `build/debug` |
| `release-clang`, `debug-clang` (+ `-make-`, `-ninja-`) | header-only (default) | `build/release`, `build/debug` |
| `release-make-gcc`, `release-ninja-gcc` (+ `debug-`, `devel-`) | header-only (gcc) | `build/release-gcc`, … |
| `release-examples`, `debug-examples` | + examples | same |
| `release-packages` | TGF + examples (Linux cpack) | `build/release` |
| `release-all`, `debug-all`, `all` | everything (`TAU_PARSER_BUILD_ALL`), BoringSSL from the store | `build/release` / `build/debug` (`all` → `build/release`) |
| `release-all-ci-tests` | `release-all` without the shared library and `bench_enhancements`. The macOS CI test jobs use it | `build/release` |
| `release-static`, `release-shared` | static/shared + install | `build/release` |
| `release-measure`, `debug-measure` | + instrumentation | same |
| `debug-asan` | + address sanitizer | `build/debug` |
| `release-tsan` | `release-tests` + thread sanitizer | `build/release-tsan` |
| `relwithdebinfo` (+ `-tests`, `-tgf`, …) | RelWithDebInfo variants | `build/relwithdebinfo` |
| `release-w64`, `debug-w64` (+ `devel-w64`) | Windows cross-compile | `build/release-w64`, … |
| `release-w64-packages`, `release-w64-packages-zip` | MinGW + cpack (NSIS or ZIP) | `build/release-w64` |
| `release-arm64`, `debug-arm64` (+ `devel-arm64`) | Linux arm64 cross-compile (clang, qemu) | `build/release-arm64`, … |
| `release-arm64-tests` (+ `debug-`, `devel-`) | Linux arm64 cross-compile + tests under qemu | `build/release-arm64` |
| `release-wasm`, `debug-wasm` (+ `devel-wasm`) | Emscripten (`EMSCRIPTEN_DIR` defaults via `TAU_SHARED_PREFIX`) | `build/release-wasm`, … |
| `release-wasm-tests` (+ `debug-`, `devel-`) | Emscripten + tests, run under Node.js | `build/release-wasm` |
| `release-wasm-tests-pthreads` (+ `debug-`, `devel-`) | the tests with the `THREADS` mark and the net tests, with `TAU_PARSER_WASM_PTHREADS=ON`. The test preset runs the tests with the label `threads` | `build/release-wasm` |
| `release-wasm-tgf`, `debug-wasm-tgf` | Emscripten + the tgf FTXUI REPL, run by `./dev tgf-node` | `build/release-wasm`, … |
| `release-wasm-tests-browser` | Emscripten tests + tgf, the browser REPL page and the headless Chrome tests | `build/release-wasm` |
| `release-msvc-clang-cl` (+ `debug-`, `devel-`) | Native MSVC with clang-cl, the default MSVC toolchain (static lib) | `build/release-msvc`, … |
| `release-msvc-all-clang-cl` (+ `debug-`, `devel-`) | everything (`TAU_PARSER_BUILD_ALL`), clang-cl | same |
| `release-msvc-all-ci-tests-clang-cl` | `release-msvc-all-clang-cl` without the shared library and `bench_enhancements`. The Windows CI test jobs use it | `build/release-msvc` |
| `release-msvc`, `debug-msvc` (+ `devel-msvc`) | alias of the clang-cl preset | same |
| `release-msvc-tgf`, `debug-msvc-tgf` | + TGF (+ FTXUI fetch), clang-cl | same |
| `release-msvc-tests`, `debug-msvc-tests` | + tests, clang-cl | same |
| `release-msvc-all`, `msvc-all` | alias of `release-msvc-all-clang-cl` | `build/release-msvc` |
| `release-msvc-packages`, `release-msvc-packages-zip` | TGF + examples + NSIS/ZIP, clang-cl | `build/release-msvc` |
| `release-msvc-cl` (+ `debug-`, `devel-`; `-tgf`, `-tests`, `-examples`, `-all`) | the same with cl.exe | `build/release-msvc-cl`, … |
| `release-msvc-cl-all-ci-tests` | `release-msvc-cl-all` without the shared library and `bench_enhancements`. The Windows CI test jobs use it | `build/release-msvc-cl` |

`TAU_PARSER_WASM_PTHREADS` (default `OFF`, Emscripten only) builds only
these wasm test targets: the targets with the `THREADS` mark in
`tests/CMakeLists.txt`, and the net targets `doctest_line_address`,
`doctest_line_transport_wasm` and `doctest_line_websocket_wasm`. It compiles
and links them with `-pthread` and a pool of node workers. It does not change
the library flags, so the store id of the parser package stays the same. `ON`
in a native build is a configure error.

The pthreads test presets run the tests with the label `threads`: the marked
tests, `doctest_line_address` and `doctest_line_transport_wasm`. The test
`doctest_line_websocket_wasm` needs a native peer, so a native build with
`TAU_PARSER_WASM_TEST_DIR` runs it.

In CI, the Docker stage `wasm-browser` runs this test two times with one
native peer: with the wasm output of the build without pthreads, and with the
output of the pthreads build. The stage `wasm-node` copies the files of each
build to `/wasm-websocket/default` and `/wasm-websocket/pthreads`. The stage
`wasm-handoff` exports both folders, and the artifact gives them to the
browser job. A missing file stops the stage.
`tests/release-workflow-self-check.sh wasm-websocket` checks this. Without the
two named build contexts, `./dev docker wasm-browser` runs the node suite
first.

`TAU_PARSER_MSVC_TESTS_O1` (default `ON`, cl and clang-cl only) builds the
test programs with `/O1` in place of `/O2`. The library and
`bench_enhancements` keep `/O2`. Another compiler ignores the option.

`TAU_PARSER_TESTS_O1` (default `OFF`, gcc, clang and em++ only) builds the
test programs of `tests/` with `-O1` in place of `-O3`. With em++, the test
programs also link with `-O1`. The libraries, the programs that ship and
`bench_enhancements` keep `-O3`. The CI test runs set it `ON` in
`.github/workflows/test-release.yml` and in the test stages of the
`Dockerfile`. A local build keeps `OFF`. cl and clang-cl ignore the option.

`TAU_PARSER_TEST_SDK_MEASURE` (default `OFF`) builds the SDK of the test
`sdk_consumer_no_net` with `TAU_PARSER_MEASURE=ON`. The compiler cache then
reuses the library objects of the main build. `OFF` tests the SDK as a user
of the library gets it. Only the job `Windows x86_64 · tests (cl)` runs the
test with `ON`, because this job is near 40 minutes with an empty cache. On
arm64, the job `Windows arm64 · tests (scripts)` runs the test with `OFF`.
With `ON`, the test has no ctest label `script_job`. So the job
`Windows x86_64 · tests (scripts)` also sets the option, and both x86_64 jobs
have the same test list. The option does not change the library of the main
build or the store id of a package.

`TAU_PARSER_TEST_SDK_MAIN_SETTINGS` (default `OFF`) builds the SDK of the test
`sdk_generate_parser_consumer` with the FTXUI and serve settings of the main
build. The compiler cache then reuses the `tgf` objects of the main build.
`OFF` builds this SDK without FTXUI and without serve. Only the job
`Windows x86_64 · tests (cl)` sets it `ON`. The job
`Windows arm64 · tests (cl)` builds the SDK without FTXUI with cl. The option
needs `TAU_PARSER_DEPS_FROM_STORE=ON`. It does not change the main build or
the store id of a package.

`TAU_PARSER_BUILD_BENCH` (default `ON`) builds the `bench_enhancements`
benchmark with the tests. No test runs it. The `-ci-tests` presets set it
`OFF`.

Hidden building blocks (`_build-tests`, `_build-packages`, `_build-all`, …) are
composed by the public presets above; see [`CMakePresets.json`](../CMakePresets.json).

#### `run` and packaging presets

- Presets whose name contains **`package`** run `cpack -C Release` after build
  (`release-packages`, `release-w64-packages`, `release-w64-packages-zip`).
- **`run`** — `ctest` when the name contains `test`, ends with `-all`, or is
  `all` (not used on packaging presets); otherwise runs `tgf` (args after `--`).
  `run` builds the preset and then runs ctest. ctest also gets the args after
  `--`, for example `./dev preset release-tests run -- -LE examples`. A direct
  `ctest` call runs the binaries that the build tree holds.
- A test build also builds the examples. `-DTAU_PARSER_BUILD_EXAMPLES=OFF`
  builds a test tree without the examples, and `ctest -LE examples` runs
  every case except the example cases.

```bash
./dev preset release-packages
# configure, build, cpack → build/release/packages

./dev packages
# legacy: still uses build-Release/packages
```

## Building release packages

- `packages` — legacy: `build-Release` + `cpack`
- `w64-packages` — legacy: Windows NSIS and ZIP via mingw + `packages`
- Preset alternative: `./dev preset release-packages`, `./dev preset release-w64-packages`

## Docker

- `docker linux` — build the library and run the suite in the image
- `docker linux-mingw64-wine` — cross-build for Windows and run the suite under wine
- `docker packages` — build the release packages
- `docker nightly` — build the nightly packages
- `docker tgf` — build the tgf image and run it
- `docker run`, `docker bash` — run a container, or a shell in one

Any further options go to `docker build`, for example
`./dev docker linux --build-arg TESTS=no`.

## Store producers

A store producer has one script for each target it builds,
`scripts/dep/<target>/<dep>.sh`, and one shared recipe,
`scripts/dep/common/<dep>.sh`. `<target>` is the store target name, for
example `linux-x86_64` or `wasm32-emscripten`. `./dev dep-<dep>` runs the
script of the `-DTAU_DEP_TARGET` target, else of the host target. A target
without a script has no producer, and `./dev` names the targets that have one.

The id records `recipe_hash` of the target script and `recipe_common_hash` of
the shared recipe. A change to the shared recipe changes the id on every
target. A change to a target script changes the id of that target only.
The header-only packages `unordered_dense` and `boost_headers` record no
compiler, cmake or ninja version. So a new tool version keeps their id.

The producers are `dep-ftxui`, `dep-unordered-dense`, `dep-boost-headers`,
`dep-boringssl`, `dep-doctest`, `dep-parser-sdk` (the parser SDK and tgf) and
`dep-parser-wasm`.
On wasm32-emscripten, the net library of the SDK is the browser WebSocket
client. A local socket target or a TCP target gives `unsupported_operation`.

### The modes of a producer

`-DTAU_DEP_MODE=<mode>` selects the mode of a producer script:

| Mode | What it does |
|---|---|
| `producer` | The default. It takes the package from the local store, else from the remote store of `TAU_STORE_REMOTE`, else it builds the package. |
| `consumer` | It takes the package from the local store only. A miss is an error. |
| `id` | It prints `<dep> [<target>]: store id: <id>` and the prefix of the entry that the id names. It does no lookup and no build, needs no network and writes nothing to the store. |

Another mode stops the recipe with exit code 2 and
`<tag>: -DTAU_DEP_MODE must be producer, consumer or id, got '<mode>'`.
`dep_require_mode` in `devrc` makes this check for each recipe.

A recipe calls
`dep_ensure <out-var> <mode> <dep> <field-block> <producer> [args...]` of
`devrc`. `<field-block>` holds one `key=value` field on each line, and the id
is a hash of these fields, except each field that starts with `provenance.`.
`dep_ensure` calls the shell function `<producer>` as
`<producer> <staging-prefix> [args...]`, and the function fills the staging
prefix.

- A hit checks each file of the entry against its manifest, and it never calls
  the producer.
- In the mode `producer`, a miss builds into the staging entry
  `<id>.staging-claimed` beside the entry. Then `dep_ensure` writes the
  manifest of the full tree and publishes the entry in one step. Only the
  holder of the claim of the id uses this path, and the build starts with an
  empty folder. The path is the same for each build of the id, so the
  compile commands are equal and the compiler cache can hit.
- A partial or corrupt entry, or a file with a wrong digest, is an error.
  `dep_ensure` never builds such an entry again.

A configure keeps the prefix of each store package in its cache, for example
`TAU_PARSER_BOOST_HEADERS_PREFIX`, and records that the store gave it. At each
configure, the mode `id` computes the store id of the recipe again. When the
id is not the id of the cached prefix, or the prefix folder is gone, the
configure resolves the package again and prints both ids. So a configure with
`--keep-cache` takes the package of a changed recipe, for example a recipe with
a new patch. A prefix that you give with `-D` stays, and the configure does not
run its recipe. A path into the store with no record is checked as a store
prefix, also when its entry is gone.

### A CMake library package: `dep_cmake_package`

`dep_cmake_package` in `dep-build` builds a static CMake library package from
one pinned commit. The shared recipe sets the variables below. Its last line
is `dep_cmake_package "$@"`.

| Variable | Required | Value |
|---|---|---|
| `DEP_CMAKE_DEP` | yes | The script name, for example `c-ares`. The messages start with `dep-<name>`. |
| `DEP_CMAKE_STORE_NAME` | no | The store name. The default is `DEP_CMAKE_DEP` with `_` for each `-`. |
| `DEP_CMAKE_OPTION` | yes | The prefix of the options `-D<prefix>_REPO`, `-D<prefix>_COMMIT` and `-D<prefix>_SOURCE`. |
| `DEP_CMAKE_REPO` | yes | The default repository. |
| `DEP_CMAKE_COMMIT` | yes | The default commit, 40 lowercase hex characters. |
| `DEP_CMAKE_LANGS` | yes | `c`, `cxx` or `c cxx`. Each language needs its compiler, `-DTAU_DEP_CC` or `-DTAU_DEP_CXX`. |
| `DEP_CMAKE_ARGS` | no | An array of the CMake arguments of the project. |
| `DEP_CMAKE_LICENSES` | yes | An array of license files, relative to the source tree. |
| `DEP_CMAKE_CHECK` | yes | An array of files that the install must make, relative to the prefix. |
| `DEP_CMAKE_FIELDS` | no | An array of more `key=value` identity fields, for example the hash of a patch file. |
| `DEP_CMAKE_DEPS` | no | An array of the producer scripts of dependency packages. |
| `DEP_CMAKE_PATCH_HOOK` | no | A function that changes the source tree before the configure. |
| `DEP_CMAKE_POST_INSTALL_HOOK` | no | A function that does one more step after the install. |

The function does these steps:

1. It gets the commit with `dep_fetch_commit`, from `-D<prefix>_SOURCE` when it
   is given, else from the repository.
2. It calls `<patch hook> <source>`.
3. It configures with `-G Ninja`, `Release`, PIC on, IPO off, `BUILD_SHARED_LIBS`
   off, and the folders `lib` and `include`. It builds with `dep_jobs` and
   installs.
4. It calls `<post-install hook> <prefix> <source> <build>`.
5. It checks the files of `DEP_CMAKE_CHECK`.
6. It removes `lib/pkgconfig`, `share/doc` and `share/man`.
7. It copies each license file to `share/licenses/<dep>/`.
8. For cl and clang-cl, it masks the build paths in `lib/` with
   `dep_scrub_baked_paths`.

A hook that returns an error stops the build, and the store gets no entry.
The function sets `DEP_CMAKE_CMAKE` (the path of cmake) and `DEP_CMAKE_TARGET`
(the store target). A hook can read them. A recipe must not set them.
The recipe hash covers the hook code. Put the hash of a patch file outside the
recipe into `DEP_CMAKE_FIELDS`.

`dep_resolve_package` runs each script of `DEP_CMAKE_DEPS` with the same
compilers, flags, target, toolchain file and jobs. Each prefix goes into
`CMAKE_PREFIX_PATH`. The identity records `<store name>_package_id` of each
dependency and their names in `deps`. On a target that needs a toolchain file,
`DEP_CMAKE_DEPS` stops the recipe with exit code 2 before any fetch or build.

The identity records the default repository in `repo`. The given repository or
source goes into `provenance.source`, so a mirror does not change the id.

### Producer claim of `dep_ensure`

`dep_ensure` in `devrc` builds a missing store entry. Two runs must not build
the same entry at the same time. Thus a producer makes the claim folder
`<prefix>/store/<dep>/<id>.claim` before it builds. A second run waits for that claim.

| Variable | Default | Meaning |
|---|---|---|
| `TAU_DEP_CLAIM_TIMEOUT` | 300 | The seconds that a run waits for the claim of another run. |
| `TAU_DEP_CLAIM_STALE` | 21600 | The age in seconds after which a claim of another host is stale. |

A value that is not a number gives the default. A GitHub job runs 6 hours at
most, so no live claim of a CI run is older than the default of
`TAU_DEP_CLAIM_STALE`.

The claim folder holds the file `owner`. Line 1 holds the host name and the
pid of the producer. Line 2 holds the start time of the claim. The age of a
claim starts at that time. With no line 2, the age starts at the time of the
owner file. With no owner file, the age starts at the time of the claim folder.
A waiting run reads the owner file and applies these rules:

- A claim of a live process of this host blocks.
- A claim of a dead process of this host is removed at once.
- A claim of another host blocks until it is older than
  `TAU_DEP_CLAIM_STALE`. Then the run removes it and prints:
  `dep_ensure: removed the stale producer claim <claim> of <host> <pid>, age <n>s, limit <n>s`
- A claim with no owner file yet counts as a claim of an unknown host.
- When the producer publishes the entry during the wait, the run uses it.

The run prints a note when the wait starts, and again each 30 seconds.

The claim folder must support hard links, because the owner file is a hard
link to a temporary file. When the link fails, the run stops with this error:

    dep_ensure: the claim folder <claim> does not support hard links, or the link failed: <text>

A full disk or a quota also makes the link fail. When the run cannot write
the temporary owner file, it stops with this error:

    dep_ensure: cannot write the claim owner file for <claim>

The claimed build uses the fixed staging folder `<id>.staging-claimed`. After
a take, the new owner builds in the same folder. Thus these rules guard it:

- The take of a stale claim holds the lock `<prefix>/store/<dep>/<id>.lock`.
- The publish holds the same lock. It reads the owner file under the lock,
  before it renames the staging folder.
- A run removes or publishes the staging folder only while the claim is its own.
- A run whose claim another run took publishes nothing. The staging folder
  stays for the new owner. A take before the publish gives this error:

      dep_ensure: another run took the producer claim <claim> during the build of <dep> <id>; nothing is published, and the staging folder stays for the new owner

  A take during the publish gives this error:

      tau-store: another run took the claim '<claim>', nothing is published

When another run took the new claim folder before the owner write, the run
does not stop. It prints a note and waits again.

When the wait passes `TAU_DEP_CLAIM_TIMEOUT`, the run stops with this error:

    dep_ensure: timed out after <n>s waiting for the producer claim <claim>; if that claim is stale, remove it with: rm -r <claim>

### CMake consumers of parser-sdk

A CMake consumer can resolve the SDK package through the parser driver:

```cmake
include("<parser>/cmake/tau-deps.cmake")
tau_deps_resolve_parser_sdk(PARSER_SDK_PREFIX
	UNICODE_VERSION 16.0.0
	LTO OFF
	LTO_FAT ON)
find_package(tauparser CONFIG REQUIRED
	PATHS "${PARSER_SDK_PREFIX}/cmake" NO_DEFAULT_PATH)
```

The call also resolves `unordered_dense` and `FTXUI`, and it appends the
FTXUI and SDK prefixes to `CMAKE_PREFIX_PATH` of the caller. The parser build
with `-DTAU_PARSER_DEPS_FROM_STORE=ON` resolves its store packages through the
same driver, `cmake/tau-deps.cmake`. The driver needs CMake 3.22.1.

- The store target comes from `TAU_DEPS_TARGET`, else from the configure.
- A gcc configure on Linux builds its packages with clang and clang++, and
  stops when clang is missing. gcc and clang share libstdc++, and parser-sdk
  holds fat LTO objects that gcc can link. So a gcc configure and a clang
  configure share one store package. tau-lang has the same rule.
- The flags of the configure, `CMAKE_<LANG>_FLAGS` and the release flags,
  then go to clang. The parser adds only flags that both compilers take. A
  gcc-only flag in `CMAKE_C_FLAGS` or `CMAKE_CXX_FLAGS` breaks the producer.
- The producers run with `TAU_BASH`, else with the bash of
  `cmake/parser-bash.cmake`. On Windows that is the bash of Git for Windows.
  `System32\bash.exe` is the WSL launcher, which cannot read Windows paths, so
  the driver stops when it finds only that one.
- `MSYS2_ARG_CONV_EXCL` and `MSYS2_ENV_CONV_EXCL` stop Git Bash from changing
  the flag arguments and the flag variables.

A cross build, for example a wasm build, generates parsers at build time. It
cannot run a tgf of its own target. `tau_deps_resolve_host_tgf` gives the path
of a tgf that runs on the build machine:

```cmake
include("<parser>/cmake/tau-deps.cmake")
tau_deps_resolve_host_tgf(TGF_EXECUTABLE
	PARSER_DIR "<parser>"
	UNICODE_VERSION 17.0.0)
```

The function runs the `parser-sdk` producer with `-DTAU_PARSER_PACKAGE=tgf`
and gives `<prefix>/bin/tgf` of that package (`tgf.exe` on a Windows host).

- Cross build: configure with the Emscripten toolchain, for example
  `cmake -S . -B build-wasm -DCMAKE_TOOLCHAIN_FILE=<emsdk>/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake`.
  The function builds the tgf package for the host target, for example
  `linux-x86_64`. The host compilers come from `HOST_C_COMPILER` and
  `HOST_CXX_COMPILER`, then from `TAU_HOST_C_COMPILER` and
  `TAU_HOST_CXX_COMPILER`, then from `clang` and `clang++` in `PATH`.
- Native build: configure with no toolchain file. The function builds the tgf
  package for the target of the configure, with the compilers of the configure.

The function stops with an error when the host has no store target, or when
the package has no tgf.

The SDK package holds the license file of each library that its libraries
compile in or link, in `share/licenses/<name>`: `parser-sdk` (the parser,
`LICENSE.md`), `unordered_dense`, `unicode_tables`, `boost` (with the net
library), and `boringssl` (with a TLS package). Each file keeps the name of
its source, for example `boost/LICENSE_1_0.txt`. For each library but the
parser, `share/doc/tauparser/<name>/LICENSE` holds the same file with the name
`LICENSE`. The two `boringssl` folders hold `LICENSE`, `fiat/LICENSE` and
`fiat/AUTHORS`. A build that takes a library from the system installs its
license file only when the system package has one.

The tgf package holds the files of the libraries that `tgf` and `tgf-connect`
link: `unordered_dense`, `unicode_tables`, `FTXUI`, and with serve or connect
`boost` and `boringssl`. When an outer project gives the BoringSSL targets,
the build takes `share/licenses/boringssl` next to their include folder. With
no such folder, it gives a status line and installs no BoringSSL license.

The parser-wasm package holds `licenses/<name>/` with the files of
`tauparser`, `unicode_tables`, `unordered_dense`, `FTXUI`, `xterm`,
`addon-fit`, `addon-webgl` and the emsdk libraries `emscripten`, `musl`,
`libcxx`, `libcxxabi`, `libunwind`, `compiler-rt` and `llvm-libc`. The folder
`tauparser` holds `LICENSE.md` and `NOTICE.txt` of the parser. The wasm
build writes the folder, and `dep-parser-wasm` copies it into the package
twice: as `licenses/` for the npm layout and as `share/licenses/` for a store
consumer.

## Parser packages

- Each parser package holds the license texts of the parser source in
  `<prefix>/share/licenses/<name>/`: `LICENSE.md` and `NOTICE.txt`. `<name>`
  is `parser-sdk`, `tgf` or `parser-wasm`. `NOTICE.txt` holds the texts of
  the software that the package includes, for example the Unicode tables. A
  consumer that copies only `share/licenses` keeps them.
- `scripts/dep/common/parser-licenses.sh` copies the texts. A missing text
  stops the producer. `dep-parser-sdk` and `dep-parser-wasm` record the hash
  of this file as `recipe_licenses_hash`. So a change of the file changes
  both ids, also when `-DTAU_PARSER_WASM_TREE` names another tree. A change of
  `NOTICE.txt` changes the tree hash of both producers.
- The test `parser_licenses` checks the copy, the ids and the `licenses/`
  folder of the wasm build with no compile and no network.

## Boost

- `dep-boost-headers` — produce the `boost_headers` package in the dependency
  store. The producer downloads the pinned Boost 1.86.0 release archive,
  verifies its SHA-256, and installs only the `boost/` headers and the
  upstream license as `<prefix>/include/boost/...` and
  `<prefix>/share/licenses/boost/LICENSE_1_0.txt`. Every target produces the
  same headers, so no compiler enters the package identity. The store name is
  `boost_headers`, because tau-lang owns the `boost` name.
- A store build resolves `boost_headers` at configure time when
  `TAU_PARSER_DEPS_FROM_STORE=ON` and `TAU_PARSER_BUILD_SERVE=ON`. Look up an
  existing package only with `-DTAU_DEP_MODE=consumer`. The cache variable
  `TAU_PARSER_BOOST_HEADERS_PREFIX` holds the resolved prefix.
- Outside the store, `TAU_BOOST_INCLUDE_DIR=<dir>` names the directory that
  holds `boost/`. With neither, configure falls back to a system Boost 1.86
  and fails with a fix when it finds none.

## BoringSSL

- `dep-boringssl` — produce the `boringssl` package in the dependency store.
  The producer builds the BoringSSL tag `0.20261105.0`, commit
  `3dc4b63808921e914a3fb1fa61869abc3938781b`, with CMake and Ninja. It builds
  only the static `crypto` and `ssl` libraries, and on wasm32-emscripten only
  `crypto`. `-DBORINGSSL_SOURCE=<checkout>` takes the commit from a local
  checkout and does not download it.
- The package holds `<prefix>/lib/libcrypto.a` and `<prefix>/lib/libssl.a`, or
  `crypto.lib` and `ssl.lib` with MSVC. It also holds the headers in
  `<prefix>/include/openssl/` and three license files: `LICENSE` and
  `fiat/LICENSE` and `fiat/AUTHORS` in `<prefix>/share/licenses/boringssl/`.
- Windows and wasm32-emscripten build with `-DOPENSSL_NO_ASM=1`, so no NASM is
  necessary. The build needs no Perl and no Go.
- The libraries hold no build path. GCC, Clang and emcc build with
  `-ffile-prefix-map` and `-g0`. For cl and clang-cl, `dep_scrub_baked_paths`
  masks the paths in the libraries.
- The store package `boringssl` gives the native net library, `tgf serve` and
  `tgf connect` the targets `OpenSSL::SSL` and `OpenSSL::Crypto`. A prefix that
  you give with `-DTAU_PARSER_BORINGSSL_PREFIX=<prefix>` stays. A native build of
  the net library, `tgf serve` or `tgf connect` with no BoringSSL package, or
  with a prefix that holds another package, fails at configure. An outer
  project can define `OpenSSL::SSL` or `OpenSSL::Crypto` before the parser.
  Then the configure fails when no include folder of the target holds
  `openssl/is_boringssl.h`. For `OpenSSL::SSL`, the include folders of
  `OpenSSL::Crypto` count too. The installed `tauparserConfig.cmake` does the
  same check, so `find_package(tauparser)` fails after such an outer target.
- The MinGW link adds `Threads::Threads`, because BoringSSL uses pthreads on
  MinGW.

## Parser SDK

`./dev dep-parser-sdk` builds two packages and caches them in the local
store. They share the recipe `scripts/dep/common/parser-sdk.sh`, because
they share the parser source tree and the identity of that tree.

- `sdk` is the parser SDK. It holds the headers, `libtauparser.a`,
  `libtauparser_net.a`, BoringSSL, `tauparserConfig.cmake` and the package
  that it exports. The build sets `TAU_PARSER_INSTALL=ON` and does not build
  tgf.
- `tgf` holds only the host tgf tool, `bin/tgf`. A target build uses this
  package, so it never compiles tgf itself. The key is the host triple and the
  parser identity.

```
./dev dep-parser-sdk -DTAU_PARSER_PACKAGE=sdk -DTAU_BUILD_JOBS=5
./dev dep-parser-sdk -DTAU_PARSER_PACKAGE=sdk -DTAU_PARSER_LTO=ON -DTAU_BUILD_JOBS=5
./dev dep-parser-sdk -DTAU_PARSER_PACKAGE=sdk -DTAU_PARSER_LTO=ON \
    -DTAU_PARSER_LTO_FAT=OFF -DTAU_BUILD_JOBS=5
./dev dep-parser-sdk -DTAU_PARSER_PACKAGE=tgf -DTAU_BUILD_JOBS=5
./dev dep-parser-sdk -DTAU_PARSER_PACKAGE=sdk -DTAU_DEP_MODE=consumer
```

With `-DTAU_PARSER_LTO=ON`, the archives have fat LTO objects
(`-ffat-lto-objects`) by default. So a consumer that does not link with
`-flto` can still link the archive. `-DTAU_PARSER_LTO_FAT=OFF` makes thin
objects.

The source is the local parser tree. So the identity records the source
commit and a content hash of the tree. Changes that are not committed go into
the tree hash. The recipe does not read the Tau commit, the Tau tree or
`TAU_BAS`. The tree hash does not include the `CCACHE_DIR` folder and the
`CCACHE_LOGFILE` file when they are in the tree, because each compile
changes them.

The producer of the `tgf` package compiles with its staging folder as the
ccache base folder (`CCACHE_BASEDIR`). The staging folder name holds the
identity, so the base folder makes the compile commands of each identity
equal. Then ccache reuses the objects of an earlier commit. The producer of
the `parser-sdk` package compiles with no base folder. A base folder changes
the `__FILE__` strings of the Boost headers in the net archive. Both values
replace the `CCACHE_BASEDIR` of the caller only for the producer build.

In `.github/workflows/test-release.yml`, the job `Windows x86_64 · host tgf`
builds the `tgf` package of the cl test job and publishes it. It runs only
when the guard allows a publish, because a test job reads only the remote
store. The test job does not wait for it. Near the end of the build, the
target `tau_test_host_tgf` takes the package from the remote store. When the
package is not there, the target builds it. So the job has
`continue-on-error: true`, and its failure does not fail the run. Both jobs
run `tests/tau-deps-host-tgf-self-check.cmake` in the same compiler
environment. They give the arguments that move the id in the same way, so
both compute the same id. The compiler path and the launcher can differ,
because the id does not hold them.
`tests/release-workflow-self-check.sh host-tgf` checks this.

The flags of a caller (`-DTAU_DEP_CFLAGS`, `-DTAU_DEP_CXXFLAGS`) hold its
release flags. So the producer clears `CMAKE_<LANG>_FLAGS_RELEASE`, and each
flag comes one time. With cl and clang-cl, the producer then gets the compile
commands of the outer build. With no flags, the CMake release flags stay.

## doctest

- `dep-doctest` — produce the `doctest` package in the dependency store. The
  producer downloads `doctest/doctest.h` and `LICENSE.txt` of the doctest
  release tag v2.4.11 and checks the SHA-256 of each. A wrong SHA-256 stops
  the producer with an error that gives the expected and the actual value.
  The package holds `<prefix>/include/doctest/doctest.h` and
  `<prefix>/share/licenses/doctest/LICENSE.txt`. Every target produces the
  same bytes, so no compiler enters the package identity.
- The manifest `manifest.json` beside the prefix has the fields
  `version=2.4.11`, `sha256` (the SHA-256 of the header) and `license_sha256`.
- The parser tests resolve the package at each configure, with or without
  `TAU_PARSER_DEPS_FROM_STORE`. The cache variable `TAU_PARSER_DOCTEST_PREFIX`
  holds the resolved prefix. The test sources include
  `<doctest/doctest.h>` through `tests/quiet_doctest.h`.
- A CMake consumer resolves the package through the parser driver:

```cmake
include("<parser>/cmake/tau-deps.cmake")
tau_deps_producer_script(DOCTEST_SCRIPT "<parser>" doctest)
tau_deps_ensure_prefix(doctest "${DOCTEST_SCRIPT}" DOCTEST_PREFIX)
target_include_directories(<target> SYSTEM PRIVATE "${DOCTEST_PREFIX}/include")
```

## Editor extension

- `vscode-syntax-highlighting` builds the extension in `editors/vscode`.
- `vscode-package` builds the TGF extension and writes `build/packages/tgf-<version>.vsix`.

See the [extension install instructions](../editors/vscode/README.md).

## Emscripten

- `dep-emsdk` — download and install emsdk into `<TAU_SHARED_PREFIX>/emsdk`,
  i.e. `~/.tau/emsdk` by default; relocate with `-DTAU_SHARED_PREFIX=<prefix>`
  or the `TAU_SHARED_PREFIX` environment variable. Requires `unzip`.
  It installs one pinned Emscripten version, `EMSDK_VERSION` in
  `scripts/dep-emsdk.sh`. It skips the download when that version is
  installed. When another version is installed, it shows the two versions.
  On a terminal, it asks before it installs the pinned version. With no
  terminal, it stops with an error.
  To update Emscripten, change `EMSDK_VERSION` to a tag of emsdk.
- `dep-chrome` — install Chrome for Testing into `<TAU_SHARED_PREFIX>/chrome`
  through `@puppeteer/browsers`. The browser tests need it. Skips the install
  when the pinned `CHROME_TAG` build already exists.
- Presets: `./dev preset release-wasm` (Release, `build/release-wasm`) and
  `./dev preset debug-wasm` (`build/debug-wasm`). Each places
  `tauparser.html` / `tauparser.node.js` beside the built `tauparser.js`.
  `./dev preset <x> run` of a test preset builds `tgf.js` in
  `build/release-wasm` first when that tree is configured, for the wasm
  parity tests of every build type. Configure that tree once with
  `./dev preset release-wasm`.
- `EMSCRIPTEN_DIR` is not set by the preset; it defaults to
  `<TAU_SHARED_PREFIX>/emsdk/upstream/emscripten` (same resolution as
  `dep-emsdk`: `-DTAU_SHARED_PREFIX=`, else `$TAU_SHARED_PREFIX`, else
  `~/.tau`). Override with `-DEMSCRIPTEN_DIR=<dir>`.
- `tgf-wasm [serve]` — build the browser REPL page with the
  `release-wasm-tests-browser` preset. `serve` then starts the page server.
- `tgf-node [grammar.tgf]` — run the WebAssembly tgf REPL in the terminal
  through Node.js. Builds it with `release-wasm-tgf` when it is missing.
- `tgf-serve [PORT]` — serve the built page from `build/release-wasm/js/tgf`
  with the COOP and COEP headers. Default port 8088.

## TGF

- `tgf` — legacy release build + `-DTAU_PARSER_BUILD_TGF=ON`
- Preset: `release-tgf` / `debug-tgf`, or `./dev preset release-tgf run -- …`
- Clang: `release-tgf-clang` / `debug-tgf-clang`, or `./dev preset release-tgf-clang run -- --help`

## Specialize

`specialize <FILE.tgf> [<BUILD_TYPE>] [<CMAKE_OPTIONS>]` — build a grammar-baked
REPL binary from a `.tgf` file.

```bash
./dev specialize tests/fixtures/tiny.tgf
# → build/release/tiny_grammar

./dev specialize tests/fixtures/tau.tgf Debug
# → build/debug/tau_grammar
```

The resulting executable behaves like `tgf <file>.tgf` (same REPL, same
`parse`/`grammar`/`get`/`set`/… commands), but the parser is generated and
compiled in: no `.tgf` or `.generated.h` is needed at runtime. `load` and
`reload` print a "not available" message in a specialized binary.

| Item | Default | Override |
|------|---------|----------|
| Output name | `<basename>_grammar` | (not exposed in script) |
| Build type | `Release` | first positional: `Debug`, `RelWithDebInfo`, … |
| Build dir | `build/release` (preset layout) | follows the build type |
| Library kind | static (`-DTAU_PARSER_BUILD_STATIC_LIBRARY=ON`) | give `-DTAU_PARSER_BUILD_HEADER_ONLY`, `_STATIC_LIBRARY` or `_SHARED_LIBRARY` |

Mechanism: the script invokes the main CMake build with
`-DTAU_PARSER_SPECIALIZE=<absolute-path>` and the `*_grammar` target;
[`cmake/specialize.cmake`](../cmake/specialize.cmake) runs `tgf <file>.tgf gen`
at build time and emits an executable from
[`cmake/specialize/specialized_main.cpp.in`](../cmake/specialize/specialized_main.cpp.in).

In a static or shared build the generator writes the grammar table into
its own `.generated.cpp`. That file builds with the data options
(`-O0 -fno-lto`), as the tables of the built-in grammars do. A header-only
build compiles the table inline in `main.cpp` with the full optimization,
which takes long for a big grammar.

The configure writes `TAU_PARSER_SPECIALIZE` and the library kind into the
cache of the build directory. A `./dev preset` run configures fresh and
clears both. A build with `--keep-cache` keeps them.

The `gen` run also writes the texts of the grammar and of its used files
(`--source-data`), and the binary embeds them. Its depfile (`--depfile`) names
each used file, so a change of the `.tgf` file or of a used file runs `gen`
again on the next build, with no reconfigure.

Re-running `./dev specialize bar.tgf` replaces the active CMake target;
previously built `*_grammar` executables remain in the build tree until
`./dev clean`.

## Stacked branches in CI

A stack is a chain of `feature/**` or `issue/**` branches. Each branch
contains the branch below it. The push that creates a branch always runs the
tests of `.github/workflows/test-release.yml`, at each place in the stack. The
later pushes run them too, until one run of the branch ended a test job with a
result. After that, only the top branch of the stack runs them. A lower branch
shows skipped jobs, and GitHub counts a skipped job as a success.

The guard job runs `ci-stack-position.sh` after a push to `feature/**` or
`issue/**`. The guard sets `lower` to `true` only when all of these are true:

- The push did not create the branch. The field `created` of the push event
  tells it. A missing value lets the tests run.
- Another branch of the push list contains the pushed commit.
- The tip of that branch is another commit. Two names of the same commit
  both run the tests.
- `test-release.yml` has a push run for that tip, and the run waits, runs or
  ended with a result. A cancelled run does not count.
- The own branch has an earlier push run or run by hand of `test-release.yml`
  that ran tests: the run ended with success or failure, and a test job in it
  did too. A test job has a name with ` tests` at its end or before ` (`. A
  cancelled run, a run that failed before its tests, a run that skipped them
  and a run of the pushed commit do not count.
- GitHub made that earlier run after the last creation of the own branch, and
  after the last close of a pull request of the own branch. A merged pull
  request is closed too. A run in the same second does not count. So the
  second use of a branch name starts with no earlier run.

Each question uses the GitHub API. The token of a workflow has an hourly limit
of 1,000 calls for the whole repository, and one push can start the lookup for
each branch of a long stack at once. So one lookup makes 8 calls at most:

- One call lists the newest 100 runs of the own branch. When no run in it can
  count, the tests start with no wait.
- One call in each round of the wait asks for the run of one branch above. The
  first round asks for the top of the stack. Each later round asks for the
  next branch below it, and after the last branch for the top again.
- When a run above exists, one call reads the jobs of an earlier run, for 2
  runs at most. The longest run comes first, because a run that skipped its
  tests is short. A run past this limit does not count, so the tests run.
- After the first earlier run with tests, one call lists the creations of the
  branch, and one call lists its closed pull requests.

The guard reads the permission of the pusher after the lookup. This is one
more call, and a lower branch does not make it. At the hourly limit, GitHub
refuses each call. That is a fault, so the tests run. The guard then cannot
read the permission, so that run publishes no store package.

The run above can start later than the lookup, so the lookup asks again after
40 seconds and after 2 minutes. Then the tests run. No new question starts
after 3 minutes. A call that hangs can last until the timeout of the step,
which is 5 minutes. A failed fetch, a failed, empty or unknown answer of
GitHub and the timeout of the step also let the tests run.

The push event names no pull request, so the rule looks at the branch. A pull
request that opens with no new push starts no tests. It shows the last push
run of its branch, also when that run skipped the tests.

The stack lookup runs only for a push. A push to `master`, `devel` or `devel-*` never
starts it. A run by hand never skips. A pull request run of a branch of
this repository in the push list skips all its jobs, because a push run tests
the commit. One push can move the head and the base of a pull request, and
GitHub then starts two such runs at once. So such a run gets its own
concurrency group with its run id, and one run does not cancel the other.
Each other run uses the group of its ref, and a newer run cancels it. The
jobs that need the guard have the
condition `lower != 'true'`. A job can add a part with `&&`, for example
`Windows x86_64 · host tgf`, which also needs the publish permission. The
other jobs need one of them, so they skip too.

`.github/workflows/closed-pr-base-tests.yml` runs when a pull request of a
stack closes with no merge. When the newest run of its base branch skipped
the tests, it starts the tests of that branch. It reads the newest run only,
and does nothing for a fork. The event is `pull_request`, so GitHub reads this
workflow from the pull request, and it works before it is on the default
branch. The script comes from the base branch. The workflow file comes from
the pull request. When the base branch has no `ci-stack-position.sh`, the job
starts the tests of the base branch. When the base branch is gone, the job
ends with a notice and with success, because no commit of it remains to test.
The job looks for the base branch with `gh api` and the token of the job, so
the lookup also works in a private repository. Only an answer that lists no
branch of that exact name counts as gone. Each fault of the lookup, also an
HTTP 404, lets the job go on. Then the checkout of the base works or fails.

In these cases a lower commit stays with no test, and a person starts the
tests by hand:

- The pull request above has a merge conflict when it closes. GitHub starts
  no `pull_request` run for such a pull request, so the closed PR workflow
  does not run.
- A new push to the branch above drops the lower commit.
- A person cancels the run above.
- The run above failed before its tests, for example in the guard or in an
  environment job. It still counts, so the lower branch skips. The pull
  request of the branch above shows the failure. The lower commit gets a test
  only with the next push above or with a run by hand.
- The run above skipped too, and the run of the branch above it stops as in
  the cases above.

To start the tests of a branch, open Actions, select Test Release, click
Run workflow and select the branch. Or run
`gh workflow run test-release.yml --ref <branch>`. The run is a run by hand,
so it never skips. Its checks belong to the tip commit of the branch, so the
pull request of the branch shows them. Do not use "Re-run all jobs" on a
lower run: the rerun is a push run again, so it skips again.

The nightly packages a commit only when the newest completed Test Release run
of that commit that ran its tests passed. Only a push run and a run by hand
count. A pull request run can test another tree, so it does not count. A run
that skipped its tests does not count. A cancelled run stops the nightly. The
nightly stops when no such run exists, and on each fault.

- `ci-stack-position.sh` — the lookup of the guard. It reads
  `GITHUB_EVENT_NAME`, `GITHUB_REF`, `GITHUB_SHA`, `GITHUB_REPOSITORY` and
  `GITHUB_OUTPUT`. `CI_STACK_WORKFLOW` (default `test-release.yml`),
  `CI_STACK_REMOTE` (default `origin`), `CI_STACK_WAIT` (default 120 s) and
  `CI_STACK_PAUSE` (default 40 s) set the workflow, the remote, the wait and
  its first pause. Each later pause is two times the one before, up to the end
  of the wait.
  `CI_STACK_CREATED` holds the field `created` of the push event, and only
  `false` allows a skip. `CI_STACK_LIMIT` (default 180 s) ends the questions,
  and `CI_STACK_JOB_CALLS` (default 2) limits the job lists of earlier runs.
- `ci-stack-position.sh closed` — the mode of the closed pull request. It
  reads the base branch from `CI_STACK_BASE`.
- `ci-stack-position.sh tested` — the test gate of
  `.github/workflows/nightly-packages.yml`. It reads the commit from
  `CI_STACK_SHA` and exits 0 only when that commit has a passed run that ran
  its tests.

`tests/ci-stack-position-self-check.sh` checks the rule with local
repositories and a fake `gh`. The fake `gh` holds answers in the form of the
API and applies the real `--jq` text with `jq`. With `jq`, the self-check runs
again with a `jq` that writes CRLF, as a native `jq` under Git Bash does.
Without `jq`, it prints fixed lines, and the self-check says so. It also
checks that each job of `test-release.yml` skips on a lower branch, the
closed PR workflow, and the test gate of the nightly. It compares the name of
each job with its step `Build and test`, so a new kind of job name fails it.
It also counts the calls of one lookup, so a change that adds a call fails it.

## The script tests of Windows

Two jobs of `test-release.yml` run the tests of each Windows cl build:

| x86_64 job | arm64 job | Tests |
|---|---|---|
| `Windows x86_64 · tests (scripts)` | `Windows arm64 · tests (scripts)` | each test with the ctest label `script_job` |
| `Windows x86_64 · tests (cl)` | `Windows arm64 · tests (cl)` | each other test |

The tests with the label take long and need no output of the main build. They
are scripts for the store, the dependencies, the presets and the CI. On arm64,
`sdk_consumer_no_net` also has the label, because it builds its own library.
On x86_64, that test reuses the objects of the main build, so it has no label
and stays in the cl job. The option `TAU_PARSER_TEST_SDK_MEASURE` decides this.

A script job only configures the preset, then it runs `ctest -L script_job`.
Both jobs of a pair configure with the same options and start after the
environment job of their architecture. Only `TAU_PARSER_TEST_SDK_MAIN_SETTINGS`
can differ, because it changes no test list. Each other job runs all tests.

Each script job has its own compiler cache. It reads the store entry of its
runner and never saves one. It ends first, so its entry would hold no package
of the other jobs.

A new test has no label, so it runs in the cl job. To add a test to the group:

1. Make sure that the test reads no target and no generated file of the build.
   It can read the source tree, the configure results and its own work folder.
2. Add its name to a call of `tau_set_script_job_tests` in
   `tests/CMakeLists.txt`, after its `add_test`. The workflow needs no change.
3. Configure, then run `ctest -N -L script_job` in the build folder. The list
   must hold the test.

The test `test_workflow_script_job` runs
`tests/release-workflow-self-check.sh script-job <ctest> <build folder>`. It
checks for each architecture that each test runs in exactly one of the two
jobs, and that both jobs have the same setup and the same options. It also
checks that the group is not empty, that no condition can skip the tests of
the two jobs, and that no new job selects or excludes tests.

## Testing

- `test-with-tau` — clone `tau-lang`, build against current parser, run its tests

## Python test modules

The schema checks and the REPL tests import `jsonschema`, `pexpect` and
`pyte` from `tests/requirements.txt`. When the configure interpreter cannot
import them, the test configure runs `dep-test-python`. That script uses `uv`
to make a Python 3.12 venv in
`<TAU_SHARED_PREFIX>/parser-test-python/<hash>`, and the tests run with it.
The hash comes from `tests/requirements.txt`, so a changed pin makes a new
venv. When the venv cannot be made, for example without `uv` or without the
network, the configure warns and does not build the REPL and schema tests.
`-DTAU_PARSER_TEST_PYTHON_REQUIRED=ON` makes this a configure error. The CI
test jobs set it.

- `dep-test-python` — make the test venv, or print it when it exists. The
  last line is `test python: <interpreter>`.
