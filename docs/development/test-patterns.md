# Test Patterns

The conventions every test in this repo follows. A test that ignores one of these either hangs,
opens real hardware, leaks state into the next test, or passes while the feature it claims to cover
is unreachable from a real gesture. [`test-layers.md`](test-layers.md) is the catalogue of what each
suite covers; this doc is how to write one.

## Headless and deterministic constraints

Every suite runs with no real audio device, no network and no sleeps. These rules carry that:

- **Use `HostMode::Hosted` wherever a real, initialised `AudioEngine` is required**: a hosted engine never
  touches the device manager and never opens MIDI inputs. A Standalone engine's `initialise()` is allowed
  (the next rule keeps it silent), but it builds the device callback path, so a test that renders by hand also
  needs `setAudioDeviceDisabled(true)` (see `LiveDeviceRenderGuardTests.cpp`).
- **The Tests binary opens no real audio device**, so a Standalone engine's `initialise()` is safe and silent: its
  device manager only knows a type with no devices (see
  [`testing.md`](testing.md#the-tests-binary-never-opens-a-real-audio-device)). A test's own bare
  `juce::AudioDeviceManager` needs `addAudioDeviceType(...)` before it is opened.
- **Clock the graph through `prepareForHost()` / `processHostBlock()`**, which funnel into the same
  private `renderNextBlock()` the standalone device callback uses — so what a hosted test asserts
  holds for both modes.

Waiting is always bounded and always fails on timeout: a `condition_variable` with a deadline, or
the bounded message-pump poll `AccountServiceTests` established. Never a sleep, and never
`stopThread(0)` — that force-kills via `pthread_cancel`, which aborts under glibc.

## Test the real mouse path

A test that calls a controller's drag API directly (`GraphEditor::beginConnectionDrag` /
`endConnectionDrag`, or a component's own action method) never touches
`mouseDown`/`mouseDrag`/`mouseUp` at all — and those real entry points have their own state
machine. Cover a gesture-driven feature by synthesizing `juce::MouseEvent`s into the real component
callbacks, not by calling the method the callback would have called.

**Why.** `ModuleComponent::mouseUp` gates on `e.getMouseDownPosition()`, which JUCE holds **fixed**
at the original press point for the whole gesture while `e.getPosition()` tracks the live cursor. A
synthetic `MouseEvent` that (wrongly) moves both together makes that gate miss the source jack and
silently no-ops the entire gesture — while a direct-API test of the same feature passes. The same
class of gap applies to any handler that reselects, retargets or changes focus before doing its
work.

`Tests/Macros/MacroPortRealMouseDragTests.cpp` is the template: it drives mouseDown → mouseDrag →
mouseUp on the real `ModuleComponent` callbacks with a correctly-held-fixed `mouseDownPosition`.
`Tests/UI/Graph/DragStateResetTests.cpp`'s `realMouseEvent()` is the shared idiom;
`Tests/Mixer/ChannelFlow/ChannelFlowAutoChannelTests.cpp` is the MIDI analogue, and
`Tests/UI/Settings/MeterColourStopsEditorTests.cpp` drives a Settings widget the same way. A
component built for this exposes small `…ForTest` accessors (selected index, handle bounds, swatch
bounds, handle count) so the test can aim a real press at a real target rather than a hardcoded
pixel.

**The one documented exception is a stock `juce::Slider`.** Hand-built mouse events fed to a stock
Slider reach into platform mouse-capture and cursor code that this repo's own `Component`
subclasses never touch, and hung the mixer fader suite in CI. `Tests/UI/Mixer/MixerFaderTests.cpp`
instead drives the bound `juce::AudioParameterFloat`'s
`beginChangeGesture()`/`setValueNotifyingHost()`/`endChangeGesture()` — the exact three calls
`juce::SliderParameterAttachment`'s internal `Slider::Listener` makes in response to a real drag —
so the undo bracket under test is exercised through the identical listener callback, without going
through Slider's native mouse path.

## Headless test seams

**`juce::PopupMenu` never runs in a test process.** A feature reached only through a menu item
therefore needs the menu's callback body exposed as a real, named method that both the async menu
callback and the test call. `MixerInsertList::moveRow()`/`removeRow()`/`addModule()`,
`MixerSendList::addSendTo()`/`removeRow()`/`togglePreFaderForRow()`/`retargetRow()`, and the
`ChannelFlow` suite's `applyAddTrackMenuChoice` are the established shape: the menu callback calls
the same method, so the two paths can never diverge. A component that owns such a list hands it to
tests through one accessor (`MixerColumnComponent::getInsertListForTest()`).

The same reasoning covers context menus that *are* worth driving end to end: `GraphEditor` and the
track header expose `setShowContextMenuHookForTest` / `setShowCanvasContextMenuHookForTest`, so a
test intercepts the menu the real right-click builds rather than skipping the build.

**`MainComponent::setEditSurfaceOverrideForTest`** is the seam for edit-surface routing.
`resolveEditSurface()` consults the override before any real focus check, so a test can pin which
surface Cmd+C/V/D/X/R act on without needing a real Desktop peer and real keyboard focus — neither
of which exists headless. See [`../timeline/focus.md`](../timeline/focus.md) for what the surfaces
mean.

## The FakeAudioIODevice pattern

`Tests/FakeAudioIODevice.h` is a test-local `juce::AudioIODevice` subclass that opens nothing,
**starts no thread** (`start()` ignores the callback it is handed) and reports fixed numbers — name
"Fake", type "Test", 48000 Hz / 512 samples, settable active input/output channel `BigInteger`s,
latency 64 in / 128 out. A test calls `engine.audioDeviceAboutToStart(&fake)` and
`engine.audioDeviceIOCallbackWithContext(...)` **by hand**, in the order a real device would, with
synthetic input arrays it can assert against — so there is exactly one thread and every block lands
where the test put it. The engine is `HostMode::Standalone` here (that is the mode with a device
callback) but `initialise()` is still never called on it.

**Extend this fake rather than writing a second one.**

## Writing an engine-level timeline test

Use `synth::OfflineTransportDriver` rather than hand-rolling a `processHostBlock` loop. Construct
the engine `Hosted`, `initialise()` it, wire whatever the patch needs — **before** the driver is
constructed, since its constructor calls `prepareForHost`, which prepares the nodes — then
`renderBlocks` / `renderToBeat` and assert on the returned buffer or on the `BlockTimeInfo` stream
the block callback hands you.

At 48000 Hz / 120 BPM one beat is exactly 24000 samples, which keeps expected sample counts
integers. The default patch may legitimately be silent with no MIDI input, so a non-silence
assertion needs a source that runs without MIDI (an `OscillatorModule` is a drone in mono mode)
patched to the graph's Audio Output node.

## Component snapshot smoke tests

`Component::createComponentSnapshot(bounds)` verifies that a component renders without crashing and
produces non-empty pixels, with no real display or window:

```cpp
comp.setSize(width, height);
auto img = comp.createComponentSnapshot({0, 0, width, height});
EXPECT_GT(img.getWidth(), 0);
```

`StatusBarTests::RendersNonEmptyImage` and `ThemeTests::StyledWidgetSmokeTest.*` are the reference
cases. The same call also renders a component to a PNG for visual inspection when a layout bug needs
eyes on it — `ModuleComponentLayoutTests.cpp`'s `AdsrCardRendersToPngForVisualInspection` and
`CurveEditorPaintTest`'s opt-in `CURVE_EDITOR_SNAPSHOT` dump are opt-in, env-gated versions of the
same pattern.

**A test that paints and then reads pixels back creates its image with `juce::SoftwareImageType()`**
— `juce::Image img(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());`. The default
(native) image type is Direct2D-backed on Windows, and on the GPU-less Windows CI runner a
`getPixelAt()` on it reads all zeros, so the assertion fails there only (22 tests did until
FRO242). `createComponentSnapshot` also builds a native image, so sample pixels from your own
software image painted with `paintEntireComponent`, not from a snapshot; a snapshot is fine for
"doesn't crash / has a size" smoke checks and PNG dumps viewed on macOS.

## AppProperties isolation

Tests that read or write `ApplicationProperties` use an isolated temporary directory so they cannot
contaminate the shared settings file across runs. `MainComponent` exposes
`getAppPropertiesForTest()` so a fixture can target a temp dir:

```cpp
// In test SetUp():
auto tmpDir = juce::File::createTempFile("").getParentDirectory()
                  .getChildFile(juce::Uuid().toDashedString());
tmpDir.createDirectory();
// Write a value then verify MainComponent reads it back:
comp.getAppPropertiesForTest().getUserSettings()->setValue("librarySidebarVisible", "0");
// TearDown(): reset to defaults, then tmpDir.deleteRecursively()
```

## Shared settings file reset guard

A headless `MainComponent` built through `newPatchForTest()` has no `getAppPropertiesForTest()`
seam — it hits the real, shared on-disk "Agent Synth" `ApplicationProperties` file, so a persisted
setting leaks into every other such test.

Two RAII shapes exist, both opening the file through `Tests/TestSettingsHelpers.h`'s
`synth::test::userSettingsTestOptions()` — the production `synth::userSettingsOptions()`, never a
re-hardcoded copy (FRO58 replaced seven byte-identical private copies with that header):

- **Save and restore** — `synth::test::PersistedKeysGuard` (same header) snapshots the named keys on
  construction and puts the developer's exact values back on destruction, including "the key did
  not exist". Use it whenever the test writes a key a developer legitimately has their own value
  for (snap division, panel visibility, detached window bounds).
- **Hard reset to the documented default** — `ChannelFlowTestFixture.h`'s
  `ChannelFlowTest::resetKeys()` and `BottomDockActiveTabResetGuard.h`, which `removeValue()` or
  fix only the keys that suite touches, in both constructor and destructor, so a prior crashed run
  cannot leak either. `BottomDockActiveTabResetGuardMDT` resets `"bottomDockActiveTab"` so a
  PNG-snapshot test's Mixer-tab switch cannot leak into a later test's "Timeline is the default"
  assumption.

The Mixer's section hide flags, `bottomDockVisible`, `timelineCountInBars` and Normalize's remembered level
(`normalizeTargetDb`) have a leak check in `Tests/TestMain.cpp` (`SharedSettingsLeakCheck`): a test that changes one
without restoring it fails the run.

A `PersistedKeysGuard` must outlive every `MainComponent` that saw the key: declare it in the fixture and let go of it
after the component is destroyed. A guard local to the test body restores the file first, and the component's own
`PropertiesFile`, which holds the whole set in memory, then writes the test's value back on its next save.

Fonts do not leak between tests: when a test made another look and feel the default, the listener in
`Tests/SilentLookAndFeel.h` restores the plain one and clears JUCE's typeface cache before the next test.

These guards are about tests inside ONE run. Across runs there is nothing to share:
`Tests/TestMain.cpp` gives every run a private settings folder (`AGENTSYNTH_SETTINGS_DIR` when set,
otherwise a fresh `agentsynth-tests-settings-<uuid>` temp folder deleted when the run ends), so no run
ever reads or writes the developer's real settings file (recent projects, the plugin scan list,
preferences) and two suites in sibling worktrees never see each other's keys.
`Tests/App/TestSettingsIsolationTests.cpp` fails if the suite ever resolves to the real folder again.

## Every on-disk path a test writes must go through the override seam

FRO305 (macOS CI's 3-way GTest shard, [`testing.md`](testing.md#ci-sharding-macos)) runs 3 `Tests`
processes concurrently in one job, each with its own `AGENTSYNTH_SETTINGS_DIR`. That only isolates a
shard if EVERY read/write of the settings file and its sibling on-disk stores (Themes, Snippets, AI
local history, the device id, track presets, feedback logs, unsaved-project Recordings) resolves the
path through `synth::userSettingsOptions()` / `synth::userSettingsRootDirectory()`
(`Source/UserSettings.h`) — never a literal re-hardcoded `PropertiesFile::Options`, and never
`juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Agent
Synth")` written out again by hand, however small the second copy looks. FRO305 found three separate
production call sites and roughly thirty test call sites doing exactly that — each one invisible in
an unsharded run (it happens to agree with the real function's answer there) and a real, silent
false failure once a shard's `AGENTSYNTH_SETTINGS_DIR` diverges from the hand-copied literal. A test
that needs to independently VERIFY where a file landed (not just set one up) is the case most likely
to get this wrong, since "assert against the real path" reads as more rigorous than "assert against
the same function under test" — it is the opposite: only the shared function stays right when the
seam gains a new override.

**Why the override is a runtime setter, not a compile-time define.** `userSettingsOptions()` is
`inline` and included from both AppUI (`MainComponent.cpp`, `PluginProcessor.cpp` — compiled once
into the AppUI static library the shipped app AND Tests both link) and Tests' own `.cpp` files that
call it directly. A Tests-only `target_compile_definitions` macro would never reach the
AppUI-compiled call sites (already-built objects; the define is only ever set on the Tests target),
and branching the header on it would give two different bodies for the same inline function in one
program — an ODR violation. `detail::settingsDirOverride()`'s function-local static sidesteps both:
one definition everywhere, gated on a value only `Tests/TestMain.cpp` ever sets (reading
`AGENTSYNTH_SETTINGS_DIR`). Nothing in the shipped app or plugin calls the setter or reads that env
var, so a shipped binary can never be redirected via it — the same "never wired up" guarantee
`Branding.h::resolveApiBaseUrl()`'s `AGENTSYNTH_LOCAL_API_URL` gets by being compiled out of Release
entirely, adapted here because Tests IS a Release build and needs the seam present.

**`Tests` must serve `--scan-plugin` before gtest starts.** The default plugin-scan `ChildLauncher`
re-executes the running binary with `--scan-plugin <format> <file> <token>` (any test whose
MainComponent runs an eager scan without a fake launcher). `Tests/TestMain.cpp` therefore calls
`synth::runPluginScanChildMode()` first and returns its exit code, exactly as `Source/Main.cpp` does.
Without that, each such child re-ran the whole suite, inheriting `AGENTSYNTH_SETTINGS_DIR` and
`GTEST_SHARD_INDEX`, and raced its parent on the same settings file (FRO316): a different
settings-reading test failed in roughly half of shard-1 runs (`BottomDockComponentTests`,
`PluginScanPersistenceTest`, `FocusRegionMainComponentTest`, `MixerOwnPanelTest`), and passed alone.
A test that fails only inside a full run and passes filtered is worth a `ps` for stray `Tests`
processes before blaming test order.

**Why `userSettingsOptions()`'s override works by setting `folderName` to an absolute path.**
`juce::File::getChildFile()` (`juce_File.cpp`) returns an absolute argument as-is, discarding
whatever base it was called on: `if (isAbsolutePath(r)) return File(String(r));`.
`Options::getDefaultFile()` builds the real path as
`"~/Library/Application Support".getChildFile(folderName).getChildFile(applicationName + suffix)`,
so an absolute `folderName` replaces the whole `"~/Library/..."` prefix with the override directory
— on every platform this repo ships for, with no reliance on `$HOME` (which macOS JUCE resolves via
the OS user record, not `getenv`).

**Why `userSettingsRootDirectory()` is a SECOND function, not
`userSettingsOptions().getDefaultFile().getParentDirectory()`.** That expression is a real,
already-shipped location (`~/Library/Application Support/Agent Synth` on macOS — where
`ControllerProfileStore`/`PluginCardLayoutStore` intentionally put a shareable document "beside the
settings file"). Themes/Snippets/History/device-id/feedback-logs/track-presets/Recordings have
always used plain `userApplicationDataDirectory` instead (`~/Library/Agent Synth`, no "Application
Support") — an existing inconsistency `userSettingsRootDirectory()` preserves bit-for-bit rather
than silently unifying, since that would move a live user's Themes/Recordings/etc to a folder
nothing has ever written there before. Confirmed by breakage: a first version of this helper that
returned the settings-file convention here instead failed `DeviceChangeFlowTest`/
`AssetManagerRelinkTest` for real.

A fixed directory name reused across more than one `TEST`/`TEST_F` in a suite (a shared fixture
`SetUp()` root, or a file-scope helper like `resetPanelKeys()`) has the same failure mode one level
up: GTest's sharding assigns individual tests, not whole suites, to a shard, so two tests of the same
fixture can land in different concurrent shard processes and race each other's `deleteRecursively()`
/ `createDirectory()` on that fixed path. Route it through `synth::userSettingsRootDirectory()` too
(shard-isolated when the override is set, the original location otherwise) or suffix it with
`juce::Uuid().toString()` per test the way most of this repo's fixtures already do.

## End-to-end workflow conventions

`Tests/App/E2EWorkflowTests.cpp` constructs a complete `MainComponent` per test. Four conventions
make that work:

- **Coordinate conversion** — components are nested inside `MainComponent`, so connection tests use
  `localPointToGlobal()` to convert port positions to screen coordinates for `endConnectionDrag()`.
- **Relative counts** — the default patch creates around 14 nodes, so every test asserts
  `initialCount + N`, never an absolute value.
- **Module lookup** — `findNewModule(name, initialNodeIDs)` finds only modules added after a
  snapshot, avoiding false matches with default-patch modules.
- **Preset loading** — call `editor().detachAllModuleComponents()` before
  `PresetManager::loadPreset()`, or the load is a use-after-free.

## Sanitizers

CI has two label-gated sanitizer jobs (see [`ci-pipeline.md`](ci-pipeline.md#jobs)): ASAN
(`run-asan`) and ThreadSanitizer (`run-tsan`, FRO188). A change that touches a thread contract — a
lock-free queue, an atomic, a pointer shared across the audio, MIDI and message threads — gets the
`run-tsan` label, and is also built and run locally with `-fsanitize=thread` by whoever makes it. `Tests/MidiRemote/RemoteEngineThreadingTests.cpp` is the suite written to be run that way;
`Tests/Timeline/SpscRingTests.cpp` is the same for the cross-thread rings. `juce::AbstractFifo` is not
TSan-clean (no release/acquire pairing between payload and index), so a new audio/MIDI-thread to message-thread
ring uses `synth::SpscRing` (`Source/AudioEngine/SpscRing.h`); the older `AbstractFifo` rings are being ported.
The MIDI Remote contract is in [`../control/midi-remote.md`](../control/midi-remote.md#threading-the-mapping-table-crosses-threads).
