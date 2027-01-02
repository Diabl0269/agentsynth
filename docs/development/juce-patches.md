# Patches to JUCE

JUCE is fetched by `FetchContent` at a pinned tag (`cmake/DependencyVersions.cmake`) and not vendored, so
a change to JUCE itself is a patch file applied after the fetch. There are six:

| Patch | What it adds | Why |
|---|---|---|
| `cmake/patches/juce-vst3-context-menu.patch` | `juce::VST3PluginFormat::setHostContextMenuExtension(AudioPluginInstance&, std::function<void(uint32 paramId, PopupMenu&)>)` | A VST3 plugin asks the host for a parameter's context menu with `IComponentHandler3::createContextMenu(view, &paramId)`. Stock JUCE drops the `ParamID` and returns only the plugin's own items. With the hook the app appends "Add to card" ([`plugin-card-layout.md`](../control/plugin-card-layout.md#add-to-card-from-the-plugin-window)). |
| `cmake/patches/juce-testmode-window-order.patch` | `static inline bool juce::ComponentPeer::ignoreWindowOrderForHitTests` and `hideWindowsForAutomation` (both default false) | On macOS and Windows `ComponentPeer::contains()` asks the OS (the window server, `WindowFromPoint`) whether another window covers the point, so a window behind others never receives a mouse event. With the first flag true that check is skipped. With the second true (macOS only) every new `NSWindow` has alpha 0, ignores mouse events and has no shadow, `setAlpha` cannot undo that, the peer never calls `activateIgnoringOtherApps:`, and focus is tracked by JUCE instead of the OS (a hidden process is never the active app, so the foreground checks of pop-ups, call-outs, tooltips and key commands treat it as foreground). It also makes `NSViewComponentPeer::sendMouseEnterExit` return at once, so the real pointer crossing a hidden window's edge cannot end a synthetic press (guard: `scripts/tests/juce-patch.test.sh`). Only `--automation` and the `Tests` binary set them ([`test-mode.md`](test-mode.md#hidden-windows)); stock behaviour otherwise. The same patch also fixes a macOS crash, always on: a VBlank callback that destroyed its window left `AsyncRepainter::handleAsyncUpdate` (the next queued event, one per display) and `onVBlank()` (the repaint after the listeners) reading the freed peer. Both now check `ComponentPeer::isValidPeer`; `ComponentPeer::dispatchVBlanksForTests` reproduces it (`VBlankPeerDestroyedMacTests`). It lives here because it shares the peer's `.mm` file and patches must not share files. |
| `cmake/patches/juce-aggregate-null-clock.patch` | A null check in `AggregateAudioDevice::getClockingDeviceUid()` (`juce_CoreAudio_mac.cpp`, macOS) | JUCE calls `CFStringGetLength` on the aggregate's clock-device and main-sub-device properties, which are a null `CFStringRef` for an aggregate with neither (or one another process just destroyed), so `CoreAudioIODeviceType::createDevice` crashed with SIGSEGV at address 0. With the check the uid comes back empty, which `getClockingDevice()` already treats as no clocking device. Guarded by `AggregateDeviceNoClockTests` (`Tests/Engine/`). The other `CFStringProperty` reads in that file (`getUid`, `getName`, `getChannelName`, `propertyValueToString`) go through `String::fromCFString`, which accepts null, so only this one needed the patch. |
| `cmake/patches/juce-vblank-listener-removal.patch` | `VBlankThread::handleAsyncUpdate` loops by index and the dispatcher keeps a mid-dispatch thread (`juce_VBlank_windows.cpp`, Windows) | A VBlank callback that removes a listener (a window moved, hidden or destroyed by an animation) left the loop calling a freed peer: an access violation seen when a popup fades. |
| `cmake/patches/juce-testmode-popup-pointer.patch` | `static inline std::function<Point<float>()> juce::PopupMenu::screenPointerOverride` (empty by default) | A menu window polls the OS cursor on a 20 Hz timer, which test-mode input never moves, so a menu opened with the real pointer over it highlighted the row under the real pointer. While the function is set, every pointer position a menu reads comes from it and the real held-button state is not read. `--automation` installs it from the synthetic pointer ([`test-mode.md`](test-mode.md#pointer-state)); the `Tests` binary installs it per test. Guarded by `PopupMenuPointerTests` (`Tests/TestMode/`). |
| `cmake/patches/juce-button-popup-press.patch` | A popup-menu press (right click, Ctrl-click on macOS) no longer works a `juce::Button`; `setTriggeredByPopupMenuClicks(true)` keeps the stock behaviour | Stock JUCE clicks a button on any mouse button, so a right click added, deleted or toggled things. The press does not draw pressed, repeat or click, and stays refused until its release even if Ctrl is let go first. Opt a button in only when its click does nothing but open a `juce::PopupMenu`. A handler that opens its own menu on a popup press (`ColourSwatchButton`, the track M/S/R) is unaffected. Guarded by `ButtonRightClick` and `ReachSweepShell.ARightPressWorksNoButtonInAnyScene` (`Tests/UI/Layout/`). |

The VST3 patch changes `juce_VST3PluginFormat.cpp`/`.h` and adds one protected accessor to `juce_VST3PluginFormatImpl.h` (in the headless module), does nothing for an instance without a hook, and
never touches AU or any other format. Items the callback adds are re-added below the plugin's own items
(after a separator) with a reserved id, carry their own `PopupMenu::Item::action`, and JUCE runs that action
on the message thread after the menu closes, also in the async path used because the app builds with
`JUCE_MODAL_LOOPS_PERMITTED` off. A plugin's own `executeMenuItem` is never called for them.

## How it is applied

`CMakeLists.txt` passes `PATCH_COMMAND` to `FetchContent_Declare(juce ...)`, which runs
`cmake/ApplyJucePatch.cmake` in the JUCE source root. FetchContent re-runs its patch step on later configures
of the same tree, so the script is idempotent: a patch that applies forward is applied, one that applies in
reverse is left alone, anything else is a hard error naming the patch. `git apply --ignore-whitespace` is used
because JUCE's files are CRLF and a checkout may rewrite line endings; `.gitattributes` marks
`cmake/patches/*.patch` as `-text` so this repo does not rewrite the patch itself. Git is on every runner.
`scripts/tests/juce-patch.test.sh` tests the script against a fixture tree and the real patch against a JUCE
checkout when one is on disk. A JUCE tree with no `.git` of its own (a copied `juce-src`) sits inside this repo, where
`git apply` would skip its files and still exit 0, so both scripts stop git's search at the tree
(`GIT_CEILING_DIRECTORIES`).

Two things bypass the patch step and must be kept in mind:

- **CI caches.** The cached `build/_deps` holds the patched tree, so its key hashes the patch files and the
  apply script ([`ci-caching.md`](ci-caching.md)); the generation prefix was bumped when the patch was added.
  Its `restore-keys` prefix can still restore an older entry whose tree carries a patch's previous revision, so
  `ApplyJucePatch.cmake` resets that patch's own files to the pinned tag and applies it again (the patches touch
  disjoint files; keep it that way).
- **Long-lived build dirs.** FetchContent patches only a fresh clone, so a build dir kept for weeks (the nightly
  scenario run's `build-ci-local`) keeps the revision of a patch it was first patched with.
  `scripts/refresh-juce-patches.sh <juce-src>` re-runs `ApplyJucePatch.cmake` for every patch, and
  `scripts/ci-local.sh` calls it on `build-ci-local/_deps/juce-src` before the script tests (FRO3042).
- **`FETCHCONTENT_SOURCE_DIR_JUCE`.** A source dir given on the command line skips the patch step.
  `scripts/ci-local.sh`'s worktree reuse therefore reuses the main checkout's JUCE only when it already carries
  the worktree's patches ([`local-ci.md`](local-ci.md)). Every configure also runs
  `cmake/CheckJuceSourceDir.cmake`, which fails when a source dir lacks a patch, including a path cached before
  the patch was merged.

## Refreshing a patch (new JUCE tag, or a change to the hook)

1. Copy the two files the patch touches from an unpatched checkout of the pinned tag into a scratch git repo
   and commit them. Keep their CRLF endings (edit with a tool that preserves them).
2. Make the change, then `git diff` there; put the explanatory header block (text before the first
   `diff --git` is ignored by `git apply`) back on top and save as `cmake/patches/<name>.patch`.
3. `bash scripts/tests/juce-patch.test.sh`, then a fresh `cmake -S . -B <new build dir>` so FetchContent applies
   it itself.
