# Test mode

A dev build started with `--automation <port>` listens on `127.0.0.1` and lets a script open a project, click, drag, press
keys, read a control's state and save a PNG of any component. Nothing moves the real mouse or touches the real keyboard,
and no macOS privacy prompt appears (no microphone, no Accessibility, no Screen Recording). It runs next to another
Agent Synth, including your own.

Scripts for it live in [`Tools/ui-verify/`](../../Tools/ui-verify/README.md).

## Flags

| Flag | Effect |
|---|---|
| `--automation <port>` | Starts the server. Port `0` picks a free port, which is what the client always uses. Implies `--no-audio-device` and `--no-keychain`; the client passes both anyway (and sets their environment variables), and refuses a binary built without test mode, since such a build ignores `--automation`, starts normally and asks for the keychain. Use the build of your own worktree. |
| `--settings-dir <absolute dir>` | Every setting and user-data folder of this process (settings file, themes, snippets, history, recordings, the default projects folder, the stretched-loop cache) lives under that directory; installed sound packs stay shared and are only read, unless the directory holds a `SoundPacks` folder: then that folder is the only one searched and downloads land in it (a scenario seeds it with `copyFixture: {name: SoundPacks}` and a `restart`). If that folder also holds a file named `keep-bundled`, the app's own bundled `SoundPacks` (the starter pack) is searched first, so a scenario can start from an empty user folder (`copyFixture: {name: SoundPacksBundledOnly, to: SoundPacks}`). Under `--automation` without it, a fresh temporary directory is used, so a running real instance's files are never shared. |
| `--automation-parent <pid>` | The process that launched the app. The client passes its own pid, so a runner that is killed (`SIGKILL`, a timeout) does not leave the app running: the app looks every second, quits as the `quit` command does (no save question) once that process is gone, and ends itself 5 s later if it is still running. Needs `--automation`; nothing is watched without the flag, so a launch by hand or through `open` is unaffected. An older build ignores it. |
| `--automation-info <file>` | Also writes `{"port":N,"pid":P}` to the file once the server listens. |
| `--automation-visible` | Keeps the windows on screen and focusable, for a person who wants to watch (see [Hidden windows](#hidden-windows)). Without it an automation launch is hidden. |
| `--automation-motion` | Keeps animations on. Under `--automation` they are otherwise switched off, so a click lands in its final state. |
| `--test-account` | Signs the fixed test account in (also `AGENTSYNTH_TEST_ACCOUNT=1`). Only an `--automation` launch of a build compiled with test mode honours it (see [Test account](#test-account)). |
| `--play-after <seconds>` | Presses Play that many seconds after launch (0 to 3600), through the same command as the Play button. Works without `--automation` too: `Tools/ui-verify/idle_cpu.py --real --play` measures a playing app on the real audio device this way, without driving the keyboard. |
| `--stop-after <seconds>` | Presses Stop that many seconds after launch (same rules as `--play-after`). `idle_cpu.py --real --play --stop` uses the pair to measure the app idle again after a play. |

On start the app prints exactly one line to stdout: `AGENTSYNTH_AUTOMATION_PORT <port> <pid>`.

An automation launch also stays off the network and off shared machine state: no update check, no usage statistics, no
eager plugin scan (neither at startup nor when a track header asks for the instrument-plugin list), no MIDI device opened. In the Sounds view, Show in Finder and Copy path are recorded, not performed:
`getState` of `soundBrowser` has `lastRevealedPath` and `lastCopiedText` (with `soundMenuOpen` and `selectedFavourite`
for a sound row's menu), and the file manager and the clipboard are never touched (`synth::testmode::isAutomationRun`).

`AGENTSYNTH_AUTOMATION` defaults to OFF: a build nobody asked test mode for (packaged builds also pass it explicitly in
`.github/workflows/build-artifacts.yml`) only logs that `--automation` is unavailable. `scripts/ci-local.sh` configures it
ON, so its `build-ci-local` app is the one ui-verify drives; a build by hand passes `-DAGENTSYNTH_AUTOMATION=ON`. The server code is compiled everywhere so CI tests and coverage reach it; only the activation
in `Source/Main.cpp` sits behind the option.

## Protocol

One JSON object per line in each direction, one client at a time.

```
-> {"id":1,"cmd":"click","args":{"id":"card:LFO 1","x":40,"y":12},"timeoutMs":5000}
<- {"id":1,"ok":true,"result":{"id":"card:LFO 1","point":{"x":40,"y":12}}}
<- {"id":2,"ok":false,"error":"no component \"nope\""}
```

A malformed line, an unknown command (the reply lists the known ones) or a failing command all answer `ok:false`; the
connection stays open. A command that does not finish within `timeoutMs` (default 30 s) answers a timeout error.

The socket thread does I/O only. Every command runs on the message thread, one short step at a time: a command that has
to wait (`drag`, `openProject`, `waitForIdle`) answers "pending" and is called again a moment later, so the message
thread is never blocked and timers and animations run in between.

## Commands

| Command | Arguments | Result |
|---|---|---|
| `ping` | | `{pid, version}` |
| `list` | `root?`, `depth` (6), `all` (false) | tree of `{id,name,title,type,bounds,visible,showing,children}`; bounds are relative to the main window; without `root`, every showing top-level |
| `click` | `id`, `x?`, `y?` (local, default centre), `button` (`left`/`right`), `clicks` (1/2), `mods` (one of `cmd`,`shift`,`alt`,`ctrl` as a string, or a list of them; an unknown name is an error naming it) | `{id, point}` |
| `wheel` | `id`, `x?`, `y?` (local, default centre), `dx?`, `dy?` (JUCE wheel units; 0.25 is about one notch), `smooth?`, `inertial?` (send it as a trackpad event: a swipe, or its fling), `count?` (400 at most), `everyMs?` (8), `decay?` (1) (a series: `count` events `everyMs` apart, each `decay` times the last, sent in the background so a `glide` films the swipe), `mods` | `{id, point}` |
| `magnify` | `id`, `x?`, `y?` (local, default centre), `scale` (above 1 zooms in: one step of a trackpad pinch), `count?`, `everyMs?` (8) (a series, sent like the wheel's), `mods` | `{id, point}` |
| `hover` | `id`, `x?`, `y?` (local, default centre) | `{id, point}`; moves the pointer there with no button down |
| `resizeWindow` | `id` (any component in the window), `width`, `height` (the content's size) | `{width, height}`; resizes a window with a native title bar, whose corner no `drag` reaches |
| `mouseDown`, `mouseMoveHeld`, `mouseUp` | `id`, `x?`, `y?` (local, default centre), `mods`, `captured?`; `mouseDown` also `clicks` (1; 2 clicks once first and holds the second press of a double-click) | `{id, point}`; one step of a drag each, so other commands can read the app while the button is held. A held move and the release go to the window the press happened in, as the OS sends them, so `x`/`y` may lie past the window's edge (a real pointer leaving the window mid-drag); `captured: false` refuses such a point instead. A scenario that presses also releases: nothing lets go for it |
| `drag` | `from`, `to`, `fromX?`, `fromY?`, `toX?`, `toY?`, `steps` (12), `mods` | `{from, to}` |
| `key` | `keys` (`cmd+z`, `space`, `shift+tab`, `escape`, `up` ...), `target?` | `{handled}` |
| `holdModifiers` | `mods` (names as for `click`; an empty list lets go) | `{mods}`; changes only the keyboard modifiers the app reads as held, keeping the last pointer position and any held mouse button, and sends no event and no `modifierKeysChanged`: a key the OS holds but never delivered to the component. A held drag must notice it from its own frames; it needs `motion: true`. A scenario that holds also lets go |
| `keyDown`, `keyUp` | `keys` (an arrow with its modifiers, `alt+right`), `target?`; `keyUp` without `keys` lets go of all | `{handled}`, `{held}`; presses the arrow and keeps it held: every key hold (`KeyGlideHost`) reads it, with the chord's Shift, Alt and Ctrl, as physically down until `keyUp`, so a scenario can film a held Alt+arrow with `glide`. The hold moves on animation frames, so it needs `motion: true`; `keyUp` also sends a key-up, which ends a hold at once. A scenario that holds also lets go |
| `getState` | `id` | the `list` fields plus `enabled`, `hasFocus`, and per type: Button `text`/`toggleState`, Label `text`, Slider `value`/`min`/`max`/`text` (the readout with its unit) and, on a control whose polarity is a switch, `bipolarMark` (0..1, [polarity-mark](../layout/polarity-mark.md)); a card XY pad `bipolarMarkX`/`bipolarMarkY`/`readout` (names and values)/`drawnReadout`/`cursor` ("x y" in the pad), ComboBox `text`/`selectedId`, TextEditor `text`; a module card adds `selected`, `moduleType`, `title`, `nodeId`, `cableFlowPhase` (the canvas's cable flow-dot phase) and `animationMode` (the Animations mode in force) |
| `screenshot` | `id` or `window`, `path` (absolute), `scale` (1) | `{path, width, height}`; parent folders are created. `id: "screen"` is what a user sees (see [Screen frame](#screen-frame)) and also answers `windows` and `pointer` |
| `openProject` | `path` (a `.agsproj` bundle) | `{name}` once it has loaded; refused while the open project has unsaved changes or the bundle has an autosave sidecar, because opening would ask first |
| `saveProject` | `path` (ends in `.agsproj`), `chat?` (`true`) | `{path}` once written; what the Save dialog runs, without the dialog. With `chat` the open AI conversation goes into the bundle ([A project with its chat](#a-project-with-its-chat)) and the reply adds `messages`; an empty chat fails and writes nothing |
| `snippetFilePick` | `path?` (an absolute file path) | `{path}`; what choosing a file in a snippet's Export... and the Snippets header's Import... dialogs does, without the dialog: both answer `path` (the file to write, the file to read) until the command is sent again with no path |
| `knowledgeFilePick` | `path?` (an absolute file path) | `{path}`; what choosing a file in the Knowledge card's Import... dialog does, without the dialog, until the command is sent again with no path |
| `dropFiles` | `id`, `x?`, `y?` (local, default centre), `files` (absolute paths), `phase?` (`move`, `drop` (default), `exit`) | `{taken}`; files dragged in from outside, through the window peer's own drag entry: `move` holds them over the point (the drop highlight shows), `drop` lets go there, `exit` takes them away |
| `midiFilePick` | `path?` (an absolute file path) | `{path}`; what choosing that file in the Export MIDI and Import MIDI dialogs does, without the dialog (Export MIDI's range question is answered "Whole arrangement"); no path puts the dialogs back |
| `menuCommand` | `title` (the command's menu name, e.g. `Export MIDI...`) | `{}`; runs that app command, as picking its menu bar item does; fails when no command has that name or it cannot run now |
| `skipPluginForNextLoad` | `name`, `bundlePath?` | `{name}`; what answering "Open without it" at launch does (an automation launch never asks): that plugin is switched off for the next `openProject` only, so its card is a placeholder with a Turn on button |
| `systemWillSleep` | | `{suspended}`; what the Mac going to sleep does: every in-process hosted plugin is saved and unloaded (an editor window open on it closes), none when Settings > Preferences > Plugins has the unload switched off. Fails when the window has no sleep guard (only the real app window has one) |
| `systemDidWake` | `delayMs?` (the real 2000) | `{asleep}`, the modules still waiting to reload; what the Mac waking does: each plugin put to sleep reloads as it was after `delayMs` (0 = before the command answers), and an editor window that was open reopens once its instance is live. A `systemWillSleep` that comes first cancels the wake |
| `waitForIdle` | `timeoutMs` (5000), `settleMs` (100) | `{waitedMs}` once no component animation has run for `settleMs` |
| `slowMotion` | `factor` (1 to 20; 1 restores real time) | `{factor}`; every animation that starts afterwards runs `factor` times longer, for filming a motion shorter than the recorder's frame gap. Honoured by `AnimationDriver` (so `KeyedTween` glides, fades and slides built on it); and by `ReorderFramePump::runElapsed` (Edit Layout's on-card glides and fades); other helpers that time themselves (scroll tween, control motion, edge-scroll pump, reorder drag, bottom-dock tab motion) run at real speed |
| `trackPresentedFrame` | `stop?` | `{following, width, height}`; starts (or stops) following what the main window shows, see [Stale pixels](#stale-pixels) |
| `checkStalePixels` | `settleMs` (1500), `tolerance` (6), `ignore` (component ids), `dir?` | `{differing: 0, waitedMs, paints, wholeWindowPaints}` once what the window shows equals a full repaint; fails naming the pixel count and box, and writes `presented.png`, `full-repaint.png`, `differences.png` into `dir` |
| `popWatchStart` | | `{armed, undoSerial?}`; follows the main window (as `trackPresentedFrame` does), keeps a full paint as the "before" picture and copies every frame the window presents for 600 ms from the first one that differs from that picture (at most 40); `undoSerial` is the app's edit serial, see [No-pop check](#no-pop-check) |
| `popWatchCheck` | `ms` (300), `settleMs` (1500), `ignore` (component ids), `tolerance` (6), `dir?` | `{changed, framesSeen, pop, regionX/Y/W/H, regionPixels, intermediateFrames, undoSerialBefore, undoSerialAfter}` (`pop` and the region only when `changed`) once `ms` have passed since the start and no animation is running; fails "not idle" after `settleMs + ms`. A pop writes `before.png`, `first.png`, `final.png`, `differences.png` into `dir` |
| `feedVisual` | `id` (a module card), `kind` (`sine`, `noise`, `silence`), `hz?`, `amp?`, `ms?` (100) | `{buffers, samples, audioSuspended}`; detaches the audio callback and fills the module's scope and spectrum buffers, see [feedVisual](#feedvisual) |
| `audioDevice` | `latency?` (samples), `rate?` (Hz), `block?` (samples), `restart?` (true), `require?` (`{rate?, block?, latency?}`); all optional | `{rate, block, latency, engineRate, engineBlock, engineLatency, blocks, restarts}`; changes the silent device's setup, restarts it, and fails when `require` does not match both the device and the engine, see [Audio device](#audio-device) |
| `audioPump` | `run` (true/false), or `note` (0-127) with `down` (true/false) and `velocity?` (1-127, 100), or `levels` (`{note?, velocities, ms?, releaseMs?, requireRising?, floor?}`) | `{running, blocks}`, or `{levels: [{velocity, rms, peak}]}`; re-attaches the silent device's callback and reports its block counter (`levels` pauses it while it renders offline), see [Audio pump](#audio-pump) |
| `midiInject` | `source` (an input identifier), `bytes` (one whole message, 0-255 each) | `{sent}`; delivers the message as if that MIDI input sent it, see [MIDI inject](#midi-inject) |
| `aiAnswer` | `text` (a patch or edit-plan JSON), `tookMs?` (the answer's time; also saves the chat to History) | `{shown}`; puts one assistant answer into the chat as a provider's reply would be read and previewed, so its edit-plan card can be driven (a test-mode launch has no provider). The AI panel must be showing |
| `aiThinking` | `on?` (true) | `{shown}`; the chat shows Synthy thinking (three LED dots pulsing in turn) as a request in flight does, with no request behind it; `{on: false}` ends it. The AI panel must be showing |
| `songCard` | `phase` (`plan`, `replanning`, `building`, `built`), `plan?` (a plan reply's data JSON; default a 6-section, 5-track plan at 174 BPM in A minor), `steps?` (30), `done?` (12, steps finished while `building`) | `{shown}`; puts a song card into the chat as the build would leave it, see [aiAnswer](#aianswer). The AI panel must be showing |
| `accountUsage` | `state` (`signedOut`, `free`, `pro`), `used?` (0), `limit?` (30 Free, 500 Pro), `periodStart?` (`2026-12-01`) | `{state, used, limit}`; sets the account the AI panel reads (`AIChatComponent::setAccountSnapshotForTesting`), so the title bar usage widget shows the signed-out pill, the pie or the full red pie, see [songCard](#songcard). Needs a test-mode launch; no network |
| `aiServer` | `mode?` (`ok`, `network`, `server`, `quota`, `auth`, `trial`, `stall`), `text?` (the answer when ok), `texts?` (a list: request N gets item N, the last repeats), `delayMs?` (how long an answer takes, `700`), `hosted?` (`true`), `songStepMs?` (`0`), `songChange?` (`keys`, `free`, `nothing`, `refused`) | `{mode}`; stands in for the hosted AI service with no network, see [songCard](#songcard). Needs `--test-account` |
| `cloudHistory` | `titles?` (server row names) | `{scripted}`; stands in for a Pro account's server history, which keeps no songs. Needs `--test-account` |
| `look` | `theme?` (a theme id), `depth?` (`flat`, `soft`, `rich`), `motion?` (`followSystem`, `full`, `reduced`, `off`) | `{theme, depth, motion}`; sets the theme, the Appearance Depth level and the Animations preference while the app runs. Send it before the state to prove: a pulse reads them when it starts |
| `quit` | | quits at once, without the unsaved-changes prompt |
| `requestQuit` | | what the Quit menu item (Cmd+Q) reaches: the app's own quit request, so with unsaved changes the Save / Discard / Cancel question appears first; the native menu and the key itself are not driven |

## Ids

`id` matches a component's `componentID`, then its name, then its title, then what a screen reader says for a showing
component (the only name a pop-up menu row has: `hover {id: "menu > Ungroup"}`, then `key {keys: return}`; a
synthetic click on a menu row chooses nothing), searching every top-level component depth
first and preferring one that is showing. `window` is the main window. `parent > child` searches inside the
first match of `parent`.

A jack is painted on its card, not a component of its own: `card:LFO 1 > jack:out:CV` (or `jack:in:<label>`) names it by
the label the card draws, and a `click` or a `drag` end with no `x`/`y` goes to its centre (`getState` of a jack id answers with its card and an `anchor`, the jack's centre in the card, which the runner uses for a recorded drag), so a card that gets wider does not
strand the step. The MIDI jacks are `jack:in:Midi In` and `jack:out:Midi Out`; Audio Output's inputs are `jack:in:L / Mono`
and `jack:in:Right` (`Right` also names it while the card reads "Right (follows L)"), and Audio Input's outputs
`jack:out:Left` and `jack:out:Right`. Never cable a jack by card pixels (`Tools/ui-verify/tests/test_scenario_click_targets.py`).
The lookup fails, naming what is on top, when another card covers the jack, or the input is drawn on its knob instead.

Module cards carry `card:<title>` (`card:LFO 1`, `card:Oscillator 2`): the auto-numbered title makes two cards of one
type distinct, and a renamed card takes its new title. Add a `setComponentID` only where a component has no stable name;
do not rename existing ones.

A component whose header is included widely does not inherit `StateSource` (it would pull `TestModeStateSource.h` into every file that reaches it; `scripts/check-header-reach.sh` caps that): it calls `synth::testmode::setStateProvider(*this, fill)` from its constructor, with `TestMode/TestModeStateProvider.h` included in the .cpp only, and the state keeps the component's own id (`EQBandStrip` does). Otherwise a component with state worth reading implements `synth::testmode::StateSource` (`addTestModeState`), as `ModuleComponent`
(`selected`, `outOfView`: the card is panned out of the canvas view, so its displays skip their ticks, `moduleType`, `nodeId`, `modHoverChip`: whether the chip stack under a hovered knob (or a dragged mod dot) is drawn, `modHoverChipRows`: its row texts, `macro`: the name of the macro the module sits in, empty when none, `macroPath`: every macro around it, outermost first, as `Outer macro > Nested macro`, `cabledTargets`: the modulation targets with a cable on them, `audioFrom`: the titles of the cards feeding its audio inputs, sorted and comma-separated, `midiFrom`: the titles of the cards cabled into its Midi In, `cabledInputs`: every input jack with a cable, by its label, `cableEnd`, `cableEndOnKnob`, `cableEndGliding`: the first cable end on the card relative to it, whether it ends on a knob and whether an end glides, `cableEnds`: every cable end on the card as `x y` (plus ` knob` when on one) joined by `; `, `modDots`: the titles of the mod dots shown, `landingOutline`: the drag outline shown now as `x y w h`, empty when none, `canvasBounds`: its bounds in canvas coordinates) and
`MacroCardComponent` (id `macroCard`, or `macroCard:<macro name>` for one card among several: `name`, `collapsed`, `members`, `renaming`: its name editor is open; `face`, `faceControls`, `faceWidthStep`, `faceWidth`: a folded macro with a face draws it, with how many controls, its width step and its width; `macroCard:<name> > fold` is an open macro's own fold control, the hull's collapse button; `macroCard:<name> > foldArrow` and `> editFace`, a folded card's fold arrow and pencil; `macroCard:<name> > liveWave`, the wave between its port names; `cardHeaderPanel`, Edit Layout's Header panel, with the rows `Icon`, `Title` and `Between ports`; `macroCard:<name> > faceState`, a hidden child of a faced card: `rings` as `name:position`, `badges`, `automated`; `macroCard:<name> > Poly`, the face's Poly switch) and a hidden child of the mixer panel (id `mixerFocusedColumn`: `focusedColumn`, the title of the column whose focus outline shows, empty when none; `focusedRow` and `focusedRowIndex`, the row the keys are on and its screen-reader text, empty and -1 in column mode; `zonesCursor`, the channel the side pane's list cursor is on while the list holds the keys, else empty; `selectedStrips`, the titles of the strips washed as selected, comma-separated; `outlinedStrip`, the strip whose restore outline after an undo is drawn now; `headerNameX`, where each column header's name starts in its column, as `title:x` in column order) and a hidden child of the mixer panel (id `mixerTopBarRing`: `topBarRing`, the name of the control its key ring is on, empty when off) and the same child of the timeline panel (id `timelineTopBarRing`) and a hidden child of the Controllers tab's surface (id `controllerSurfaceState`: `cells`, every cell as `name:col,row` in the profile; `drawn`, every cell as `name:x,y` as drawn now (trailing the cell while an undo glides it); `moveGliding`) and and a hidden child of the toast (id `toastState`: `severity`, `info`, `warning` or `error`, `message`, `shown`, `actionFocusable`, `actionFocused`, and `focusedOn`, the title, id or class of the component that holds the keys; `scenarios/toast-action-tab.yaml`) and `KeyPicker` (a 1x1 child, id `keyPicker`; the picker itself is `keyPickerPanel`, for screenshots: `auditioning`, `auditionKey`, `previewSoundShown`, `previewSound`, `fitProjectShown`, `fitProjectEnabled`, `playScaleOn`, `playScaleEnabled`) and a hidden 1x1 child of every number field (`CardStepper`; id `<name> state`, for example `Steps state`: `value`, `valueText`, `editing`, `editorText`, `repeating`, and `downX`, `numberX`, `upX`, the centre of each zone in the field's own coordinates) and a 1x1 child of the timeline's Sizing field (id `timelineClipSizingState`: `sizingMode`, `glyph` (the icon's mode name), `caption` (the text shown, empty with labels off), `fieldWidth`) and a hidden child of the timeline's clip lane (id `timelineClipPitches`: `clipPitches`, every clip's note pitches as `Clip 1:60,64;Clip 2:61`; `clipAudio`, every audio clip as `name:assetRef,sourceStartSeconds,lengthBeats,stretchOrigin`; `clipLengths`, every clip as `name:lengthBeats`; `clipLabels`, the text every audio clip draws (a comp clip of a soloed take reads `Take 2 (solo)`); `clipPlayed`, what each audio track plays as the snapshot builds it, `Track:assetRef,startBeat,lengthBeats` (a soloed take replaces its set's comp clips); `litTakes`, the lit stretches of every take lane as `Take 1:0.0-2.0,4.0-8.0;Take 2:` in beats; `clipDrawn`, every clip's rectangle as drawn now, `name:x,y,width,height` (it trails the clip's place while a snapped drag step or a restore glides); `clipGliding`, whether a clip glide runs; `clipWaveform`, every audio clip as `name:none|summary|columns`, the waveform it is drawn with; `waveformSource`, what the last waveform paint drew from: `peaks`, `samples` (exact columns from the audio file), `line` (the sample line) or `none`; `sizingReadout`, the percentage pill an edge drag shows, empty when none; `limitHint`, the text beside the pointer while a drag is held by its section's end, empty when hidden; `copyDrag`, whether a held clip drag is a copy now; `copyGhostFade`, how far the copy ghosts are faded in, 0 to 1; `clipTip`, the tip shown at a clip) and a hidden child of the timeline's clip lane (id `timelineLiveMidi`: a recording MIDI take as the lane draws it; `liveTakes`, `liveNotes` as `pitch@startBeat+length` with `h` on a held note, `liveNoteCount`, `liveLongestHeld`, `liveRollNotes`, the notes the piano roll draws, and `liveRepaints`) and a hidden child of the piano roll (id `pianoRollZoomState`: `pixelsPerBeat` and `pixelsPerSemitone`, its own zoom on both axes, `limitHint`, the section-limit text beside the pointer, `litFixes`, the header buttons lit by Fix clip (`quantise,fit,functions,scale`), `fixGhosts`, the pitches of the dashed notes a pointed-at fix shows (`x` after one that goes), `fixNote`, the line under Functions, `fixTip`, what a lit Fit notes to key says, `fittingKeysShown`, the Scale panel lists the keys that fit, and `clipLoop`, `clipLoopRunning`, `clipLoopWaiting`: Play clip's button is lit, the track's module runs the loop, the loop waits for the song to stop; the drum machine's `drumMachineState` has the same three) and the status bar (id `statusBar` is its state probe, `statusBarStrip` the bar itself, for `record_target`: `message`, the transient or sticky text showing now, empty when none; `voices` and `cpuPercent`, as last shown; `record`, its Record button: `off`, `waiting` or `recording`) and a hidden child of the timeline's transport bar (id `timelineTransportState`: `record`, the same three; `punch`, whether its Punch button is lit; `playing`) and a 1x1 child of the patch canvas (id `modRingPump`: `ringFramesPerSecond`, the frames the modulation rings ran in the last second (on the editor's 30 Hz tick), 0 once idle; `ringFrameCount`; `ringFramesRunning`; `liveRingPaints`, the ring live-layer paints of every card) and a 1x1 child of the timeline's playhead overlay (id `timelinePlayhead`: `frameCount` and `medianFrameIntervalMs`, the frames of the current or last frame run and the median gap of the last 64, and `frameRunning`) do. `getState` also reports a component's `tooltip`
when it has one, so a scenario can check the shortcut a button's tooltip names.
The AI chat's reply strip (id `aiReplyQuote`, hidden when no quote shows) reports `quote` (its chip's text, empty with none), `litCard` (the title of the card lit as quoted or hovered through an answer's link) and `lastRequest` (the text the last request carried to the model, context block included), so a scenario can prove a reply built on the older card (`scenarios/ai-card-reply.yaml`). The corner Reply button is `aiCardReply`, the strip's x `aiReplyQuoteClose`, an answer's link `aiOnTopOfLink`.
The reply chips' row (id `aiWordReplies`, hidden when empty) reports `boxOpen`, `boxQuote`, `boxReply` (the box beside highlighted words), `chips`, `chipTexts` (the replies, ` | `-joined), `marked` (words marked in the chat), `litQuote` (the quote lit by a hovered chip or sent quote) and `lastRequest` (the text the last request carried to the model, blocks included); the box is `aiWordReplyBox` (field `aiWordReplyBoxField`, `aiWordReplyAdd`, `aiWordReplySend`), a chip `aiWordReplyChip` with its x `aiWordReplyRemove`, a sent message's quotes `chatSentWordReplies`, and the marks over a text `chatWordMarks` (`scenarios/ai-word-reply.yaml`; a drag over words is a `drag` inside `chatMessageText`).
Editing a sent message (docs/ai/chat-component.md#edit-a-sent-message-with-versions) reports through a hidden child of the chat (id `aiEditVersions`: `editing` (an editor is open), `asking` (the question shows), `draft` (the new wording), `rows` (the question's rows as `Synthy 1 change ...|You changes by hand`) and `versions` (the switcher as `2 / 2`)); the controls are `aiEditPencil`, `aiEditField`, `aiEditQuestion`, `aiEditGoBack`, `aiEditAskBelow`, `aiVersionPrev`, `aiVersionNext`, `aiVersionLabel` (its `text`) and `aiVersionNote` (`scenarios/ai-edit-versions.yaml`, `ai-edit-versions-keyboard.yaml`).

Point (docs/ai/chat-component.md#point) reports through a hidden 1x1 child of the main window (id `aiPoint`: `active` (Point mode is on), `points` (the chips' points as `1:Filter, Reverb, cable|2:Bass, bars 33-48`), `outlines` (live outlines), `sentOutlines` (those of a message already sent), `candidate` (the part the keys are on), `litNumber` (the point lit by a hovered chip, number or outline, 0 none), `hint` (the hint tab's text) and `badgeScale` (how far the newest badge has grown, 0.8 to 1)); the surface is `aiPointOverlay`, an outline `aiPointOutline:<n>`, the field's + button `aiAddContext` (`menuItems`, `menuOpen`) and the selection chips report `points` too (`scenarios/ai-point.yaml`).
The Sampler map window's keys report through a hidden child (id `samplerMapKeys`: `heldKey`, the key the mouse or the play key holds, -1 for none, and `litKeys`, the keys to light (held, or still clearly audible: a release tail stops lighting its key below -30 dB) as comma-separated note numbers, and `blackKeyPx` / `whiteKeyPx`, the drawn height of a black and a white key); the map itself is `samplerMapBlocks`.
The minimap has the id `minimap` (a scenario clicks it by that id).
Every control's outline in Edit Layout has the id `layoutOutline:<param id>` (`layoutOutline:unison`), so a scenario presses and drops by name, not by a pixel that goes stale when a card's layout changes; `getState` of it reports its `tooltip`, which starts `Drag to move` (a lane card's control: `Drag to a lane slot`) only when the control can be dragged. The mode row, the footer and tab cells are outline-only, so a drag on one does nothing, by design: a scenario that drags first `expect`s that tooltip (`Tools/ui-verify/tests/test_edit_layout_scenarios.py`), and gets a card with freely draggable cells from the fixture `fixtures/edit-layout-rows.agsproj` (an Oscillator with a stored row layout; `edit-layout-rows-edge.agsproj` sits low on the canvas, so the card's bottom and its Drop to hide area are cut off by the view).
The edge-of-canvas marker a held drag shows at the limit of the patch view is a child of the canvas (id `canvasEdgeLimitMarker`: `sides`, the sides it shows as `left,top,right,bottom` in that order, empty when hidden, and `left`, `top`, `right`, `bottom` as booleans; `pastFrame`, the sides marked at the canvas frame's own border because the pointer of a cable or selection-box drag is beyond the frame, in the same order).
A curve editor (the curve window, the shape editor, the LFO and modulation curves) reports through a hidden child (id `curveEditorState`: `points`, the node count, `selected`, the selected count, `cursor`, the cursor node or -1, `topNode`, the node painted on top, `xs`, every node's x in order with two decimals, space-separated, and `ys`, every node's level the same way), and an automation lane (id `automationLaneState`) adds `topBeat` (the point touched last, or `none`) and `beats`, every point's beat in order with four decimals, and `drawChip`, the live chip text of a Draw box in flight (empty when none; the shape window's curve reports the same field on `curveEditorCursor`; the count chip beside the pointer is its own component, `drawPointerChip`, present while shown: `pointerChip`, its text, empty while fading out, `pointerChipAlpha`, and `pointerChipSpot`, which place round the pointer it took, 0 down-right), so a scenario can check where a dragged dot stopped or whether it passed its neighbour.
A text editor reports `text` and `selectedText` (the highlighted part, empty when none).

The tooltip window (id `tooltipWindow`) reports `tipText` and `tipAtPointer`. juce places a tip at the OS cursor, which synthetic input never moves, so `click`/`drag` set the synthetic pointer (see [Pointer state](#pointer-state)) and tips land beside it, not at the user's own cursor; a scenario that leaves a tip up can `expect: {id: tooltipWindow, tipAtPointer: true}`. No tip comes up while a mouse button is held (a held `drag` or `mouseDown`), as under a hand: a tip placed beside the resting pointer would sit over the drop target and take the drop (`scenarios/sound-drag-dwell-no-tip.yaml`).

## Pointer state

Synthetic input goes through the window's peer, so the OS cursor and the OS's live modifier state never move. App code that read them (`Desktop::getMousePosition`, `ModifierKeys::getCurrentModifiersRealtime`, `getMainMouseSource().isDragging()`, `KeyPress::isKeyCurrentlyDown`) behaved differently for a test-mode click than for a hand's: a popover took a press on its own button for a click away, a context menu opened where the real cursor was.

Every such read in `Source/` goes through one seam, `Source/UI/Layout/PointerState.h`: `pointerPosition()`, `currentModifiers()`, `isAnyMouseButtonDown()`, `isPointerDragging()`, `isKeyDown()` and `pointerIn(component)` (the pointer in a component's own coordinates: tooltips, hover and cursor reads use it, never `getMouseXYRelative`). With no synthetic state set they return the real values, so the app is unchanged. `TestModeInput::sendMouse` (and so `click`, `drag`, `hover`, `wheel`, `magnify`) calls `setSyntheticPointer(screenPoint, modifiers)` on every event, with the held keys and the pressed button; `pressKey` holds the key's own modifiers for the duration of the key (`ScopedSyntheticModifiers`). Tests set and clear it the same way (`setSyntheticPointer` / `clearSyntheticPointer`; `Tests/TestMain.cpp` clears it between tests).

Pop-up menus are inside JUCE, where the seam cannot reach: a menu window polls the pointer on a timer and JUCE reads the OS cursor for it, so a menu opened with the real pointer over it highlighted the row under the real pointer (and arrow-key navigation lost the highlight to it). The JUCE patch `cmake/patches/juce-testmode-popup-pointer.patch` adds `juce::PopupMenu::screenPointerOverride`; an automation launch installs it (`usePopupMenuSyntheticPointer(true)` in `startForLaunch`), and it returns the synthetic pointer, or a point off every screen before the first synthetic event, never the real cursor; the real held-button state is not read either. Tests install it per test. Guard: `PopupMenuPointer.AMenuOpenedUnderTheRealCursorHighlightsTheSyntheticRowNotTheRealOne` (`Tests/TestMode/PopupMenuPointerTests.cpp`). Production never sets the hook.

A new read of the pointer or modifiers uses the seam. `PointerStateGuard.NoSourceFileReadsTheOsPointerOrLiveModifiersDirectly` (`Tests/TestMode/PointerStateTests.cpp`) fails for any other file that calls a raw read (`getMouseXYRelative` included); its baseline is empty and stays so. Bug kind: harness-mode-divergence.

## Screen frame

`screenshot` with `id: "screen"` paints the main window and every other visible top-level component of the app (pop-up
menus, call-out boxes, pickers, tooltips, the shape editor window) and composites each at its screen position. The frame
is the union of the main window's bounds and the other windows' bounds cut to the main window's display. Each window is
rendered offscreen like any other screenshot, since the windows are invisible in a hidden run and the OS compositor would
show nothing. The pointer is drawn at the last synthetic mouse position (`click`, `hover`, `drag`, `mouseDown` ...): the
image of the cursor the component under it shows when that is a custom image cursor (the tool cursors built by
`makeToolCursor`, which keeps the picture in a small registry because a `juce::MouseCursor` cannot be read back), else a
white arrow with a dark outline. The reply is `{path, width, height, windows: [{id,x,y,width,height}], pointer: {x,y,kind}}`
with positions in the frame's own coordinates and `kind` `arrow` or the cursor's name (`tool:range`). A window is drawn at its own opacity, so a popup mid-fade (or a leaving picture) shows as faint in a recorded strip. Code:
`Source/TestMode/TestModeScreenFrame.*`. `Tools/ui-verify` films this frame by default and `mark` saves it as proof, see
[Video and saved project](#video-and-saved-project).

## Input

Mouse and key events go through the target's `ComponentPeer` (`handleMouseEvent`, `handleKeyPress`), the entry the OS
itself uses, never into a component's `mouseDown` directly and never through the OS event queue. A drag is one message
thread hop per move, so JUCE's drag threshold, auto-scroll and async repaints behave as they do under a hand.

Stock JUCE on macOS and Windows delivers a mouse event only to a window the OS says is topmost at that point, so a
window behind another app's (or behind a second test-mode instance at the same spot) would get nothing. The app carries
a small JUCE patch for this (`juce-testmode-window-order.patch`, see [`juce-patches.md`](juce-patches.md)): the flag
`juce::ComponentPeer::ignoreWindowOrderForHitTests`, which an automation launch sets at startup and nothing else sets.
With it on, test windows are never raised or moved, and a click only has to land inside the window (else the reply is
"the point is outside the window"). The patch covers the macOS and Windows peers: on Linux a covered window still
misses the click, so that test skips Linux. Keyboard modifiers of a mouse event are set through `ModifierKeys::currentModifiers`
for the duration of the event, because JUCE ignores the flags of the event itself.

## Hidden windows

An automation launch does not disturb whoever is using the machine: no window appears, no Dock icon, and the app never
takes keyboard focus. Unless `--automation-visible` is passed, `Source/Main.cpp` calls `hideAutomationWindows()`
(`Source/TestMode/AutomationHiding.*`) before the first window exists. On macOS that sets the JUCE flag
`juce::ComponentPeer::hideWindowsForAutomation` (second flag of the patch above), so each window is alpha 0, ignores
the real mouse and has no shadow, `setAlpha` cannot undo it, and nothing activates the app; it also switches the
process to the accessory activation policy and holds an `NSProcessInfo` activity for the process lifetime, so App Nap
cannot slow a process with no visible window. The windows are still ordered in and rendered, which is why screenshots
(they render the component) and display-linked animation keep working. Test-mode input goes to the `ComponentPeer`, not
through the OS event queue, so it needs neither visibility nor focus. For the same reason the patch makes the peer drop the
real pointer's tracking-area enter/exit events (`sendMouseEnterExit`) while the flag is set: the OS still sends them to a
window that ignores mouse events, and a real mouse crossing the window edge would otherwise end a synthetic held press
(scenarios such as `sound-key-filter-held-press*`). Because the app is never active, the OS never
reports a window as key and `Process::isForegroundProcess()` is false; the patch therefore tracks focus inside JUCE
(`toFront(true)` gives the window JUCE focus) and counts a hidden process as foreground for pop-up menus, call-out
boxes, tooltips, key commands and the active top-level window. App code that closes something when the app is not in
front uses `synth::testmode::appIsInFront()` instead of `juce::Process::isForegroundProcess()`. Windows and Linux do
not hide anything (the flag is only set on macOS) and build and run as before.

The `Tests` binary does the same right after JUCE starts (`Tests/TestMain.cpp`); `AGENTSYNTH_TESTS_VISIBLE=1` skips it.
`Tools/ui-verify` is hidden by default and takes `--visible`.

An automation run is also silent: `muteAlertSounds()` (called by `hideAutomationWindows()`) makes `AppLookAndFeel::playAlertSound()` a no-op, and the `Tests` binary installs a silent default look and feel before every test (`Tests/SilentLookAndFeel.h`), so a test that presses outside a modal prompt does not play the system beep. the `AlertSoundSilence` tests in `PopupDismissPathsTests.cpp` check both.

## Running in parallel

Any number of instances can run at once (several worktrees, several agents, plus your own app). Per instance:

- its own port (`--automation 0`, never a fixed one) and its own settings directory (temporary unless `--settings-dir`);
- no shared files: settings, themes, snippets, history, recordings, the default projects folder and the
  stretched-loop cache all follow that directory (installed sound packs stay shared and are only read);
- a silent audio device with its own audio thread (nothing is ever heard, no platform audio device type is created), no keychain, no update check, no telemetry, no plugin scan.

Test-mode runs take no test slot (`scripts/lib/test-shards.sh`, which limits the GoogleTest suite's processes). Give each run its own output directory for screenshots (`select_card.py --out`, and
`parallel.py` does this per instance). One thing still shared: the out-of-process plugin scan's temporary folder, which
test mode never starts.

Try it: `python3 Tools/ui-verify/examples/parallel.py`.

## Stale pixels

A `screenshot` paints the component afresh, so it can never show a pixel the screen kept from an earlier frame: a row
that left without repainting where it stood, a flow dot outside the area a tick repaints. `trackPresentedFrame` keeps a
copy of what the main window shows instead: it starts from a full paint, and every paint the window's peer makes
(`MainWindow::paintOverChildren` reports its clip) repaints only that area of the copy, over what was there, as the
screen does. `checkStalePixels` compares the copy with a fresh full paint every 50 ms until they match or `settleMs`
runs out, so motion still running is not a failure and pixels nothing ever repaints are. A channel may differ by
`tolerance` levels: a zoomed canvas half-covers the pixel column at its edge and blends it over what was there, up to 4
levels; a pixel left behind differs by 9 and far more. `ignore` leaves out components that change on their own (a
meter). `differences.png` is the full paint with every differing pixel in magenta. Paints made for a screenshot or the
check itself are not counted.

It sees what JUCE repaints, not what macOS does with it (a backing store that drops a region JUCE asked for is
invisible to it). A scenario turns it on with `stale_pixel_check`, see [Scenarios](#scenarios).

## No-pop check

Anything added, removed or swapped on screen must animate; it never lands in one frame. `popWatchStart` keeps a full
paint of the window and, from the same presented frame the [stale-pixel check](#stale-pixels) keeps, a copy of every
frame the window presents afterwards. `popWatchCheck` waits until `ms` have passed and animations have stopped, paints the
window afresh, and takes the pixels that differ from the "before" picture (outside `ignore`) as the change. A change
**pops** when the first presented frame that shows any of it already equals the final picture there (all but 4 pixels or
1%), or when no presented frame shows it at all. A fade or slide has frames in between (`intermediateFrames`). A colour that changes in one frame (a track dimmed when muted) is a pop too, even when other parts of the change animate: it is one when at least 80% of the changed pixels went from the old colour to the new one in the same frame, with no frame showing a colour between; a real colour fade shows such colours. Only pixels whose old and new colours are more than four tolerances apart count towards the 80%, because a fade between two close colours has no in-between colour the check can tell from both ends. Lines one or two pixels wide do not count either: a focus ring is never eased in the app and comes or goes while the rest of the change animates. A ring that steps a fill in is wider than that, so when the keyboard focus moved during the step the check also ignores the 4 px edge band of the control the ring left and of the one it reached (`focusRingArea` names that area where a component rings something other than itself); the control's inside stays checked. The check
answers either way; the runner decides.

The 600 ms of frames start at the first changed frame, not at `popWatchStart`: on a loaded machine the input is answered late, and a window counted from the start had closed before the motion was presented (`framesSeen` 0 to 2). A real pop is still one frame equal to the final picture, so it fails at any speed. Guard: `TestModePopWatch.AStepWhoseFramesArriveLateStillKeepsThem` and `ALateRealPopStillFailsBecauseItsOneFrameIsTheFinalPicture` (`Tests/TestMode/TestModePopWatchTests.cpp`).

`popWatchCheck` also waits for the window to stop changing (100 ms with no new presented frame, given up on 500 ms after `ms`), because a fade on a VBlank driver, such as the status bar's message, is no desktop animation and a check that ended in its tail started the next watch on a picture still mid-fade (a pop in the undo step of the first action).

A scenario with `motion: true` runs it around every action that can change the window: `click`, `drag` (the whole drag),
`key`, `wheel`, `magnify`, `mouseUp`, `keyUp` and a `glide`'s `do`. Not checked: runner steps (`type` makes text appear per key
by design), `hover`, `mouseDown`, `mouseMoveHeld`, `keyDown`, `holdModifiers`, `openProject`, `saveProject`, `restart`, `quit`, `wait`
and every query. Frames of a `record` video and of a `glide` are still taken before the check. A glide's frames can play
the whole animation out first, leaving the check blind: a pop after a `glide` is ignored only when the check saw fewer
than three presented frames and the glide's own frames, cropped to the changed region, hold three or more different images.

- `pop_check: {off: "<reason>"}` turns it off for the scenario; a bare `false` is refused. A mapping may also give
  `ignore: [ids]` (components that change on their own; the toolbar's Undo and Redo buttons are always ignored), `ms` and `undo: false`.
- `instant: "<reason>"` in a step's arguments (in a `glide`, beside `do`) lets that step pop: a deliberately instant
  change of text, a value, a selection or a caret. The reason is required and is not sent to the app.
- Undo and redo: when the app's edit serial changed during a checked step (an edit), the runner undoes and then redoes (after a step that is itself an undo, Cmd+Z or the Undo button, it redoes and then undoes, so the step stays undone), each under its own watch, and neither may pop (steps `NNu` and `NNr` in the log and in
  `<out>/pop-step-NNu/`). An `instant` step is also instant in its undo and redo. They click the toolbar's `undoButton` and
  `redoButton`, not Cmd+Z, which a focused text field would take as a text undo. Without an undo serial the app
  answers they are skipped and one line says so. The click takes focus, so a name field an edit opened (a new
  section's name) is closed before the next step can type into it: open it again (a double-click) before `type`.
- `Tools/ui-verify/known-pops.txt` lists pops that exist today, one per line: `<scenario> <step>[u|r] <ticket> <reason>`
  (`#` starts a comment; start the reason with an area tag such as `[timeline]`). A pop on a listed step passes with a
  `known pop` line; a listed step that runs and does not pop prints a `note:` to remove its line (a busy run can miss a pop, so it does not fail), and a listed
  scenario or step that does not exist fails too, so the file only shrinks. A pop on any other step fails the scenario,
  naming the region and the PNG folder `<out>/pop-step-NN/`.

## Limits

A test-mode launch renders through `SilentAudioDevice` (`Source/AudioEngine/SilentAudioDevice.*`): a device with one stereo
output that runs its own audio thread at the wall clock's pace (512-sample blocks at 44.1 kHz by default; a scenario can change rate, block size and latency, see [Audio device](#audio-device)) and throws
the samples away. The engine attaches to it as to any device, so voices, meters, the spectrum, the CPU readout, the
playhead and the loop locators (`Tools/ui-verify/scenarios/loop-locators-reach-timeline.yaml`) are fed exactly as in the
app, and nothing is ever heard. The process holds no platform audio device object at all, so the system volume and mute
never matter and no microphone prompt can appear (no real inputs; the user's saved device state is never read or written).

No image comparison against a reference (take a PNG and look at it; [Stale pixels](#stale-pixels) compares the window
only with itself). One client at a time per instance. `waitForIdle` sees component animations
(`ComponentAnimator`) and pending repaints, not a timer-driven effect inside a component; pass `--automation-motion` only
when the motion itself is under test. The fixture `Tools/ui-verify/fixtures/macros.agsproj` is regenerated by a disabled
test, see the ui-verify README.

Edge scroll (a drag held at the edge of the canvas) runs on the display-linked `EdgeScrollPump`, which hidden windows keep driving and which no Animations mode turns off, so it needs no `--automation-motion`;
`Tools/ui-verify/examples/edge_scroll_drags.py` holds each canvas drag at the edge and checks the scroll.

## Audio pump

The silent device is already rendering, so `audioPump` has nothing to start. `audioPump {run: true}` makes sure the
device callback is attached (it re-attaches it after `feedVisual` detached it) and replies `{running: true, blocks}`,
the device's block counter. `audioPump {run: false}` changes nothing and replies the same (the device keeps running, as
in the app). `audioPump {note: 60, down: true}` delivers a note-on (`down: false` a note-off) through
`AudioEngine::handleIncomingMidiMessageFromSource`, the seam every real MIDI input uses, which ends in the engine's MIDI
collector that the audio thread drains into the graph's MIDI input: it reaches the modules that input feeds, as the old
block MIDI did (`Source/TestMode/TestModeAudioPump.cpp`).

`audioPump {note: 60, down: true, velocity: 40}` plays that note at that velocity (default 100). To read the output level,
`audioPump {levels: {note: 60, velocities: [1, 40, 63, 127], ms: 300, releaseMs: 500, requireRising: true}}` renders (at once, not at
the wall clock's pace) each velocity in turn: a note-on, `ms` of audio measured, a note-off, then `releaseMs` to ring out.
The note goes in through every MIDI Keyboard module's key state, so the project needs one cabled into the chain (into Poly MIDI's
Midi input); with none the command fails saying so.
The silent device's callback is paused while `levels` renders offline and re-attached after.
It answers `{levels: [{velocity, rms, peak}]}`, the RMS and peak over both output channels in the measured window. With
`requireRising` it fails, naming the numbers, unless every RMS is above `floor` (default 0.0001) and each is strictly
louder than the one before: "louder as velocity goes up". The Python client has `app.measure_levels(velocities, ...)`;
the maths is `Source/TestMode/TestModeLevel.h` (`Tools/ui-verify/scenarios/velocity-gets-louder-poly-adsr-vca.yaml`).

The device also drives a display that follows the real chain, so a scenario can film a note and then a mute: a Filter's
spectrum (`getState` of `card:<title>`: `filterSpectrumPeakDb`, `filterSpectrumAtFloor`, and a Filter or LFO card's `morphRoomRequests` (times its morph section has asked neighbours for room since its last glide started) and `morphRoomHeight` (the card height it last asked with), and `morphGlideFrames` / `morphGlideLongestGapMs` (the frames of the section's last glide and the longest wait for one, the first counted from the change), `responseFramesPerSecond` / `morphCursorFramesPerSecond` (and `positionFramesPerSecond` on the Wavetable view, id `wavetableDisplay`), the display-rate frames that moved the response curve or the morph cursor in the last second, about the display rate while they move and 0 at rest; the Edit shapes window's hidden child `shapeSpectrumState`:
`spectrumPeakDb`, `spectrumAtFloor`, `spectrumShown`, and `curvePoints`, the window's curve's point count (the main window's own `curveEditorState` is the card's); -80 dB is the floor)
reports the loudest point drawn now. A source cabled into the Filter and `audioPump {note: 60, down: true}` run the same
`ModuleBase::processBlock` path the app uses (`Tools/ui-verify/scenarios/filter-spectrum-mute.yaml`). With nothing
scripted, `Tools/ui-verify/scenarios/silent-device-playback-meters.yaml` plays `macros-osc-track.agsproj` (the default project plays no notes) with the metronome on and expects the
status bar's voice count (`getState` of `statusBar`: `voices`, `cpuPercent`), the Master peak (`masterMeterReadout`:
`peakDb`, -60 is the floor; its loudness is `masterLoudness`: `shortTermLufs`, `integratedLufs`, `momentaryLufs`, -70 is silence) and the playhead to move; `expect: {id, above: {field: number}}` compares a numeric field.

## Audio device

A scenario starts the silent device at a chosen setup with `settings: {audio: {rate: 48000, block: 256, latency: 480}}`
(every key optional; defaults 44100, 512, 0; the runner turns it into a Silent-typed `audioDeviceState` setting, which a
silent launch restores, see [audio-engine](../architecture/audio-engine.md#automation-launch-the-silent-device)). The device
offers 44.1, 48, 88.2 and 96 kHz and blocks of 64, 128, 256, 512, 1024 and 2048; a value outside the list opens at the
nearest one.

`settings: {audio: {inputs: [{name: Test AirPods, transport: bluetooth}, {name: Test built-in, transport: builtin}]}}`
gives the device fake microphones that record silence (transport `bluetooth`, `builtin` or `wired`; the first is the
system default), so the Input box, the Bluetooth microphone warning and the input chooser can be driven. Such a launch
answers how a device is connected from this list and never asks CoreAudio. A silent launch also skips the
microphone permission request when inputs are turned on (`Source/AudioEngine/SilentAudioDeviceInputs.*`, `Tools/ui-verify/scenarios/bluetooth-mic-warning.yaml`).

`settings: {audio: {outputs: 4}}` gives the silent device that many outputs (1 to 32; default 2, named "Left" and
"Right", more are "Output N"), so a mixer channel can be sent to 3/4 ([output-pairs](../mixer/output-pairs.md),
`Tools/ui-verify/scenarios/mixer-output-pair.yaml`).

`audioDevice` changes it while the app runs, so a bug at 48 kHz, with a small buffer, with latency or after a device
restart can be tested (`Tools/ui-verify/scenarios/silent-device-48k-restart.yaml`, `silent-device-latency-readout.yaml`):

- `rate: Hz`, `block: N`: the Audio settings tab's own path (`AudioDeviceManager::setAudioDeviceSetup`), which reopens and restarts the device.
- `latency: N`: output latency in samples (0 to 96000), set on the open device and on the device type so a later device keeps it. Like a driver's number, the engine reads it at the next start, so the command restarts the device.
- `outputs: N`: how many outputs the device has (1 to 32), set on the device type and applied by a restart; a channel on a pair the smaller device lacks falls back to Main.
- `restart: true`: `closeAudioDevice` then `restartLastAudioDevice`, JUCE's path for a device that went away and came back.
- `require: {rate?, block?, latency?, outputs?, openOutputs?}`: fails, naming the numbers, unless the open device and the engine (graph rate and block size, `getOutputLatencySamples()`) both have them; `outputs` and `openOutputs` are the device's output count and how many of them are open.

It always replies the device's and the engine's numbers (with `outputs`, the device's output count, and `openOutputs`), the device's block counter and how many restarts this process made
(`Source/TestMode/TestModeAudioDevice.cpp`). An unknown argument, a rate or block that is not positive, or a launch with no
silent device fails. The status bar's `getState` has `roundTrip`, the drawn "RT x ms" text, which follows the latency.

## MIDI inject

A test-mode launch opens no MIDI device, so nothing a controller sends ever arrives. `midiInject {source, bytes}`
hands one raw message to `AudioEngine::handleIncomingMidiMessageFromSource`, the seam every real input callback goes
through, keyed by `source` as if the input with that identifier had sent it. A Mackie Control profile whose input
identifier is `source` hears it through the MIDI Remote router exactly as from hardware, and its drain tick applies it
within a frame: `{source: "fake-mcu", bytes: [0xE0, 0, 96]}` is a pitch bend on channel 1, the first strip's fader
(`Tools/ui-verify/scenarios/mcu-fader-moves-mixer.yaml`). From the first inject on, `source` also counts as
an open input, so MIDI Remote's Detect hears it on a profile bound to it (`scenarios/detect-types-rows.yaml`). The bytes must be exactly one message; sysex includes its
`F0` and `F7` (`Source/TestMode/TestModeMidiInject.cpp`).

### feedVisual

`feedVisual {id: "card:Filter", kind: sine|noise|silence, hz?: 440, amp?: 0.5, ms?: 100}` writes a burst of that signal
straight into the module's analysis buffers (the scope's `VisualBuffer`, and a Filter's spectrum buffer), with no
source module, so a clip can film a display that moves with sound and then goes quiet: `sine`, then a `glide` whose
`do` is `feedVisual {kind: silence}`, shows the trace rise and fall. It calls the same `pushBlock` the audio thread
calls: no new lock, queue or audio-path code. Those buffers have one writer by contract and the audio thread now always
writes them, so the command first detaches the device callback through the bounce-suspend seam
(`AudioEngine::suspendDeviceCallback`) and leaves it detached so the display holds; `audioPump {run: true}` re-attaches
it. It feeds the display only: it does not run the module's Mute or Bypass (play a note for that). Reply
`{buffers, samples, audioSuspended}`; a module with neither buffer is an error. The noise is seeded, so a run repeats
(`Source/TestMode/TestModeFeedVisual.cpp`; `Tools/ui-verify/scenarios/filter-spectrum-feed-visual.yaml`).

### aiAnswer

A test-mode launch has no AI provider, so no assistant answer ever arrives. `aiAnswer {text}` puts one into the chat
as if the provider had sent `text` (a patch or edit-plan JSON): the same plan extraction and preview a real reply
gets, minus the network, so its edit-plan card can be clicked and typed into. The AI panel must be showing
(`Source/TestMode/TestModeAiAnswer.cpp`; `Tools/ui-verify/scenarios/ai-plan-save-as-preset.yaml`).

`songCard {phase, plan?, steps?, done?, sentMelody?, melodyClip?}` does the same for the song cards (`AIChatComponent::showSongCardForTesting`):
`plan` shows the plan card, `building` the build card with `steps` generated steps of which `done` are finished and the
next is running, `built` the finished card with its details and thumbs (`sentMelody` is the melody clip's name the request carried, and the project's clip of that name, or of `melodyClip`, is the one Show clip reveals; with none in the project the Details say the melody is not in this project); `envelope` (an edit-plan JSON) is then applied to the project and saved with the chat as a built song, so the card has Apply again. The steps fold is `songStepsFold`, its blocks
`songStepBlocks` and `songStep:<n>`, the thumbs `songThumbUp` and `songThumbDown`
(`Tools/ui-verify/scenarios/song-card-steps.yaml`).

`accountUsage {state, used?, limit?, periodStart?}` sets what the usage widget in the AI panel's title bar reads: `signedOut`
gives the Sign in pill, `free` or `pro` the pie (full and red at `used` equal to `limit`), and the details card opens from it
(`Tools/ui-verify/scenarios/ai-usage-widget.yaml`; `ai-usage-widget-shapes.yaml` saves the pill and the pie's round focus ring and hover wash).

`aiServer {mode?, text?, texts?, delayMs?, hosted?, songStepMs?, songChange?}` installs a scripted provider, hosted unless `hosted: false` (a local model), (`Source/TestMode/TestModeScriptedProvider.cpp`), so a
request typed into the chat takes its real path: `ok` answers with `text` (a plan request gets a 7-use plan, and a build
stays running; a `text` plan JSON with a `suggestions` list gets the follow-up row), `stall` never answers (set `settings: {aiRequestTimeoutMs: ...}` for a short wait, `scenarios/ai-notices-no-answer.yaml`), the other modes (`trial`: a 402 `TRIAL_EXHAUSTED`) fail every request that way, after 700 ms. `texts: [..]` answers request N with item N (the last repeats), counted from the call that sets it, so a refused plan can be followed by a valid one (`scenarios/ai-refused-plan-retry.yaml`). A later call changes what the next request
gets. With `songStepMs` above 0 a build streams its steps, each that long, and ends in a song of four tracks (Kit, Bass,
Lead, Keys); a message sent meanwhile gets the change named by `songChange`: `keys` (Keys out and darker notes, 2 uses),
`free` (only Keys out), `nothing`, or `refused`. A Cancel is answered 1.5 s later than other requests, with 3 uses for the build and 1 for a change. The change streams beside the first build, which ends `superseded`
(`Source/TestMode/TestModeScriptedSong.cpp`, `scenarios/ai-steer-song*.yaml`). Sign-in presses then open no window; `accountUsage` plays the sign-in (`Tools/ui-verify/scenarios/ai-notices-*.yaml`).

## Test account

A check that says "sign in" no longer needs a real account. With `--test-account` the app starts signed in as a fixed
account (`test-account@example.invalid`, plan Free): no Google or device sign-in, no keychain item read or written (the
launch is already memory-only), no request to any server (its use count and settings are never asked for). Its access token is a fixed string that is not shaped like a
credential, so no server accepts it: a request that reaches a real host is refused, never charged to anyone. The switch
exists only for a test-mode launch: `isTestAccountLaunch` needs `--automation`, `Main.cpp` sets it behind
`AGENTSYNTH_AUTOMATION`, and `AccountService::signInAsTestAccount()` refuses unless that switch is on and its token store
is memory-only (`Tests/Account/TestAccountStubTests.cpp`).

In a scenario, `test_account: true`; from a script, `TestModeApp(test_account=True)`. The usage widget then shows
the pie, its card holds the email and a Sign out button, and a hidden `accountStatus` label carries the email.

## Generated project

A check with no project can build one: the scenario step `- generateProject: {module: osc}` expands, when the file is
read, into the steps a person takes (open the default project, open the timeline, add a track, type `osc` into the picker,
Return), giving the smallest project that holds that module. `scenarios/test-account-generated-project.yaml` uses both.

## Scenarios

A scenario is a YAML file under `Tools/ui-verify/scenarios/` that replays what a user does and checks what the app then
shows. Run one file or the whole directory (needs python3 with PyYAML and a built app):

```bash
python3 Tools/ui-verify/run.py Tools/ui-verify/scenarios [--app <Agent Synth.app>] [--out <dir>]
```

Each scenario starts its own instance (port 0, temporary settings directory), runs its steps, writes screenshots and a
JSON-lines `run.log` under `<out>` (one folder per scenario when a directory runs), prints one PASS/FAIL line per scenario and a summary, and the exit status
is non-zero when any step failed. A failed `expect` names the field that differed. An app
that ends on a signal or a non-zero exit code by itself, on quit or earlier, fails its scenario too.

A file is a list of steps, or a mapping with `steps:` and optional `settings:` (values written to the instance's settings
file before it first starts, for an install that has to look old; quote a string value such as `animationMode: "off"`, since YAML reads a bare `off`, `on`, `yes` or `no` as a boolean, written as 0 or 1), and `motion: true` to start with `--automation-motion`, for a check that needs a slide or fade to run; see also [Video and saved project](#video-and-saved-project)). A step is one mapping, `- <command>: {args}`: any
protocol command above (`click`, `drag`, `key`, `getState`, `openProject`, ...) with its arguments, plus:

| Step | Meaning |
| --- | --- |
| `type: {text, target?}` | one `key` per character, each sent to `target` when given (a text field of another window, e.g. `name` in the Save Snippet dialog) |
| `wait: {}` | `waitForIdle` |
| `restart: {}` | quit and start again on the same settings directory; fails when the old instance crashed |
| `copyFixture: {name, from?, to?}` | copies `${FIXTURES}/<name>` into `${SCRATCH}/<to or name>`, so a scenario can change a fixture without touching the committed copy; `from` (`~` expanded) copies a bundle outside the repository instead, such as the private Load test project, without its autosave sidecars, and fails the step when it is missing |
| `screenshot: {id?, name}` | saves `<name>.png` in the output folder (default id `window`) |
| `expect: {id, field: value, ...}` | equality on `getState` fields |
| `expect: {id, contains: {field: text}}` | case-insensitive substring |
| `expect: {id, exists: false}` | the component is not there |
| `expect: {count: {prefix, field?, equals}}` | how many ids (or `title`s) in `list` start with the prefix |
| `remember: {id, field?, as}` | keeps a `getState` field (default `value`) under a name; a later `expect` field of `{remembered: name}` compares against it, so a scenario can check that something came back as it was; `{differsFrom: name}` passes only when the field is anything but the kept value (a display that moved). A wanted value of `{atLeast: n}` or `{atMost: n}` bounds a measured number |
| `mcp: {tool, patch?, mode?, arguments?, expect_error?, expect_contains?, max_chars?}` | an MCP client calls one tool of the app's local agent server over its real HTTP transport (after initialize and tools/list), with the address and key read from `getState` of `agentServerToggle`; `patch` names a file in `fixtures/mcp/`. Fails on a refusal unless `expect_error` ([mcp-server](../ai/mcp-server.md)) |
| `mark: {check, name, before_s?}` | proof for one check, see [Proof marks](#proof-marks) |
| `slow_motion: {factor}` | sends `slowMotion` (1 to 20); the runner sets it back to 1 when the scenario ends |
| `glide: {name, do, then?, frames?, crop?}` | sends `do` (one command) and, when given, `then` (one more command, sent straight after it while the first motion still runs: a second Cmd+Z mid-fold), then films the screen `frames` times in a row (4 to 80, default 12, 0.1 s each) and saves `proof/<name>-strip.png`; see [Proof marks](#proof-marks). `do` goes in as one command, so a `drag` inside a `glide` lands at once and films static frames ("filmed no motion"): film a drag as a plain `drag` step and `mark` after it |

`stale_pixel_check: true` (or `{ignore: [ids], settle_ms: 1500}`) follows the window from launch and runs
`checkStalePixels` after every step that can change it (not after `wait`, `expect`, `getState`, `list`, `screenshot`, or
while a `mouseDown` is held), so a step that leaves pixels behind fails there, with the three PNGs in
`<out>/stale-step-NN/`. Pair it with `motion: true`: without motion nothing animates, and most stale pixels come from
an animation's last frame. Under motion a step that opens a menu or starts a slide may need a `wait: {}` after it.

`${FIXTURES}`, `${OUT}` and `${SCRATCH}` (the run's temporary settings directory) are replaced in every string. An `expect` is retried for `within_ms` (default 500), so a repaint
that is still settling is not a failure and one that never arrives still is.

### Video and saved project

Two more scenario options leave what someone needs to look at a run in seconds, beside its screenshots:

```yaml
record: true          # <out>/<scenario>.mp4
record_target: {id: randomizeRangePicker, scale: 4}   # optional: film this component (zoomed) instead of the main window
save_project: end     # <out>/end.agsproj, saved after the last step
save_project_chat: true   # optional: with the AI chat in it
steps: ...
```

`stub: ollama_stall` starts `Tools/ui-verify/fixtures/ollama_stall_stub.py` (a model server on 127.0.0.1:18935 that lists one model and never answers) for the run and stops it after, so a scenario with `aiProvider: ollama` never waits on a server someone forgot to start. `stub: ollama_answer` starts `ollama_answer_stub.py` (127.0.0.1:18936), which lists one model and answers every structured chat with `fixtures/ollama_answer_plan.json`, a fixed edit plan, so a scenario can type an ask and get a real plan card.

`record` takes a [screen frame](#screen-frame) (the main window, every other window of the app and the pointer) after each step that can change the window, joined by ffmpeg, so it needs no Screen
Recording permission and works on hidden windows. It has no sound: for an audio check, attach an offline render's WAV.
`record_target` films one component instead; `scale` renders it larger. Each frame holds 0.8 s. The protocol answers one command at a time, so a recorded `drag` is sent as `mouseDown`,
`mouseMoveHeld` per move and `mouseUp` with a frame after each (0.1 s each, ten a second): the same gesture, only slower
in real time, along a hand's path (see [Realism rules](#realism-rules)). A drag whose two ends are the same component is sent to that component in its own coordinates (so it also works in a window of its own, such as a shape window). A drag with an end outside the main window (a shape dropped from the main window onto the shape window's map, `scenarios/filter-shapes-window-drop-filmed.yaml`); `scenarios/filter-shapes-drop-map-curve-pick.yaml` drags a shape from the Sounds list onto the Filter card's map and curve view with held-mouse steps in the main window is filmed too: both ends resolve to screen coordinates (every `getState` `bounds` is relative to the main window's corner, whatever window the component is in), the press goes to `from`, and each move and the release go to `to` as `captured` steps, so the composited frame shows the shape in flight over both windows. Without ffmpeg
the run prints a warning and still passes. A failed scenario keeps both: they show what went wrong. `save_project` is a plain
name (it cannot leave `<out>`), overwrites the last run's bundle and fails the scenario if the save fails. A file the project names inside the run's scratch folder (the own copy of a fixture pack instrument, say) is copied into the bundle's `Samples/` and named by a bundle-relative path, because the scratch folder is deleted when the run ends; without that the saved project opened with an empty instrument.

### A project with its chat

`save_project_chat: true` (or the command `saveProject: {path: ..., chat: true}`) writes the open AI conversation into the bundle as `review-chat.json`. Opened in a build made with `AGENTSYNTH_AUTOMATION=ON`, that project shows the AI panel open on the conversation, its cards ready to try, with the caret in the message field: use it for any check a person makes in the chat. The app needs no `--automation` for it:

```bash
open -a "<the build's Agent Synth.app>" "<out>/end.agsproj"
```

macOS hands an opened project to the app the same way whether it was running or not, so try both. Add `--args --settings-dir <absolute dir>` to a cold start to keep your own settings and History out of it. What comes back and what does not: [history.md](../ai/history.md#a-chat-inside-a-project). `scenarios/ai-review-chat-reopens.yaml` drives a save, a new start and the reopened cards.

### Proof marks

`- mark: {check: N, name: <slug>}` (N an integer of 1 or more, `name` lower-case letters, digits and dashes, unique in the
scenario; anything else is refused when the file is read) is the moment a check's claim is on screen: put it while the menu,
picker or hover it shows is still open. It takes one screen frame held 1.5 s, saves it as `<out>/proof/<name>.png` (also
with `record` off) and, once the video is written, cuts `<out>/<scenario>-<name>.mp4` from 2.5 s before the frame to 3 s
after it (4 to 6 s when the video allows; needs ffmpeg). The run log gets a `mark` line with the still and clip, and the
summary lists both. An optional `before_s: N` (a number above 0, at most 30) starts the clip N s before the frame instead of
2.5 s, ends it when the frame's hold ends and lifts the 6 s cap, so one mark placed after a multi-step walk films the whole walk
(each recorded step is one 0.8 s frame; start the clip after the setup steps). Beside the still it saves `<out>/proof/<name>.ax.json`, the showing controls at that moment
(`{controls: [{id, name, title, type}]}`, from `list`), so a review can check that a control a check names is on screen;
a `list` that fails only prints a warning and leaves no dump.

A motion check needs the motion itself on film, not one frame of it: a step records one frame, so a 220 ms slide caught
after its click shows a blur held for 0.8 s. Send the click as `glide: {name: slide, frames: 14, do: {click: {...}}}`: it
takes no frame of its own after the command, films `frames` screen frames back to back (about 90 ms apart) and tiles them
into `proof/slide-strip.png` (`crop: {x, y, w, h}` limits the strip to the part of the frame that moves, two to a row).
A motion shorter than about 250 ms (a 160 ms colour fade) falls between frames that are 90 to 180 ms apart, but each
recorded frame stalls the message thread, and a stalled frame moves an `AnimationDriver` animation on by one 16 ms step:
`frames` frames cover only `frames` x 16 ms of it. So a 160 ms fade is already filmed in ten steps by a default glide of 12
frames with no `slow_motion` at all, and a factor of N needs about 10 x N frames (the limit is 80, so keep N at 2 to 3 for a
160 ms motion); `slow_motion: {factor: 8}` on a 12-frame glide filmed a quarter of the fade and popped to the end colour
(the FRO1946 macro clip). A glide after `slow_motion` therefore waits for the animation to finish, takes the landed frame
and fails when its last frame still differs from it on more than 30% of the pixels the glide moved: "glide <name> ended
mid-motion: lower the slow_motion factor or raise `frames`"; the two frames are saved as `proof/<name>-last.png` and
`-landed.png`. Say in the check text when the clip is slowed. A glide fails when its
frames (inside its `crop`, or the whole frame) hold fewer than three different images: "glide <name> filmed no motion: the
crop misses the change or the motion is faster than the frames; fix the crop or add slow_motion". Mark a glide that is
deliberately instant with `instant: "<reason>"`. `crop` is in pixels of the filmed frame, so under `record_target` with a
`scale` it counts scaled pixels of that component, not window coordinates.
A `mark` after a glide cuts its clip from that glide (the first glide since the previous mark): it starts three frames
(0.3 s) before the glide's first frame, ends when the mark frame's hold does (no 4 s minimum, no 6 s cap), and is cropped to
the glide's `crop` and scaled up to at least 720 px on its long side, so a small lane fills the frame (a glide with no `crop`
gives the whole frame). The mark fails when, inside that crop, the frames from just before the glide to the mark frame hold
fewer than three distinct images besides the first and the landed one ("mark <name>: its clip shows glide <g> with only N
distinct in-between frames"), unless every glide since the last mark is `instant`. Move the pointer off the region
(`hover`) before the mark so a tooltip never covers it. A mark with its own `before_s`, or with no glide before it, is cut as
described above.
Then `wait`, and put the `mark` on the landed state, never mid-motion. Start the clip in the state the check starts from
and end the scenario in it too, so the `save_project` bundle opens there. Read the strip before attaching the clip.

A check of a static state (a selected dot, a tag's position) puts its mark right after the click that changes the screen
(click the dot, open the picker). With `record`, a `click` first films the pointer approaching: four `hover` frames
from 60 px up-left of the click point, 0.1 s each (`approach: false` on the step skips it; a click point outside the
main window is sent as it is), so the clip holds the before, the approach and the after, which the review needs at least
four distinct frames of. If there is truly nothing to see, the review says why there is no video.

To add one: copy the closest file, start the file with a comment naming the bug and the steps a user takes, and give each
check an id from `list` (add a `setComponentID` or a `StateSource` field where the component has none, never rename an
existing id). A UI change that moves or renames something a scenario uses updates that scenario in the same change, and a
regression that came back gets a scenario that fails with the fix taken out. The runner's own logic is covered by
`scripts/tests/ui-verify-run.test.sh`, which needs no app.

**Running every scenario.** Scenarios are not run in CI, so layout changes break some silently. `bash
Tools/ui-verify/run-all.sh --app <Agent Synth.app> --out <dir> --jobs 3` runs all of them (about 50 minutes; `--only <glob>`
for a subset), writes `<dir>/results.txt` and the failing names to `<dir>/failures.txt`, and exits 1 on any failure. It must run
outside the sandbox (the app binds a port). Use 3 workers: 4 give spurious pop and motion failures. The real pointer may sit over
the window: a menu reads the synthetic pointer ([Pointer state](#pointer-state)). `Tools/ui-verify/known-failing.txt` lists the few that fail
today, each with its ticket; it only shrinks.

## Realism rules

The runner keeps a scenario close to a hand and a real app, so a check that passes here does not fail in a person's
hands (the harness-mode-divergence bug kind). Each rule has an opt-out that states a reason; a bare `true` is refused.

| Rule | What fails | Opt-out |
| --- | --- | --- |
| A recorded `drag` is a hand's path | none: the moves tremble up to 1.5 px across the line, run 6% (3 to 14 px) past the target and come back, and go outside the window when the target is near its edge, as `captured` moves; the last move and the release are exactly the target. Only the `drag` command does this: explicit `mouseDown`/`mouseMoveHeld`/`mouseUp` steps are sent as written (a section strip drag follows the timeline Snap, so write the release point on the grid). The seed is the scenario name and step number, so a run repeats | `straight_drags: "<reason>"` (the plain line) |
| A step may not freeze the app | an input command (`click`, `key`, `wheel`, `magnify`, `hover`, `mouseDown`/`mouseMoveHeld`/`mouseUp`, `keyDown`/`keyUp`, `drag`) whose answer takes over 400 ms, measured from sending it to the app's answer, before any `waitForIdle`; the failure names the step and the command. A `drag` command gets 40 ms more for each move, and the limit grows with the machine's load when it is about to fail (the larger of the 1-minute load average per core and a live reading of how long a short spin of the runner waits for a CPU; 1 on an idle machine), so a run beside builds does not fail for a busy machine | `max_step_ms: {ms: N, reason: "<why>"}` |
| `feedVisual` fills no chain | a scenario that feeds a visual (also inside a `glide`) and checks an id or field naming `mute`, `bypass`, `note` or `voice` does not parse | none: check Mute, Bypass and notes in a scenario with a played note and no `feedVisual` |
| The audio is back at the end | none: when a `feedVisual` detached the audio callback, the runner sends `audioPump {run: true}` after the last step (before `save_project`), so the end state is the app's | none |
| A click reaches its component | a `click` or `mouseDown` whose point is under another window of the app (a pop-up, a picker): the screen frame's `windows` list, main window first and later ones on top, says which window a click at that point reaches; a window that holds the whole target is the target's own, and `tooltipWindow` lets the pointer through | `click_through_windows: "<reason>"` |
| The saved project reopens as checked | after a scenario with `save_project` passes, the runner stops its app, starts a fresh one (a new settings folder holding the scenario's `settings:`, the same launch flags), opens the saved bundle and runs the scenario's last `expect` steps again (the trailing `expect`s, with `wait`, `mark`, `screenshot`, `getState`, `list` and `remember` skipped over). A difference fails with the check, what it read before saving and what it reads after the reopen. Fields that only say what the window shows (`showing`, `hasFocus`, `bounds`, `tooltip`, `selected`, ... `UI_ONLY_FIELDS` in `runner_reopen.py`) are not compared, nor are checks on a component of the view (an editor or pop-up a fresh app does not have open: `UI_ONLY_IDS`; one that is missing after the reopen is skipped unless it is a `card:`) or a `count` of anything but cards; a scenario whose last checks are all of that kind starts no second app | `skip_reopen_check: "<reason>"` |
| A project outside the repository is copied first | an `openProject` path that is not under `${FIXTURES}`, `${SCRATCH}` or `${OUT}` does not parse: `copyFixture: {name: x.agsproj, from: <path>}` makes the copy (without autosave sidecars) and the scenario opens `${SCRATCH}/x.agsproj`, so a run never changes or autosaves beside someone's own file | none |
| A fixture is opened as the run's own copy | an `openProject` of a path under `${FIXTURES}` opens a copy in the run's settings folder, without autosave sidecars, so the app never autosaves beside the committed fixture and a leftover sidecar there cannot make `openProject` refuse the bundle for every later run | `Tools/ui-verify/tests/test_run.py` |

Scenarios that broke a rule before it existed are listed in `Tools/ui-verify/known-realism-fails.txt` (`<scenario> <rule>
<ticket> <reason>`, rule `stall`, `covered` or `reopen`): the run prints a note instead of failing. The file only
shrinks. Guards: `Tools/ui-verify/tests/test_runner_realism.py`, `test_runner_reopen.py` and `test_real_window.py`.

### A loaded machine

A run beside builds and other runs answers late, shows the pop watch too few presented frames and leaves a glide's frames
after its motion. None of that is the app's, so the runner reads the machine (`runner_load.py`: the larger of the 1-minute
load average per core and `contention()`, the wall time of a short CPU spin over its CPU time, 1 when idle, at most 8) only
when a check is about to fail, and then:

- the stall limit and the redo-against-undo allowance grow by it;
- an `expect` that ran out of `within_ms` waits `within_ms` times the reading in all;
- a scenario that failed while the reading is 1.5 or more is run again on a fresh app, up to three runs (`runner_retry.py`),
  and the output says so. A real pop, stall, missing fade or wrong state fails every run, so it still fails; a watch that was
  blind on a busy machine sees the animation on the next run.

An idle machine reads 1: every limit is as written, there is no retry, and a failure is final. Guard:
`Tools/ui-verify/tests/test_runner_load.py`.

### Real window

A hidden launch cannot show focus, what a visible window costs in CPU or the keys the OS delivers. A scenario marked
`real_window: true` runs in a real window: the app starts with `--automation-visible` and `--automation-motion`, and its
`key` and `type` steps are sent to the app's process through the OS (`real_window.py`: System Events brings that pid to
the front and presses the key, so the terminal needs Accessibility permission and the run must be outside the sandbox).
Mouse steps still go through test mode. It is a mode of `run.py`, not a separate tool, and it takes the keyboard and the
screen, so it runs only when someone has asked and nobody is there:

- `run.py <dir> --real-window` asks for it; without the flag every `real_window` scenario is reported `SKIPPED` with the
  reason (not a failure, and the exit status is unchanged), so the default run skips them.
- The user must be away: no keyboard or mouse input for `--idle-seconds` (default 300; macOS `HIDIdleTime` from
  `ioreg -c IOHIDSystem`), or `AGENTSYNTH_USER_AWAY=1`, which an unattended launcher sets. The check is made before the
  first real-window scenario and holds for the rest of the run, because the run's own keys reset the OS idle time. If the
  idle time cannot be read and the variable is unset, the scenario is skipped.
- Use it only for what hidden mode cannot show: focus and key routing (`hasFocus`, a shortcut the OS handles), the CPU of
  a visible window (`cpuPercent` in the status bar), keys the menu bar sees. `scenarios/real-window-settings-key.yaml` is
  the example (Cmd+, from the OS opens Settings). No existing scenario is marked yet; mark one only when its claim is
  one of those three.

## Tests

`Tests/TestMode/`: protocol parsing, launch flags and policies, id lookup, synthetic input through a real peer, the
server over a real socket (including shutdown with a client connected), every command, a module card's state, and the
committed fixture.
