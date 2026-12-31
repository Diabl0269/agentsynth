# Local CI and Git Hooks

`scripts/ci-local.sh` is the single source of truth for "what CI will check, run locally". It is
what the pre-push hook runs, and what a developer runs by hand to get the same signal without
waiting on a CI round-trip. It reproduces [`ci-pipeline.md`](ci-pipeline.md)'s `Lint` job plus this
machine's platform build-and-test job.

```bash
bash scripts/ci-local.sh                # run every check
bash scripts/ci-local.sh --open         # ...then `open` the built app bundle on macOS
bash scripts/ci-local.sh --skip-tests   # skip the Tests suite for a faster local loop
bash scripts/ci-local.sh --help         # usage
```

A gate skips what has not changed, never what might have: see [What a gate skips](#what-a-gate-skips).

## What it does, in order

Fast checks first, so a lint failure does not wait on a full build.

1. `clang-format --dry-run --Werror` over `Source/` `Tests/` `Tools/` — the Lint job's "Check
   Formatting" step, exactly. **Check-only, never `-i`** — a violation fails loudly instead of being
   silently rewritten.
2. `bash scripts/utf8-literal-check.sh` against the real tree — the Lint job's "Check for un-decoded
   UTF-8 escapes" step, run directly rather than only via its unit test.
3. `bash scripts/check-file-sizes.sh` against the real tree — see
   [`file-size-guard.md`](file-size-guard.md).
3a. `bash scripts/check-unity-clashes.sh` against the real tree: a name declared in an anonymous namespace in
   two sources of one Windows unity group (see [`ci-pipeline.md`](ci-pipeline.md), "Unity groups on Windows").
3b. `bash scripts/ci-cache-budget.sh` against the real `ci.yml`/`build-artifacts.yml` — the Lint
   job's "Check CI cache budget" step (FRO341): sums one cache generation's worth of configured
   `ccache` `max_size` values plus a `build/_deps` allowance and fails over an 8 GiB budget — see
   [`ci-caching.md`](ci-caching.md).
4. `bash scripts/check-function-sizes.sh` against the real tree — see
   [`function-size-guard.md`](function-size-guard.md).
5. `bash scripts/check-header-comments.sh` against the real tree — see
   [`header-comment-guard.md`](header-comment-guard.md).
5b. `bash scripts/check-comment-provenance.sh` against the real tree — see
   [`comment-provenance-guard.md`](comment-provenance-guard.md).
5c. `bash scripts/check-fixed-waits.sh` against the real tree — tests that pump the message loop for a
   fixed time and then assert; see [`testing.md`](testing.md#waiting-for-async-work).
5c2. `bash scripts/check-block-loops.sh` against the real tree: DSP tests that step a signal in whole
   blocks without clamping the last one; see [`testing.md`](testing.md#block-loops).
5c3. `bash scripts/check-child-mouse-listeners.sh` against the real tree: a mouse handler that reads a
   child's event in a class never added as its listener; see
   [`testing.md`](testing.md#child-mouse-listeners).
5d. `bash scripts/check-header-reach.sh` against the real tree — how many `.cpp` files reach each
   header; see [Header reach guard](#header-reach-guard) below.
5e. The four whole-tree ratchets (file sizes, function sizes, header comments, header reach) again on a
   **trial merge with `origin/main`**, because CI tests the branch merged into the newest main: main
   grows, so a ratchet that passes on the branch alone can fail there. See
   [Trial merge](#trial-merge-with-originmain) below.
6. `bash scripts/check-docs.sh` against the real tree — see [`docs-guard.md`](docs-guard.md).
6b. Four small tree guards, also in the `Docs` workflow job and the pre-commit hook: `scripts/check-doc-paths.sh` (every test-file and script path named in docs, `CLAUDE.md` files and `Source/`, `Tests/`, `Tools/` comments exists; deliberate exceptions in `scripts/doc-paths-allowlist.txt` with a reason), `scripts/check-tests-in-cmake.sh` (every `Tests/**/*Tests.cpp` is named in a CMake list, because a file in none is never built), `scripts/check-timer-gates.sh` (a `Source/UI` file that starts a timer also stops it or checks `isShowing()` / `isScrolledOutOfView`; strict ratchet baseline `scripts/timer-gates-baseline.txt`) and `scripts/check-portable-env.sh` (`setenv()` / `unsetenv()` only in `Tests/TestEnv.h`, because MSVC has neither and only the remote Windows build would say so). Each has a `scripts/tests/*.test.sh`. There is no dead-member guard: no C++ check finds an unused member cheaply without false positives (virtuals, templates, macros, test-only seams), so dead members are found by reading `git grep -nw`.
7. Every `scripts/tests/*.test.sh`, globbed, so a newly added one is picked up automatically without
   editing this script. A test that checks a script against fixtures reruns only when it, a file it
   names, or what those name changed since it last passed (see
   [What a gate skips](#what-a-gate-skips)); the ones that scan the real tree below run every time. `check-nonascii-literals.test.sh`'s last case scans the real `Source/` tree
   itself, so this also covers the Lint job's
   [ASCII-literal gate](ascii-literal-guard.md) on live code, not just the checker's fixtures.
   `no-pipe-into-grep-q.test.sh` scans `scripts/` for `echo`/`printf` piped into `grep -q` in a script
   that sets `pipefail`: grep exits at its first match, the writer dies of SIGPIPE, and pipefail turns the
   match into a failure only on a busy machine, so script tests pass text to grep as a here-string
   (`grep -qF "text" <<<"$output"`).
   `no-bare-array-expansion.test.sh` scans `scripts/` for a bare `"${NAME[@]}"` in a script that sets `-u`: bash 3.2 (macOS `/bin/bash`) treats an empty array as unbound there, so scripts write `${NAME[@]+"${NAME[@]}"}`.
   `check-ui-caps.test.sh` likewise scans `Source/UI/` for all-caps UI text
   ([rule](accessibility.md#no-all-caps-ui-text)) and for the default theme's accent and text colours
   written as literals outside `Source/UI/Theme/` ([rule](../layout/theming.md#themed-widgets)).
   `check-wording.test.sh` plants a hard-coded tooltip or choice beside a vocabulary header (`Source/**/*Words.h`) and
   a retired casual phrase, and scans the real tree: `scripts/check-wording.sh` fails a tooltip or choice written as a
   string literal in a file that includes a vocabulary header (`// wording-ok: <reason>` opts a line out; the files that
   still hold one are in `scripts/wording-informal-baseline.txt`, a ratchet that only shrinks) and any phrase listed in
   `scripts/wording-informal-phrases.txt` inside a literal under `Source/`.
8. Configure `build-ci-local/` with `-DCMAKE_BUILD_TYPE=Release -DENABLE_TESTS=ON
   -DENABLE_AI_HARNESS=ON` and build with a plain
   `cmake --build` — every target those jobs build (`Core`, `AppUI`, `AgentSynth`,
   `AgentSynthPlugin`, `Tests`), the same way a missing `CMakeLists.txt` entry shows up in CI.
   ccache and Ninja are picked up automatically when installed (the `find_program(CCACHE_PROGRAM
   ccache)` block at the top of `CMakeLists.txt`), so a second run is an incremental rebuild, not a
   cold one. On the **first** configure only, and only when this checkout is a git worktree, it also
   reuses the main checkout's already-fetched dependency sources — see
   [Worktree dependency-source reuse](#worktree-dependency-source-reuse) below.
8b. Configure a scratch `build-ci-local-ci-flags/` with CI's own macOS/Windows flags (`-DAGENTSYNTH_PCH=ON`
   and the explicit ccache compiler launchers, with the ccache `base_dir` cleared because `cmake/Pch.cmake` refuses
   a precompiled header beside one) and build nothing. The build above configures the way a developer does, so a
   configure problem that only CI's flags hit (JUCE 9's `juceaide` bootstrap choking on the list-valued launcher)
   went green here and red on all three CI jobs. It reuses the dependency sources the build above fetched, so it
   adds about 25 s warm. `scripts/tests/ci-local-ci-flags.test.sh` fails when `ci.yml`'s macOS configure gains a
   `-D` flag this step lacks.
9. Dev-sign the built app bundle (macOS only): `bash scripts/dev-sign-app.sh "$APP_PATH"`. Not a CI
   check — it runs only locally, after the build and before the test suite, so a signing failure
   surfaces early rather than after a multi-minute test run. Right after it (full gate, with an app bundle)
   `bash scripts/check-starter-pack.sh "$APP_PATH"` checks the bundle carries the starter sound pack, complete and
   within its size budget ([distribution](distribution.md#what-ships-inside-the-app)).
10. Run the full suite: `build-ci-local/Tests/Tests --gtest_brief=1` (only failures and the summary print), behind the shared test lock described in
   [Running suites in parallel](#running-suites-in-parallel) below. Skippable with `--skip-tests`
   (default off — the pre-push hook and CI both expect the full suite) for a faster local loop;
   every earlier step, including dev-signing, still runs, so a `--skip-tests` rebuild keeps the
   same TCC identity for a live or manual app run. The suite's native windows and dialogs are invisible,
   click-through and never take focus (macOS), so you can keep using the machine; set
   `AGENTSYNTH_TESTS_VISIBLE=1` to see them ([`test-mode.md`](test-mode.md#hidden-windows)).

On success it prints the path to the built `Agent Synth.app` bundle under `build-ci-local/`, found
the same way the release workflow locates it for packaging, so a green terminal is not the only
thing you are left with — you can open and try the real app. `--open` does that automatically
(macOS only; a no-op notice elsewhere, since the flag also has to be safe to leave on in a
headless run).

## Header reach guard

`scripts/check-header-reach.sh` counts, for every header under `Source/`, how many `.cpp` files in
`Source/` and `Tests/` include it, directly or through other headers. Editing a header that reaches
a thousand files recompiles a thousand files, which is what turns a small change into a 30-minute CI
run. It reads the `#include` lines (no build, about two seconds), resolving each include next to the
including file and then under `Source/`, as the build does; JUCE and system headers are ignored.

Headers reached by more than 100 files are listed in `scripts/header-reach-baseline.txt` at their
current count, plus the total number of `.cpp` files at that time. As the tree gains `.cpp` files every
header's reach grows with it, so each entry is scaled by the tree's growth first. The check fails
when a listed header grows past that scaled count by more than 5 files or 3%, whichever is more, and when any header not listed passes 100. The failure names the header, old and new count,
and the files that include it directly, widest first; the fix is usually to forward-declare, or to
include the header only in the `.cpp` that uses it.

A ratchet stops growth. It does not shrink anything: the listed headers stay as wide as they are
until someone cuts their reach. When you do, run `bash scripts/check-header-reach.sh --update` to
tighten the entries: it lowers what fell, drops what is under the cap and leaves what rose, saying
how many (`--allow-raise` is the reviewed exception for raising or adding an entry). `--list [N]`
prints the widest headers. The count is a little higher than the number of object files a build
recompiles (about 2% on `Source/`), and `scripts/tests/check-header-reach.test.sh` covers the checker.

## Trial merge with `origin/main`

`scripts/lib/trial-merge.sh` builds the tree CI would test (the branch merged into `origin/main`) in a
scratch git repo, with no change to the working tree, the index or the shared object store, and the gate
runs the four ratchet guards there. A branch that is not behind main skips it. A refresh of `origin/main`
is best effort (about 15 s of network stall at most); a gate in the sandbox or offline uses the copy it has.
A branch that conflicts with `origin/main` fails the gate (CI could not merge it either): rebase first. If
the merge itself cannot be built the step warns and is skipped; it never fails the gate on its own
trouble. `scripts/tests/trial-merge.test.sh` covers it. `--fast` skips it.

## Deliberately not reproduced

All covered elsewhere: the Ubuntu coverage gate (`bash scripts/coverage.sh`, a separate opt-in —
see [`testing.md`](testing.md)), the label-gated ASAN, TSAN and RTSAN jobs (`run-asan`, `run-tsan`, `run-rtsan`: opt-in per PR, not something to run on
every push), and actual cross-platform compilation — this only exercises the toolchain installed on
the machine it runs on, so Linux and Windows failures still need CI or a VM.


## Git hooks

Hooks are **not** auto-installed. Install once per clone:

```bash
bash scripts/install-hooks.sh
```

Two hooks are registered:

- **pre-commit** (`scripts/pre-commit-lint.sh`): runs `clang-format --dry-run --Werror` on staged
  `Source/` and `Tests/` C/C++ files (skipped entirely when no C++ is staged), then the
  [file-size](file-size-guard.md), [function-size](function-size-guard.md),
  [header-comment](header-comment-guard.md), [comment-provenance](comment-provenance-guard.md), [fixed-wait](testing.md#waiting-for-async-work) and
  [docs](docs-guard.md) guards against the whole tree, unconditionally, for any commit with staged
  changes. Those six scan the whole tree in about a
  second each, so there is no benefit to staged-file scoping them the way there is for
  clang-format. Fast; mirrors the CI Lint job. It also warns if the local `clang-format` version
  differs from the pin in `.clang-format-version`.
- **pre-push** (`scripts/ci-local.sh`): the full local CI reproduction above. The first push
  configures the `build-ci-local/` directory; subsequent pushes are fast incremental rebuilds
  (ccache and Ninja are picked up automatically when installed).

The generated `pre-push` hook is a static file, so a clone whose hooks predate a change to what
pre-push runs keeps pointing at the old script — re-run `bash scripts/install-hooks.sh` after
pulling one.

Bypass a single invocation with `--no-verify`:

```bash
git commit --no-verify
git push --no-verify
```

Run either by hand at any time:

```bash
bash scripts/pre-commit-lint.sh  # lint staged files
bash scripts/ci-local.sh         # everything the pre-push hook runs
```

## clang-format is pinned

clang-format is pinned via the PyPI `clang-format` wheel to the version recorded in
`.clang-format-version`. CI installs that exact version with `pip install "clang-format==$(cat
.clang-format-version)"` after `actions/setup-python`, so CI and the local hooks run the identical
binary. Install or update locally with the same command:

```bash
pip install "clang-format==$(cat .clang-format-version)"
```

The pip user install (`~/Library/Python/<ver>/bin`) is often not on `PATH` in agent shells. The gate and the
pre-commit hook source `scripts/lib/find-clang-format.sh`, which puts the first user bin directory holding the
pinned version on `PATH` when the one found is missing or a different version; with none found, the install hint
above is the failure. `scripts/tests/find-clang-format.test.sh` covers it.

**Why pin it.** Different clang-format releases format the same file differently, which produces
"the hook passes locally but CI fails" drift that has nothing to do with the change under review.

## Worktree dependency-source reuse

A freshly created `git worktree add` checkout starts with no `build-ci-local/` at all, so its first
configure has nothing in `build-ci-local/_deps` and FetchContent re-downloads JUCE (~600 MB),
GoogleTest, Sparkle and Signalsmith from scratch — even though the main checkout sitting right next to it already
has those exact sources on disk.

**Why this is worth automating.** Measured on the machine that fixed it: **4m 12.7s** for a cold
configure (no ninja installed, so the default Makefiles generator) down to **32.0s** reusing the
main checkout's sources. The gap depends heavily on network conditions to GitHub, which is why the
two numbers differ so much; unfixed, it repeats on every new worktree.

`scripts/ci-local.sh` avoids the re-fetch on the **first** configure of a worktree. Once
`build-ci-local/CMakeCache.txt` exists, later configures are already fast, so this never applies
again. The logic lives in `scripts/lib/deps-reuse.sh` — sourced by `ci-local.sh`, unit-tested
directly by `scripts/tests/ci-local-deps-reuse.test.sh` against fixture directory trees, with no
cmake, no compiler and no real worktree needed:

- Detects a worktree via `git rev-parse --git-common-dir` pointing outside the checkout itself (a
  plain checkout's common dir resolves back to its own `.git`).
- **Only** reuses when `cmake/DependencyVersions.cmake` is byte-identical between the worktree and
  the main checkout — a pin bump made in the worktree (not yet merged to `main`) must never silently
  build against the main checkout's OLD sources.
- Passes `-DFETCHCONTENT_SOURCE_DIR_JUCE` / `_GOOGLETEST` / `_SPARKLE` / `_SIGNALSMITH_STRETCH` /
  `_SIGNALSMITH_LINEAR` pointing at `<main checkout>/build-ci-local/_deps/<lowercase name>-src` for whichever of those the main
  checkout has already fetched. Partial reuse is fine — a source CMake still fetches on either side
  is fetched normally.
- A cached `FETCHCONTENT_SOURCE_DIR_*` whose folder is gone (it pointed into a removed checkout) is dropped
  before the next configure, so the build fetches that source itself instead of failing.
- JUCE is reused only when every `cmake/patches/*.patch` of the worktree is already applied to the main
  checkout's copy (`git apply --check --reverse`): a reused source dir skips FetchContent's patch step, so an
  unpatched copy would build without the patch ([`juce-patches.md`](juce-patches.md)). The other sources are
  still reused and the one-line message says JUCE was skipped.
- A cached `CMAKE_OSX_SYSROOT` whose folder is gone (an Xcode update removes the versioned SDK) drops the
  configure state of that build folder, keeping fetched sources (`scripts/lib/stale-sdk.sh`, tested by
  `scripts/tests/stale-sdk.test.sh`).
- `CI_LOCAL_NO_DEPS_REUSE=1` opts out unconditionally, forcing a normal from-scratch fetch.
- Prints exactly one line saying what was reused, or why not (not a worktree, pins differ, nothing
  fetched yet in the main checkout, or the opt-out env is set).

## Running suites in parallel

**Two test binaries running at once on the same machine used to collide through the shared on-disk
"Agent Synth" `ApplicationProperties` file.** FRO192 hit exactly that: a `ProjectLoadStripGainTest`
case reported FAILED by one of two sessions running their suites at the same time, green alone and
green again under a lock. Every run now gets its own private settings folder (see
[`test-patterns.md`](test-patterns.md#shared-settings-file-reset-guard)), so that collision is gone
and a run no longer touches the developer's real settings. Concurrent runs still share the machine's
audio device, which a stuck run can wedge for everyone.

`scripts/ci-local.sh` therefore runs the suite as parallel shards (step 10) —
`scripts/lib/test-shards.sh`, unit-tested by `scripts/tests/ci-local-test-shards.test.sh` in the Lint job:

- **Each shard owns its on-disk state**: its own `AGENTSYNTH_SETTINGS_DIR`, its own `TMPDIR`, and a
  uniquely named hard link of the binary. The link matters on macOS, where JUCE ignores `TMPDIR` and
  puts its temp folder at `~/Library/Caches/<executable name>`.
- **Test slots limit the machine, not the gate.** A shard holds one slot while it runs, an advisory
  lock (`flock` on Linux, `lockf` on macOS) under `git rev-parse --git-common-dir`, which every
  worktree shares. Default is three quarters of the cores (`CI_LOCAL_TEST_SLOTS`), with 8 shards per
  suite (`CI_LOCAL_TEST_SHARDS`). A crashed run frees its slots.
- **Waiting is bounded.** A shard gives up after `CI_LOCAL_TEST_SLOT_TIMEOUT` seconds (default 3600)
  with a distinct message and exit status `75`, never conflated with a red suite.
- **A red shard runs once more, alone, after the others finish.** A test that only fails on a fully
  loaded machine doesn't cost the whole gate. It is printed as `FLAKY` with the test names either way,
  and those tests need fixing. CI doesn't retry. The re-run starts with empty settings and TMPDIR
  folders (the old ones are kept as `*.first`), so what the red attempt saved can't fail it.
- **A shard that goes silent is killed.** Every test prints when it starts and ends, so a test process
  that printed nothing for `CI_LOCAL_TEST_STALL_SECONDS` (default 600, `0` turns it off) is stuck: a
  shard once sat at 0% CPU for 1.5 h inside `juce::Thread::startThread`. The watchdog (`test_shard_watch`)
  saves a `sample` thread dump to `stall-sample.txt` in the shard folder on macOS, kills the process and
  lets the red-shard re-run above take over. Time waiting for a slot does not count.
- **An app check or a recording can stop test runs.** `scripts/hold-test-slots.sh <got-file> <done-file>`
  takes every slot, because a running Tests binary can wedge the audio device. Running shards finish, new ones
  wait, and it lets go when the done file appears.
- **Builds use half the cores** (`CI_LOCAL_JOBS` overrides). Measured with 60 uncached compiles on a busy
  16-core machine: about twice as fast as a quarter of the cores for one gate and no slower for six. Every
  core made six gates 2-3x slower, and a load limit (`-l`) starved a gate whenever other sessions held the
  load above it.
- **Builds are limited twice** (`scripts/lib/build-slots.sh`, tested by `scripts/tests/ci-local-build-slots.test.sh`).
  One gate per build folder: it holds a non-blocking lock on `build-ci-local/.ci-local-build.lock` for the
  whole build and test run, and a second run there exits at once with `another build is already running in
  <dir> (pid N)`. And machine-wide build slots, shared by every worktree like the test slots: only a heavy compile
  step holds one (more than `CI_LOCAL_SLOT_MIN_EDGES` build steps left per `ninja -n`, default 60; a small
  incremental build starts at once, the folder lock still applies), the count is cores / jobs (2 on 16 cores at 8 jobs) and `CI_LOCAL_BUILD_SLOTS` overrides it.
  With none free it prints `waiting for a build slot` once and polls every `CI_LOCAL_BUILD_POLL` seconds (default
  3), giving up after `CI_LOCAL_BUILD_SLOT_TIMEOUT` (default 7200). Both are advisory locks, so a crashed run
  frees them. A free slot goes to the builds that have waited longest: each waiting build keeps an entry (start time and pid) in the `queue` folder beside the slot files and tries a slot only while it is among the oldest N, N being the slot count. An entry goes when its build starts, gives up or exits; one left by a dead process is deleted, and one not touched for `BUILD_SLOT_QUEUE_STALE` seconds (default 120) does not count, so nothing left behind can block the queue. A build started from an older checkout does not queue, it only polls. `--priority` (or `CI_LOCAL_PRIORITY=1`) lets one build take a single reserved slot beyond `CI_LOCAL_BUILD_SLOTS`, so an urgent run starts at once when every normal slot is busy; at most one priority build holds it at a time, and ordinary builds never use it. Every build appends a line (time, worktree, steps, seconds waited, build seconds while the slot is held, slots in use, `priority` or empty, user+sys CPU seconds of the build and its children)
  to `ci-local-build-times.log` in the git common dir, for tuning the slot count. A build that holds a slot but writes no `.o`/`.a` file in its build folder for `BUILD_SLOT_STALL_SECS` (default 1800; 0 turns it off) gets a warning and its slot is released so queued gates can start; the build is not killed and keeps running without a slot. Without `flock` or `lockf` the gate warns and builds with no limit.
  Every run, passed or failed, also appends one JSON line to `ci-local-runs.jsonl` in the git common dir (run log for timing history): `at`, `name` (always `ci-local`), `worktree`, `branch`, `sha`, `ok`, `seconds`, `flags` (the arguments) and `steps` (seconds per step, keyed by step name).

Tests must not depend on the order they run in or on another test having run first: shards split the
order, and a test's neighbours differ from one run to the next. Running the binary directly (a single
filtered suite while iterating) takes no slot, so keep such runs short.

### `--fast`

`bash scripts/ci-local.sh --fast` is for iterating. It checks formatting of changed files only, builds
only `Tests`, and runs only the suites whose test files include a changed header or changed themselves
(`scripts/lib/changed-tests.py`, reading the build's own dependency data). A build-input change, or one
reaching over 40% of the test files, runs the full suite. It runs the quick guards in parallel (a few seconds) but skips the slow ones (`check-docs`, `check-doc-paths`,
`check-tests-in-cmake`, `check-incomplete-unique-ptr`, `check-unity-clashes`; the list is `SLOW_GUARDS` in
`scripts/ci-local.sh`) and the trial merge. Of the script self-tests it runs only the tree-scanning ones (`tree_scanning`
in `ci-local.sh`; they scan the real tree, a few seconds in parallel, and catch what CI's Lint job catches on a changed
script) and skips the fixture-based ones. It prints that it did, leaving them to the full gate (the pre-push hook) and CI. CI still runs
everything, so `--fast` passing is not a promise that CI passes.

`--fast` builds no app bundle and does not rebuild `Tools/AIEvalHarness`, so it ends by warning (never failing)
when the built app or harness is older than the newest changed source (`scripts/lib/stale-binaries.sh`); rebuild
with `bash scripts/ci-local.sh --skip-tests` before any in-app check or eval.

Before the long build (full gate and `--fast`), every changed `.cpp` that the build compiles is syntax-checked
with the build's own flags from `compile_commands.json` (`scripts/lib/compile-changed.py`), so a missing include
or wrong constructor stops the run in seconds. It is skipped, with a note, when the build folder has never built
(generated headers may be missing). `scripts/tests/ci-local-early-checks.test.sh` covers both helpers.

## What a gate skips

Every skip is keyed by content, so a change that matters changes the key and the work runs. A pass is
the only thing ever remembered; a failure is never stored. Each skip has a self-test that makes a real
change and expects the failure ([`guard-cache.test.sh`](../../scripts/tests/guard-cache.test.sh),
[`ci-local-skip.test.sh`](../../scripts/tests/ci-local-skip.test.sh)).

| What | Skipped when | Never skipped |
|---|---|---|
| Per-file scans of `check-function-sizes`, `check-file-sizes`, `check-fixed-waits`, `check-header-comments` | the file's content, the guard script and its scanner are unchanged (and, for fixed waits, the wrapper names every header defines) | the comparison with the baseline and the limits: a changed baseline, a lowered cap or a deleted sibling file fails on the next run |
| `check-docs` | every scanned file's name and content, the baseline and the guard's own scripts hash the same as the last passing run | a deleted link target, a new doc, a changed baseline: each changes the hash |
| Script self-tests | the test, the scripts it names (followed through `source` and the like), and anything it reads by name hash the same as when it last passed | the tree-scanning tests (`tree_scanning` in `ci-local.sh`), a test with no resolvable dependency, a test that reaches scripts by glob |
| The whole gate | the tracked content, uncommitted changes, untracked files, flags and `clang-format` version hash the same as a gate that passed | an `--open` launch, `CI_LOCAL_FORCE=1`, any difference in the tree or flags |

Where things live, all under the git common dir so every worktree shares them:

- `agentsynth-guard-cache/<guard>-<hash>/`: one file per scanned file (`<content hash>_<path>`), written to
  a temporary name and renamed, so gates writing at once cannot tear an entry. A missing, half-written or
  unreadable entry is just a rescan; an unwritable folder turns the cache off for that run. The folder name
  hashes the guard script, its scanner and `scripts/lib/guard-cache.sh`, so editing any of them starts
  over. Unused folders and entries older than a month are pruned about daily. `GUARD_CACHE=0` turns the
  cache off.
- `agentsynth-gate-stamps/`: one small file per passing script test and per passing gate.

A script test's dependencies are read from the text by `scripts/lib/test-deps.py`: file names that
resolve under the repo, the scripts folders, `.github/workflows` and `cmake`, followed through each
`.sh`, `.awk` and `.py` it finds (whole-line comments are ignored). It over-approximates on purpose. When
the mapping is in doubt it gives no key and the test runs.

CI is untouched: its Lint job starts from a fresh checkout with an empty cache, so it runs every guard and
every script test in full, as before. Restoring the cache there would add steps to a workflow file that is
at its size cap, for a saving that has not been measured on a runner.

**ccache settings for parallel worktrees.** The dependency-source reuse above only covers the
FetchContent download; the compiler cache is a separate concern and needs its own configuration to
share hits across sibling worktrees. The default `max_size` (5 GiB) is sized for one checkout, not
several building concurrently — measured at 99.95% full with 5,901 cleanups and a 15.9% hit rate
running two worktrees side by side, because evictions were racing the builds. `hash_dir=true`
(ccache's default) additionally bakes the compiling directory's absolute path into the cache key, so
two worktrees compiling the same source at different paths can never share a hit at all. Fix once,
globally — this is local machine config, not a repo setting:

```bash
ccache --set-config max_size=60G
ccache --set-config base_dir=<projects root>
ccache --set-config hash_dir=false
```

`base_dir` plus `hash_dir=false` is what makes this safe: ccache rewrites any path under `base_dir`
to a relative one before hashing, so object code that only differs by which worktree compiled it
still hits, while paths outside `base_dir` (a stray absolute include from a system header, say) are
left alone.

This sharing is also why precompiled headers (`-DAGENTSYNTH_PCH=ON`) stay off locally: a
precompiled header carries its build directory's absolute path, so one served from another
worktree's build fails every compile that uses it. `cmake/Pch.cmake` refuses to configure with
the option on while `base_dir` is set. See [ci-pipeline.md](ci-pipeline.md#optimizations).

## Build commit

Every macOS build of `AgentSynth` writes the key `BuildCommit` into the bundle's `Contents/Info.plist` as a `POST_BUILD` step (`cmake/BuildCommit.cmake`, `scripts/write-build-commit.sh`, before dev-signing so the signature covers it): the full `git rev-parse HEAD` of the source tree, `-dirty` appended when tracked files differ from HEAD, `unknown` outside git. Read it with `/usr/libexec/PlistBuddy -c "Print :BuildCommit" "<app>/Contents/Info.plist"`. A CMake regenerate of the build folder (any configure, `--fast` included) copies CMake's own generated `Info.plist` over the bundle's, since the key makes them differ: the key goes and the signature no longer matches, so macOS kills the app at launch (exit 137, `codesign --verify`: "invalid Info.plist"). The script therefore also keeps the commit beside the bundle (`Agent Synth.app.build-commit`), and `ci-local.sh --fast` puts it back with `write-build-commit.sh --restore` and re-signs when it finds the key gone. Test: `scripts/tests/write-build-commit.test.sh`.

`scripts/run-latest.sh [build-dir]` is the way to run the newest build by hand: it builds, refuses a bundle whose `BuildCommit` is not `HEAD` (`RUN_LATEST_ALLOW_STALE=1` overrides), warns on a dirty tree, asks a running Agent Synth to quit (never kills it; exits 4 if it stays open), starts the new bundle with `open -n` (a plain `open` on a running bundle only raises the old process) and prints the commit and build time. Test: `scripts/tests/run-latest.test.sh`.

## Dev-signing

`scripts/dev-sign-app.sh` re-signs the built bundle with a stable **Apple Development** identity
after every local build: it runs as a `POST_BUILD` step of the `AgentSynth` target on macOS
whenever the `CI` environment variable is unset (so a plain `cmake --build`, not only
`ci-local.sh`, gets it), after Sparkle is embedded.

A sandboxed agent shell cannot see the keychain, so the script finds no identity there and leaves
the bundle ad-hoc signed: re-run it outside the sandbox before launching that build.

**Why.** A local ad-hoc or linker-signed build's designated requirement pins to `cdhash H"..."`,
which changes on every build — any changed byte mints a new hash. macOS TCC (the
microphone/camera permission system) keys its grants on the designated requirement, so every fresh
local build looks like a brand-new app to TCC: it re-prompts for microphone access, and that dialog
is one automation cannot dismiss, stalling live app testing on a human click. The login keychain does the same for the saved sign-in token: an ad-hoc build asks for the keychain password on every launch, while a stable signature keeps the first Always Allow.

```bash
bash scripts/dev-sign-app.sh "$APP_PATH"
```

- On Darwin it picks the first identity from `security find-identity -v -p codesigning` whose name
  starts with `Apple Development:`, then runs `codesign --force --deep --sign "$identity"` followed
  by `codesign --verify --deep --strict`. Signed with such an identity, the app's designated
  requirement becomes `identifier "com.agentsynth.app" and anchor apple generic and certificate
  leaf[subject.CN] = "Apple Development: <name> (<team>)" and ...` — identical across rebuilds, so
  TCC keeps recognising the app. **The first launch after switching to a stable identity still asks
  once; every later rebuild signed with the same identity does not.**
- Override the identity, or opt out, with `AGENTSYNTH_DEV_SIGN_IDENTITY`: set it to an identity name
  to force that one, or to `-`/`none` to deliberately skip signing.
- If no Apple Development identity is installed, including on every CI runner, it prints a note and
  exits `0` rather than failing the build; the app just stays ad-hoc signed and TCC re-prompts as
  before.
- A signature that fails to apply or verify is a real error (non-zero exit), unlike a missing
  identity.
- This is local dev tooling only. It never runs in CI (no Apple Development identity exists on CI
  runners, so it always takes the "no identity found" no-op branch there —
  `scripts/tests/dev-sign-app.test.sh` covers the identity-selection logic itself with fake
  `uname`/`security`/`codesign` shims, on every CI platform including Linux), and it never touches
  the release packaging path, which keeps its own ad-hoc `codesign -s -` for distributed builds. No
  hardened runtime, no entitlements: a plain re-sign for local trust, not a distributable or
  notarizable signature.

**Why a mic prompt can appear at all when audio input is opt-in.** On a fresh launch the app
requests **0** input channels and JUCE builds an output-only device — no input stream object, no
`AudioIODeviceCombiner` (traced through `AudioDeviceManager::insertDefaultDeviceNames` and
`CoreAudioIODeviceType::createDevice`). The prompt has been observed on a dev machine whose default
output device is a combined-I/O USB interface that is also the default *input* device; starting that
device for output appears to be enough for macOS to ask. A mic prompt at launch on such a machine is
therefore not by itself a regression of the opt-in contract — check the default device
(`system_profiler SPAudioDataType`) before debugging the app. Signing makes one Allow persist; it
does not stop the first ask.

**FRO27.** A saved device state can no longer name an input device it did not actually enable —
`synth::stripUnusedInputDevice` (`Source/AudioEngine/DeviceStateInputs.h`) strips one on save and
on load, working around a JUCE quirk where `AudioDeviceManager` can fill in a default microphone
name even for an output-only change. The app also only asks for the mic-permission runtime prompt
when a saved state actually enables input; a plain output-only launch asks for nothing, and a
denied prompt no longer stops audio output — it only means the input side stays silent. If you
still see a prompt on such a launch, it's the combined-I/O-default-device case above, not this bug.

**Launching for computer-use with no device prompt at all.** Dev-signing only makes the prompt
*stable*, not absent — if computer-use is driving the app (see
[`docs/architecture/audio-engine.md#automation-launch-the-silent-device`](../architecture/audio-engine.md#automation-launch-the-silent-device)),
skip the device entirely instead:

**Keychain.** A local (non-CI) Apple build keeps its own sign-in item (`<bundle id>.dev.refreshtoken`,
the `AGENTSYNTH_DEV_KEYCHAIN` define), apart from the release app's, so it never reads an item whose
access list does not trust the dev signature: sign in once in the dev build. Automation launches
(`--no-audio-device`) and `--no-keychain` / `AGENTSYNTH_NO_KEYCHAIN=1` skip the keychain entirely
(in-memory sign-in), so no login-keychain prompt can block the launch. See
[`docs/ai/accounts.md`](../ai/accounts.md#keychain-access-and-permission-prompts).

```bash
open -n "<path>/Agent Synth.app" --args --no-audio-device
# or, running the binary directly:
AGENTSYNTH_NO_AUDIO_DEVICE=1 "<path>/Agent Synth.app/Contents/MacOS/Agent Synth"
```

No audio or MIDI device is opened and no TCC prompt of any kind can fire, so there is nothing for
an agent to dismiss.
