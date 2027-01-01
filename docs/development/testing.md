# Testing

All tests use GoogleTest and run headless — no audio device, no GUI window, no network, no sleeps.
`./build/Tests/Tests` reports the authoritative suite and case counts.

```bash
# Build and run every test (ENABLE_TESTS defaults OFF -- pass it explicitly)
cmake -S . -B build -DENABLE_TESTS=ON
cmake --build build --target Tests
./build/Tests/Tests

# Run one suite
./build/Tests/Tests --gtest_filter="E2EWorkflow*"

# Coverage (threshold: 85%)
bash scripts/coverage.sh
```

**Never run two suites at once on one machine without a lock** — they collide through the shared
on-disk settings file and fail cases that are perfectly healthy. `scripts/ci-local.sh` takes that
lock for you (shared across every worktree of the repo, waits visibly): see
[`local-ci.md`](local-ci.md#running-suites-in-parallel).

[`test-layers.md`](test-layers.md) is the catalogue of what each suite covers.
[`test-patterns.md`](test-patterns.md) is the conventions every test here follows — read it before
writing one. To reproduce what CI will check without waiting on a CI round-trip, run
[`local-ci.md`](local-ci.md)'s `scripts/ci-local.sh`.

**Sanitizer labels.** Two PR labels opt a pull request into the sanitizer jobs, which never run
by default: `run-asan` (memory errors, AddressSanitizer), `run-tsan` (data races,
ThreadSanitizer, FRO188) and `run-rtsan` (allocation, locks or I/O on the audio thread,
RealtimeSanitizer, FRO2187). Add `run-tsan` to any PR that touches a thread contract (a lock-free
ring, an atomic, state shared across the audio, MIDI and message threads) and `run-rtsan` to any PR that
changes what the render path does per block. None is a required check. A TSan build is cheap on the `synth::SpscRing` rings (about 100x faster than it was on the
`AbstractFifo` ones). Details and suppressions: [`ci-pipeline.md`](ci-pipeline.md#jobs).

**Audio-thread check at compile time (FRO453).** A function marked `AS_NONBLOCKING`
(a compile definition from `cmake/RealtimeChecks.cmake`, written after the `noexcept`) must not allocate, lock or call anything
unmarked that the compiler cannot see into. Clang 20+ (Apple clang 17+) enforces it in the `Core` target
with `-Werror=function-effects` and names the offending line; gcc, MSVC and
older clang get an empty macro, so the check runs on macOS only. Marked so far: `SchmittTrigger`,
`GateEdges`, `SpscRing::push`. Mark leaf DSP kernels first; a marked caller of an unmarked JUCE function is
flagged, so mark the callee or leave the caller alone. `scripts/tests/realtime-nonblocking.test.sh` proves a
deliberately bad function fails and the marked kernels compile clean.

**Audio-thread check at run time (FRO2187).** The `run-rtsan` label job builds the suite with clang's
RealtimeSanitizer (`-DAGENTSYNTH_RTSAN=ON`, clang 20+; `cmake/RealtimeChecks.cmake`). `synth::RealtimeScope`
(`Source/AudioEngine/RealtimeScope.h`, empty in every other build) sits in `AudioEngine::renderNextBlock`; every
allocation, lock or file read inside it is logged with its call stack and fails the job. The JUCE graph's own work is
paused (`synth::RealtimePause`) and each module's render re-armed (`synth::RealtimeModuleScope`), so the job checks our
code, not JUCE's. The few JUCE-internal reports left go in `scripts/rtsan.supp` with a comment each.
To try it locally you need clang 20+ with `libclang-rt` (Apple clang 21 and Homebrew llvm 19 do not have it; on a
Mac, a Linux container with `apt.llvm.org` clang 20 works); `Tests/Engine/RealtimeScopeTests.cpp` shows the failure on a deliberate allocation.

How the three audio-thread checks differ:

| Check | Catches | Cost | When it runs |
|---|---|---|---|
| `AS_NONBLOCKING` (compile time) | A marked function that calls something that allocates or locks, found by reading the code, whether or not a test ever runs it | None at run time; only the marked leaf kernels are covered | Every build on clang 20+ (macOS CI), as a build error |
| RTSan (`run-rtsan`) | An allocation, lock or file read that actually happens on the render path during a test, anywhere beneath `renderNextBlock`, JUCE included | Little slowdown (it only watches inside the scope); only paths the tests exercise; first runs need suppressions | Only on a PR with the label |
| TSan (`run-tsan`) | Data races between threads (an unguarded shared variable, a bad lock-free hand-off) | Slow: 3 to 5 hours of machine time, split over three CI jobs | Only on a PR with the label |

The first two both look at the audio thread, but one reads the code and the other watches a run; TSan is about
sharing data, not about blocking. ASAN is about memory errors and is unrelated.

## CI sharding (macOS)

`Build and Test (macOS)`'s "Run Tests" step (FRO305) runs the ~5530-test suite as 3 concurrent
processes instead of one serial run — GoogleTest's own `GTEST_TOTAL_SHARDS`/`GTEST_SHARD_INDEX`
env-var sharding, 3 because `macos-latest` (arm64) runners have 3 vCPUs. That turned "two suites at
once" (the paragraph above) from a rule about accidents into something the CI step does on purpose,
so each shard also gets its own `AGENTSYNTH_SETTINGS_DIR` — a Tests-only environment variable
`Tests/TestMain.cpp` reads once at startup and feeds to `synth::setSettingsDirOverrideForTests()`
(`Source/UserSettings.h`), which redirects `synth::userSettingsOptions()` to store its settings
file under that directory instead of the real per-user location for the rest of the process. Every
sibling on-disk store this app owns (Themes, Snippets, AI local history, the device id, track
presets, feedback logs, controller profiles, unsaved-project recordings) is rooted
under `synth::userSettingsRootDirectory()`, the settings file's own parent directory, so the one
override reaches all of them — nothing in the shipped app or plugin ever calls the setter or reads
that env var, so a shipped binary can never be redirected this way. Overriding `$HOME` does not
work for this: on macOS, JUCE expands `~` via the OS user record
(`File::getSpecialLocation(userHomeDirectory)`), not `getenv("HOME")`.

A local unsharded run needs no env var: without it `Tests/TestMain.cpp` creates a fresh private
settings folder under the system temp directory for that run and deletes it at exit, so a local run
never touches the developer's real settings file either. To reproduce the
sharded CI step locally: run `./Tests` 3 times concurrently with `GTEST_TOTAL_SHARDS=3`,
`GTEST_SHARD_INDEX` set to 0/1/2 and `AGENTSYNTH_SETTINGS_DIR` set to 3 different directories — see
the macOS job's "Run Tests" step in `.github/workflows/ci.yml` for the exact script.

## Build flags

```bash
cmake -S . -B build
cmake --build build
```

- **`ENABLE_TESTS`** defaults `OFF`. Pass `-DENABLE_TESTS=ON` to generate the `Tests` target; by
  default a build skips them to save time.
- **`ENABLE_COVERAGE`** is a separate opt-in used by the Ubuntu CI job and `scripts/coverage.sh`.
- **`ENABLE_AI_HARNESS`** defaults `OFF` — see [ai-harnesses.md](ai-harnesses.md).
- **`AGENTSYNTH_PCH`** defaults `OFF` — precompiled JUCE headers, turned on only by the three CI
  build jobs. Leave it off locally: see [ci-pipeline.md](ci-pipeline.md#optimizations).
- **`ENABLE_PLUGIN`** defaults `ON`, so the plain `cmake --build build` above also builds
  `AgentSynthPlugin` — VST3 on every platform, plus AU on macOS — from the same
  `AudioEngine`/`MainComponent` code the standalone app uses (see
  [`../architecture/plugin-layer.md`](../architecture/plugin-layer.md#plugin-layer)). Disable it for
  a faster app-only local loop:

  ```bash
  cmake -S . -B build -DENABLE_PLUGIN=OFF
  cmake --build build
  ```

  PR CI does not override `ENABLE_PLUGIN`, so its default-`ON` build compiles the plugin as part of
  the normal `cmake --build build` step on all three platforms it runs (Ubuntu, macOS, Windows) — a
  shared-code change that silently breaks the plugin wrapper fails the same job as the app, with no
  separate opt-in required.

- **Generator**: a bare `cmake --build` defaults to Unix Makefiles (serial, no `-j`) unless Ninja is
  installed and `-G Ninja` is passed. CI always uses Ninja (`.github/workflows/ci.yml`), and
  `scripts/ci-local.sh` already picks it automatically and passes `--parallel`. For a quick manual
  build that matches CI's speed: `brew install ninja` once, then
  `cmake -S . -B build -G Ninja && cmake --build build`.

## Adding tests for a new module

1. **Unit tests** in `Tests/Modules/<ModuleName>Tests.cpp`, or `Tests/FX/` for an FX module — DSP
   output, parameter handling, edge cases. `Tests/` mirrors `Source/` by area; see
   [`file-size-guard.md`](file-size-guard.md#how-to-split-an-over-cap-file).
2. **End-to-end coverage** — add the module's name string to the `moduleTypes` array in
   `E2EWorkflowTest.DropAllModuleTypes_NoCrash`.
3. **Add the file to `Tests/CMakeLists.txt`.** A test file that no CMake target compiles passes
   locally by not existing.

Two tripwire suites then apply automatically: a new audio-output module must be classified in
`ModuleAdoptionTests.cpp`, and a new float parameter is swept by `AutomationZipperTest` without any
edit — both fail the build until the module is accounted for.

## The shared saved project

`Tests/fixtures/saved-project/SavedProjectFixture.h` (header-only, `synth::test::SavedProjectFixture`) is the real saved
project to open in any test of code that looks up tracks, macros or cables: a bug that only shows after a save and reopen
(nested macros, a folded or open box, a track bound inside a parent) does not show on a fresh synthetic graph. A real
`MainComponent` builds it through the app's own flows and `saveProjectForTest` writes it, so the file cannot drift from
what the app saves. It holds three audio tracks, each in its channel macro (Audio 1's folded with an LFO and an ADSR
inside, Audio 2's folded and nested under "Nested parent" with an Oscillator, Audio 3's open) and "Plain group", a folded
macro no track plays (Oscillator, Filter and a Hosted Plugin stand-in from `StubPluginInstance.h`). Use
`project.open()` for a `MainComponent` with it loaded, and `trackMacroId`, `macroIdNamed` and `memberUuidOfType` to find
things after the load. Extend it there (one more shape in `build`) rather than building a second project; first user:
`UI/Timeline/TimelineTrackDeleteMacroTests.cpp`.

## The Tests binary never opens a real audio device

`Tests/TestMain.cpp` calls `AudioEngine::setRealAudioDevicesAllowedForTest(false)` before any test runs. With
it off, `AudioEngine::initialiseDevices()` first gives the engine's `juce::AudioDeviceManager` a
`synth::NoAudioDeviceType` (`Source/AudioEngine/NoAudioDeviceType.h`), a device type that lists no devices. JUCE
builds the platform's real types (CoreAudio, WASAPI, ALSA) only while a manager's type list is empty, so no real
type ever exists in it. A Standalone engine or `MainComponent` then behaves as on a headless CI machine: the
callback is attached, no device is open, and a test that plays with the metronome on is silent on a developer Mac.
The shipped app never calls the setter.

- A test must not turn the switch back on; a listener in `TestMain.cpp` fails the run if one leaves it on.
- A test that declares its own bare `juce::AudioDeviceManager` and opens it (`initialise`,
  `initialiseWithDefaultDevices`, `setAudioDeviceSetup`) gives it a device type with `addAudioDeviceType(...)`
  (see `FakeAudioIODevice.h`), or carries `// real-audio-device-ok: <reason>`.
- `Tests/Engine/NoRealAudioDeviceGuardTests.cpp` guards all three: the runtime state of an engine and a
  `MainComponent`, and a source scan for the two rules above.

## Waiting for async work

Never pump the message loop for a fixed time and then assert. `runDispatchLoopUntil(50)` followed by
an `EXPECT_` passes only when the work happens to land inside those 50 ms: on a loaded runner it
fails, and on a fast one it wastes the rest. Poll for the condition with `synth::test::waitUntil`
(`Tests/TestWait.h`) and keep the assertion after it, so a timeout still reports the failing state:

```cpp
synth::test::waitUntil([&] { return mc.isProjectDirty(); });   // pumps in 10 ms steps, up to 2 s
EXPECT_TRUE(mc.isProjectDirty());
```

`waitUntil` always pumps once before the first check, so a message posted just before the call is
delivered even if the condition already holds. For a "nothing may happen" check there is no
condition to wait for: keep a fixed pump and list the site in `scripts/fixed-waits-baseline.txt`
with a one-line reason.

`scripts/check-fixed-waits.sh` enforces this (Lint job, pre-commit hook and `ci-local.sh`;
`scripts/tests/check-fixed-waits.test.sh` covers the checker). It flags
`runDispatchLoopUntil(<literal or k-constant>)`, `juce::Thread::sleep(<literal>)`, or a one-line wrapper of it such as `pump()` /
`settle()` (a wrapper in a `Tests/` header applies to the files that include it), in `Tests/` when an
`EXPECT_`/`ASSERT_` follows within 8 code lines in the same block. It also flags a helper that calls
`keyPressed` / `triggerClick` / `invokeDirectly` and ends with such a pump (the call at most 20 lines
above it, nested blocks included): those dispatch asynchronously, so use `flushMessageQueue()`. A call inside a loop whose
condition checks state (`for (...; i < 50 && !done; ++i) pump();`, `while (!x)`, `do ... while`) is the
poll pattern and is not flagged. The baseline is a strict ratchet keyed by path and code line, not
line number: a new site fails, an entry whose site was converted is stale and fails until
`bash scripts/check-fixed-waits.sh --update` drops it (it never adds one). `--list` prints every
site ignoring the baseline. The baseline entries are the remaining sites to convert; convert one by
replacing the pump with a `waitUntil` on the state the next assertion reads.

## Block loops

A test that walks a signal with `start += kBlock` and copies or processes `kBlock` samples each step reads
and writes past the end of the signal when its length is not a whole number of blocks. macOS shrugs it off;
a Linux shard dies at exit with `double free or corruption` and a wall of "Leaked objects" lines that look
like a leak. Clamp each step to `std::min(kBlock, size - start)` and process a view of that length, or use a
length that is a whole number of blocks.

`scripts/check-block-loops.sh` flags a `for` loop in `Tests/` whose step is `+= <name containing "block">`,
whose condition does not stop a whole block short (`start + kBlock <= n`) and whose body uses the block size
again without `min` / `jmin`. The baseline `scripts/block-loops-baseline.txt` is shrink-only: a new site
fails, a clamped one is stale until `--update` drops it, and `--update` never adds an entry. The checker's
tests are `scripts/tests/check-block-loops.test.sh`; it runs in the Lint job, the pre-commit hook and
`ci-local.sh`.

## Child mouse listeners

JUCE calls a parent's `mouseDown` / `mouseUp` / `mouseDrag` for a press on a child only when the parent is
registered on that child with `addMouseListener`. A test that calls the handler by hand passes without the
registration, so the feature (a right-click menu, say) can be dead in the app with every test green.

`scripts/check-child-mouse-listeners.sh` flags a class in `Source/` whose handler reads `e.eventComponent` or
`e.originalComponent` as something other than plain `this` (compared to a component, `dynamic_cast`, passed to
a function; a null check and a `getLocalPoint` conversion do not count) when nothing registers it: no
`addMouseListener(this)` / `addGlobalMouseListener(this)` in any of its units, and no registration of an object
declared with that class. The baseline `scripts/child-mouse-listeners-baseline.txt` (one reason per class) is
shrink-only: a new class fails, a fixed one is stale until `--update` drops it, and `--update` never adds an
entry. The checker's tests are `scripts/tests/check-child-mouse-listeners.test.sh`; it runs in the Lint job,
the pre-commit hook and `ci-local.sh`.

**Limit:** it catches a class that never listens, not one button missing from a registration list, and not a
handler that hands the whole event to a helper. A control's own right-click behaviour still needs a test that
goes through the registration.

## Known flaky patterns

- **A test Rig whose `RemoteEngine` outlives its `AudioEngine`/graph segfaults at teardown if a MIDI
  knob gesture is still open.** The engine holds a bare pointer to the parameter of every gesture
  until 250 ms after its last event (`kGestureIdleMs`, driven by the Rig's fake clock). Its
  destructor ends whatever is still open. A Rig that declares `RemoteEngine remote;` *before* the
  engine destroys it *after* the graph. A test whose last CC didn't advance the clock past the idle
  window then calls `endChangeGesture()` on a freed parameter from `~RemoteEngine()`.

  Whether that segfaults depends on whether the freed block has been reused yet. So it can pass
  alone and crash after an unrelated test ran first. FRO137 hit exactly this and blamed an earlier
  `MainComponent` test, but the `MainComponent` only changed the heap layout. The fix is to call
  `remote.endAllGestures()` in the Rig's destructor or `TearDown()` (as
  `MidiRemoteWorkflowE2ETests.cpp`, `MidiLearnControllerTests.cpp` and
  `MidiRemotePanelTestFixture.h` do), or declare the `RemoteEngine` after the engine. The same bug
  existed in `~MainComponent()` itself; see
  [`midi-remote.md`](../control/midi-remote.md#how-does-a-hardware-value-reach-a-parameter).
- **A test against a real `mainComp_` that overrides `RemoteEngine::setDefaultTakeover`/`setSources`
  and then pumps the message loop for a real wall-clock wait (e.g. `RemoteEngine::kLearnSettleMs`)
  can have that override silently reverted mid-wait.** `MainComponent::changeListenerCallback` calls
  `applyMidiRemotePreferences()` on every `appProperties.getUserSettings()` change broadcast, by
  design (a live Preferences edit is meant to apply immediately) — and `juce::ChangeBroadcaster`
  delivers that broadcast asynchronously, so an unrelated settings write from anywhere earlier in
  the run can land during the pump. `applyMidiRemotePreferences()` then re-reads the MIDI Remote
  defaults straight off this machine's real, on-disk settings file, silently replacing a test's
  `Takeover::jump` with whatever that developer happened to have saved (`pickup`/`scale`) — and
  `pickup`/`scale` both deliberately swallow the very first hardware event on a brand-new gesture
  (`RemoteEngineApply.cpp`), so the parameter the test expects to move doesn't. FRO340
  (`E2EPluginCardWorkflowTests.cpp`'s `MidiLearnOnAHostedKnobThenAFakeCcDrivesTheParameter`) hit
  this at roughly a 1-in-5 rate depending on the machine's saved preference. Not a product bug —
  the live-reload is intentional — so the fix is in the test: re-assert `setSources`/
  `setDefaultTakeover` immediately before the event that depends on them, rather than trusting an
  override made before a real-time wait to survive it.
- **A local macOS ASan build won't catch a use-after-free inside JUCE.** JUCE's modules compile as
  Objective-C++ (`.mm`) on macOS, and those take `CMAKE_OBJCXX_FLAGS`, not the
  `-DCMAKE_CXX_FLAGS=-fsanitize=address` the ASan recipe passes. The bad read above happened inside
  `juce::AudioProcessorParameter::endChangeGesture()` and passed silently under local ASan. CI's ASan
  job runs on Linux, where JUCE compiles as `.cpp` and is instrumented. Locally, also pass
  `-DCMAKE_OBJCXX_FLAGS="-fsanitize=address -fno-omit-frame-pointer"`; with it, local ASan reports
  that same read. Add `-fsanitize-recover=address` to all three flag sets and run with
  `ASAN_OPTIONS=halt_on_error=0` to collect every report in one run instead of stopping at the first.

## Snapshot testing

`AudioRenderingTests` compares rendered audio against golden reference files in `Tests/reference/`.

- **Run**: `./build/Tests/Tests --gtest_filter="AudioRenderingTest.Snapshot*"`
- **Update the references** after a deliberate DSP change (a better filter algorithm, say):
  `bash scripts/update-reference.sh`
- **Listen**: `scripts/play-reference.sh <filename>` (requires `ffplay` or `aplay`).

To look at the running app instead of asserting, the in-app test mode drives a dev build by script: see [`test-mode.md`](test-mode.md).
