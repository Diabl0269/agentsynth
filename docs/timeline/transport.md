# Timeline Transport Bar

`Source/UI/Timeline/TimelineTransportBar.h/.cpp` (`synth::ui::TimelineTransportBar`) — return to start, play/stop,
record, loop, metronome, count-in, BPM, Tap and time-signature controls, and the position readout,
left-aligned in the transport-bar strip. The snap combo stays docked right
([view](view.md#snap-divisions)); the edit-tool strip sits immediately left of it
([edit-tools](edit-tools.md)).

## Layout and glyphs

Every playback button is a [neutral chip](../layout/chrome.md#neutral-chips), 28 x 24 px and centred in the bar, 4 px
from the next: return to start, play/stop, record, loop, metronome and [Follow](playhead.md#follow-playhead). 12 px
further on come the two editable labels, the song key and the readout. Follow is the panel's button, lent to the bar.

**No SVG assets.** Every button but Follow is one `GlyphButton`, a neutral `ToolbarButton` that draws its own glyph
(`paintOwnGlyph`). The
glyphs are plain `juce::Path` shapes in `Source/UI/Theme/IconGlyphs.cpp` — a triangle/square for
play-stop, a circle for record, an open arc with an arrowhead for loop, a filled ellipse notehead
plus a `juce::Rectangle` stem for the metronome. This mirrors the `Source/UI/CLAUDE.md` rule that themes
never swap typefaces: a one-off shape for a single caller does not earn a new icon asset either.

**Glyph geometry: one centred square, always.** Every glyph is drawn inside the button's shorter
side, inset by `kGlyphInsetRatio` (24%, in `IconGlyphs.cpp`) on each edge — never a fraction of the *width* applied to
both axes, which flattens all four glyphs once the strip gets short. Everything scales off that square (the
loop arc's stroke and arrowhead, the note's head and stem), so the row stays legible at any strip
height.
`Tests/UI/Timeline/TimelineTransportBarTests.cpp::GlyphButtonsShareOneSizeAndGap` pins the size
and the gaps at both the full strip height and a shorter one.

## A narrow bar folds

When the bar cannot hold every control, the ones that do not fit shrink and fade out and a **More** button (three dots,
at the right end, before Dock back) grows in. They give way in this order: the position readout, Tap, the song key field,
Return to Start, clip sizing, Follow, the metronome, Snap, the snap value, the edit tools, Loop, Record. Play/Stop, the tempo, the
time signature, the side pane button and Dock back never fold.

More opens a menu of exactly what is folded, in bar order: on/off controls (Record, Loop, Metronome, Follow, Snap) are
switch rows, the readout row cycles its display, Tap taps, values and modes (tools, snap value, clip sizing, follow mode) are submenus, and the song key picker and
the metronome options grow from More. Shortcuts keep working, the key ring stops on More (and moves there if its control
folds), and MIDI Learn outlines are drawn only on controls on show.

Nothing is ever drawn over anything else while this happens. Each control takes only its present part of its width
and gap: a leaving one gives its room up as it shrinks, so the ones that stay glide over with no jump, and one coming back
grows into room that opens as it goes. Leaving controls get only the room the staying ones leave, which keeps them apart
while the bar is still narrowing (a side panel sliding in). Under Reduce Motion nothing shrinks: what leaves goes at once
and what arrives fades in; with Animations Off both land at once.

The list and its order are the `add()` calls of `TimelinePanelComponent::initTransportFold`
(`TimelinePanelTopBar.cpp`): a new control on the bar is one row there, with its width and its menu entry.
`planTransportFold` (`Source/UI/Timeline/TransportRowFold.h`) is the pure rule. Widths are the resting ones, so a caption
sliding never folds or unfolds anything. Tests: `TransportRowFoldTest` in `Tests/UI/Timeline/TimelineBarLayoutTests.cpp`.

## Record red

An engaged record button is a chip filled with `TimelineTransportBar::kRecordRedArgb` (`0xFFE53935`), its dot in the ink
that reads on it, **whatever the theme's accent is**, and themes may not override it.

**Why.** A hardware record LED is red on every desk; drawn in a cyan or green accent, "armed" stops
reading as armed at all. It is the one colour on this bar that is not a theme token — every other
lit button (play/stop, loop, metronome, Follow) is `colors.accent`. Idle record is an outlined dot on the plain ground,
not a dim red one. The button sets it with `ToolbarButton::setLitColour`.

A press on one of these buttons leaves Space to the song: see
[Space on a focused button](../development/accessibility.md#space-on-a-focused-button).

## The transport is the truth

Every button click and every editor commit reads `TransportService::getPositionSnapshot()` **at the
moment of the action**, rather than from a value this bar remembers between polls:

- **Play/Stop** — one `GlyphButton` whose glyph flips between the two icons on `getToggleState()`.
  The click reads `getPositionSnapshot().playing` to decide `play()` vs `stop()`, so it works
  correctly even if nothing has polled `updateFromTransport()` since the last click.
- **Loop** — the click reads the CURRENT `loopStartPpq` / `loopEndPpq` off the snapshot and
  re-posts `setLoop(start, end, !looping)`. `TransportService`'s own construction default is
  `[0, 4)`, so "no bounds ever set" and "preserve existing bounds" fall out of the same one-line
  handler — there is no separate "default bounds" case to maintain.

  The loop range has a second consumer in the Export Audio dialog (see
  [`architecture/audio-engine.md`](../architecture/audio-engine.md#bounceexport)):
  `MainComponent::promptExportAudio` reads `loopStartPpq` / `loopEndPpq` off a fresh snapshot to
  decide whether "Current loop range" is offered as a bounce range whenever the region is
  non-degenerate, and seeds from it when it is selected. The offer does not depend on the loop
  being ARMED — a disengaged loop still names a real span, and `TransportService` always carries a
  valid `[start, end)`, so there is no separate "locators unset" state to detect. A bounce unloops
  for the duration and hands the region back. Read-only: the dialog never calls `setLoop` itself.
- **BPM label** — a `juce::Label` (`setEditable(false, true, false)`, the same double-click-to-edit
  idiom as the track-name label) whose `onTextChange` calls `transport->setBpm()` — always accepted
  (clamped to `[TransportService::kMinBpm, kMaxBpm]` inside the service), so there is no revert
  case. It is also **draggable**: a nested `BpmDragLabel` overrides `mouseDown` / `mouseDrag` to
  turn vertical movement into a live `setBpm()` call, ±1.0 BPM per 4 px (±0.1 with Cmd held, for
  fine adjustment), anchored to the snapshot's BPM at `mouseDown` so the gesture is reproducible
  from the anchor plus total delta regardless of how many `mouseDrag` calls land in between.
  Double-click and drag are independent gestures: JUCE dispatches `mouseDoubleClick` separately
  from `mouseDown` / `mouseDrag` / `mouseUp`, so overriding the latter three does not disturb
  `Label`'s own `editDoubleClick` handling.
- **Time-sig label** — the same double-click idiom; parses `"N/D"` and calls `setTimeSignature(n,
  d)`, which validates numerator `1..64` and a fixed denominator set (`1/2/4/8/16/32`) and returns
  `false` **without posting anything** on rejection. The label then reverts to whatever the
  snapshot is CURRENTLY reporting, not a remembered value — a rejected edit never touched the
  transport, so the snapshot is already the last known-good time signature.
- **`updateFromTransport()`** — the drive seam, called from the panel's 10 Hz poll. It resyncs the
  play and loop button visuals and the two labels' text from the snapshot, so a Space-bar play
  triggered elsewhere reflects here within one tick, but skips a label mid-edit
  (`Label::isBeingEdited()`): `Label::setText()` unconditionally discards an open editor's
  contents, so a poll landing mid-keystroke would otherwise fight the user's own typing.

## Editable labels take their colours from the theme

**An editable `juce::Label`'s editor does NOT inherit the app's `TextEditor` colours**, and the
mechanism is worth knowing before adding a third one — without the fix below, both fields above
type white on white on every light theme.

`Label::createEditorComponent` copies `Label::textWhenEditingColourId` /
`backgroundWhenEditingColourId` / `outlineWhenEditingColourId` onto the new editor's
`TextEditor::textColourId` / `backgroundColourId` / `focusedOutlineColourId` — but only for ids
that `isColourSpecified()`, and `LookAndFeel_V4` **does** specify `textWhenEditingColourId` from
its own default-scheme white. So a themed `TextEditor::textColourId` is set correctly and then
clobbered by V4's white on the way in.

`AppLookAndFeel::applyTheme` therefore sets all three Label editing ids, plus
`CaretComponent::caretColourId`, which V4 leaves black and therefore invisible on a dark theme.
That covers every editable label at once — these two and the track-name label. A raw
`juce::TextEditor` (the clip-rename and marker-rename editors) is unaffected either way: it reads
`TextEditor::textColourId` straight off the LookAndFeel. Pinned by
`TimelineTransportBarTest.InlineFieldEditorsTakeTheirColoursFromTheTheme`, which asserts the TOKENS
in a light and a dark theme so the fix cannot regress into a second hardcoded colour.

## Song key field

After the tempo and time signature sits the Key field, which shows and sets the song key and opens the key picker:
[`song-key.md`](song-key.md). It reads the key from `TransportService::getDocumentState()` on the same 10 Hz poll
as the labels.

## Position readout

`TransportReadout` (`Source/UI/Timeline/TransportReadout.h`) shows the playhead position in one of three modes: "Bars
and beats", "Time" (`position / song length` in minutes and seconds) or "Both bars and time" on two lines. A click, Return on the focused readout, or
the rebindable "Cycle Time Display" action steps through them; the choice is the user setting `transportTimeDisplay`, so
it survives a restart. Its box has one fixed width and the digits are monospaced, so no mode moves the controls beside
it, and a switch cross-fades the old lines into the new.

**Time comes from the tempo map** (`TransportService::getTempoMap().secondsFromBeat`), so tempo changes and ramps count.
The song length is the end of the last clip. `formatClock` rounds once and then splits, so no part reads `60`.
The text is drawn in the theme's monospaced family (`juce::Font::getDefaultMonospacedFontName()`, which
`AppLookAndFeel::getTypefaceForFont` resolves to `theme.type.monoFamily`).

**The ruler reads in the same mode** at every zoom, and its right-click menu sets it too
([ruler](ruler.md#bars-time-or-both)).

**Bars and beats:** `TimelineTransportBar::formatBarBeat` is a static, pure helper: `"BAR.BEAT.TICKS"`, 1-based bar
(zero-padded to 3 digits), 1-based beat, ticks = 1/960 of a beat, with `beatsPerBar = tsNum * 4 / tsDen`. Pinned in
`TimelineTransportBarTests.cpp::FormatBarBeatTable`.

The readout repaints **only when its text changes**; it has no timer of its own and moves when the bar is polled.
`getReadoutRepaintCountForTest()` is the test seam.

## Tap tempo

The Tap button (after the BPM label), the rebindable "Tap Tempo" action and Return on the ringed BPM label all call
`TimelineTransportBar::tapTempo()` (Space or a double-click still types a value). From the second tap of a series the
tempo at the playhead is the mean of the last eight intervals (`synth::TapTempo`, `Source/Transport/TapTempo.h`),
rounded to a tenth and clamped to the transport's range, through `setBpmAt`, the same edit the BPM label makes, so a
tempo lane behaves the same. A pause of two seconds ends the series, and a held key taps once. The button, pressed on
mouse-down, flashes once per counted tap and the BPM digits ease to the new value. A whole series is **one undo step**:
`MainComponent::recordTransportStep` folds a tempo-only step into the latest one while both came from the same series.
A narrow bar folds the Tap button into More (see "A narrow bar folds") before the tempo or time signature.
Both actions ship without a key.

## Recording

**Recording is the one control the bar is not authoritative over.** Whether a take actually
captures anything, and onto which track, is something only `MainComponent` can see — it owns the
`TimelineDoc`. The record button's click computes `!getToggleState()` and reports that as *intent*
through `std::function<void(bool)> onRecordToggled`; it never flips its own toggle state.
`setRecordingState(bool)` is the ONE thing that ever does, called back by the owner with the real
outcome, and it is set the same way **regardless of whether anything is armed** — the indicator
reflects record-ON, not "a take is capturing".

**Record also starts playback** (Preferences, Timeline category, key `recordStartsPlayback`, default on — the convention of
Cubase, Logic, Pro Tools, Reaper and Ableton). Off, pressing Record from a stop only engages recording; the transport is
left alone and the take starts when the user presses Play. A MIDI take is armed at once with punch-in 0:
`MidiRecorder::captureBlock` is a no-op while the transport is stopped, so nothing records until Play, a relocation before
Play cannot drop notes, and the playing -> stopped edge commits it as usual. Audio takes are deferred, because their captures would
record the stopped input: the indicator waits (an outline, [punch.md](punch.md#recording-by-playing)), a status message says to press Play, and the 10 Hz poll re-enters
`handleRecordToggle(true)` once the transport rolls, so the take begins up to one poll (about 100 ms) after Play. The count-in
only applies when Record itself starts the transport. With punch on, only the punch range records ([punch.md](punch.md)). Pressing Record again cancels either kind with nothing recorded. The record
button's tooltip follows the preference ("... implies Play" / "... the take starts when you press Play"). Already playing,
the preference changes nothing.

`MainComponent`'s implementation, installed in `initialiseCommon()`:

- **ON does NOT require an armed track.** It iterates `timelineDoc.getTracks()` for the first armed
  MIDI track that records every input (`Track::recordsEveryMidiInput`) — first-armed-wins among those —
  and adds every armed MIDI track with [an input of its own](#recording-from-one-input)
  (`collectMidiTakeTargets`). **Every armed audio track** records too, each from
  [its own input](#recording-audio-from-each-tracks-input). Either way the transport rolls: **record implies
  roll** (a DAW convention — the record button starts the transport if it is not already playing) and
  `setRecordingState(true)` fire unconditionally. MIDI targets call
  `midiRecorder.startRecording(targets, currentPpq)`; the audio takes are resolved, and their files chosen,
  *before* the transport moves (`resolveAudioTakes`) — a request that cannot be honoured (no Audio Output to
  tap for Whole mix, or a take file that cannot be created or opened) must not leave the transport rolling —
  and then start their captures (`startAudioTakes`). Record-on also tells the engine at once
  (`AudioEngine::setRecordingEngaged`) so a track [monitoring](tracks.md#monitoring) on Auto keeps hearing
  its input when the transport starts.

  **With nothing armed**, the transport still rolls and the indicator still lights, identical to
  Play plus a lit record indicator; no take of either kind starts, and
  `statusBar.showMessage("Recording started - no track is armed")` explains the silence. Arming a
  track *mid-roll* does not retroactively start a take either: `TimelineDoc::setTrackArmed` has no
  listener watching for this, so the user has to stop and press Record again once something is
  armed.
- **OFF** — a button click, or the 10 Hz poll noticing `playing -> stopped` while
  `midiRecorder.isRecording()` (the user hit Space or Stop instead of the record button). Both
  routes go through one `MainComponent::commitMidiRecording()`: `midiRecorder.stopAndCommit(doc,
  undo)`, then `midiRecorder.hadOverrun()` → `statusBar.showMessage("Dropped MIDI events during
  recording")`, then `setRecordingState(false)`. One choke point means the explicit and the
  auto-commit paths can never diverge — see
  [`architecture/app-wiring.md`](../architecture/app-wiring.md#app-wiring--who-owns-the-timeline-and-every-hook-that-keeps-it-in-step)'s `MidiRecorder` wiring entry
  (hook 5) for the full ordering. With nothing armed there was never a take to commit, so OFF just
  turns the indicator back off.

`AudioEngine::setMidiCaptureSink(&midiRecorder)` is the other half of the app-level wiring, feeding
`MidiRecorder::captureBlock` from `AudioEngine::renderNextBlock`'s one collector-merged buffer, plus
the per-device copy below. See `Tests/Timeline/MidiRecorderTests.cpp` for the model-level coverage and
`Tests/UI/Timeline/TimelineTransportBarTests.cpp` for the button-to-commit path.

### Notes appear while a MIDI take records

While a take records, its notes are drawn on the lane as you play and a held note grows with the playhead; the
document is still written once, at Stop, in one undo step.

- **One event list.** The message thread moves the audio thread's ring into the take's event list
  (`MidiRecorder::drainLive`, `Timeline/MidiTakeLog.h`) on every 10 Hz poll, whether or not the timeline is shown, and
  on every playhead display frame. `stopAndCommit` drains the rest into the same list and pairs it with the same
  `pairNotes`/`takeClip` that `livePreview()` uses, so the notes drawn are the notes committed (pairing, clip bounds,
  loop passes). Draining during the take also means the ring only has to hold the events between two drains, so a long
  take no longer runs into `kRingCapacity`.
- **A held note.** The audio thread adds a position mark to the ring after every block (where the take is and which
  loop pass it is in; a full ring drops a mark without the overrun warning). A note still held ends at the newest mark
  in the preview and, at Stop, in the clip, so a note held through Stop keeps the length it was drawn with. A note
  whose release (or the take's position) is in a later loop pass than its start ends at the loop end it was struck in,
  so a note held across the wrap is never cut short or negative, wherever in the next pass it is let go (a note let go after a locate back gets the floor); every loop
  pass adds its notes to the one clip. A played note keeps its exact length; only a held or loop-closed one is floored
  at `kMinNoteLengthBeats`.
- **Drawing.** `LiveMidiTakeLayer` (a mouse-transparent child of the clip lane) draws each target's clip in the live
  audio strip's look (the track's colour, translucent), the body spanning the whole beats the clip will get, with the notes placed
  as a committed MIDI clip places them (pitch down the row, or a Drum Kit's shown pads). It refreshes from the playhead's
  display frames (`TimelinePlayheadOverlay::onDrawnBeat`) and repaints only what changed: a held note costs the sliver it
  grew by. When the piano roll's open clip is on a track the take records into, the roll draws the same notes as boxes
  on its grid, coloured as the roll colours notes (by velocity and scale, not by track). `commitMidiRecording` clears the
  layer in the tick the clip lands (`land()`), and a picture of the lane as it was fades out over the clips
  (`FadeOutPicture`, 110 ms), so the take turns into its clip instead of popping.
- **Tests.** `Tests/Timeline/MidiRecorderLivePreviewTests.cpp` (preview equals commit, held note, loop wrap and passes,
  one undo step, the ring cap, and an audio-thread / message-thread run meant for `-fsanitize=thread`) and
  `Tests/UI/Timeline/TimelineClipLane/LiveMidiTakeLayerTests.cpp` (what it draws, the sliver repaint, clear, the piano roll drawing only its open clip's track). In test
  mode, `Tools/ui-verify/scenarios/live-midi-take-notes.yaml` records `midiInject` notes and reads the
  `timelineLiveMidi` state (`liveNotes`, `liveNoteCount`, `liveLongestHeld`, `liveRollNotes`, `liveRepaints`).

### Recording from one input

Each MIDI track has an input ([the Input row](tracks.md#the-input-row)): a device (or all MIDI inputs)
and a channel (or any). The default, all inputs and any channel, is exactly the old behaviour, so
an existing project records as it always did.

- **Who records.** A take has up to `MidiRecorder::kMaxTargets` (16) targets. The first-armed track
  that records every input (when the first-armed-wins search above picked a MIDI one) is one; every
  armed MIDI track with its own device or channel is another, in document order. So two players on
  two controllers, each armed into their own track, record at once. An audio take can run beside
  them, and the 10 Hz poll and a device change commit both kinds.
- **What each target hears.** A target on all inputs reads the collector-merged buffer, filtered by
  channel when it has one. A target on one device reads that device's notes only, filtered by channel
  when it has one. Every target that matches gets its own copy of a note.
- **Where the device comes from.** The merged buffer has lost which input a message came from, so
  the engine keeps a second, per-device copy of note on/off: `MidiInputSources`
  (`Source/AudioEngine/MidiInputSources.h`). One lock-free `AbstractFifo` lane per device identifier,
  handed out on the message thread the first time the identifier is seen (when the input opens, or
  at record start) and never recycled, so each lane has one producer: that device's driver thread.
  `handleIncomingMidiMessageFromSource` pushes into it right beside the collector, after the bounce
  and MIDI Remote early-outs, so a note is in a lane exactly when it is in the merged stream. The
  device callback drains every lane, recording or not, into one block of callback-relative sample
  positions, placed by the message's timestamp the way `juce::MidiMessageCollector` places it (a gap
  longer than a block is squeezed into the block; a note older than a second is a backlog from a
  paused device and is dropped). Every render pass of that callback hands the recorder the slice of
  the block it renders, so a sliced callback records each note once, at its own beat;
  `renderNextBlock` then empties the block, so a hosted or bounce render never sees it. Nothing on
  the MIDI or audio thread locks, allocates or logs.
- **A device that is not connected.** Its lane is reserved at record start, so it records nothing
  until it comes back, and then records at once (same identifier). It never falls back to every
  input. In the plugin there is no hardware, so a device target records nothing; a channel-only
  input still works there.
- **Commit.** `stopAndCommit` pairs notes per target and adds one "Take" clip per target that
  captured anything, all inside one `recordTimelineChange`: one Record press is one undo step for
  the MIDI takes (an audio take beside them is its own step, as before).

Tests: `MidiRecorderInputFilterTests.cpp` (filters, the lanes, and a device-thread / audio-thread /
message-thread run meant for `-fsanitize=thread`), `TrackMidiInputRecordTests.cpp` (end to end
through `MainComponent` and the device callback, sliced and not), `TimelineDocTrackMidiInputTests.cpp`
and `TimelineRoutingPaneInputTests.cpp`.

### Recording from a canvas module

A track's input can also be a module on the canvas: a sequencer or the on-screen keyboard
([the Input row](tracks.md#the-input-row)). It is a target like a device: same channel filter, same punch and loop
rules, same single undo step.

- **Where the notes come from.** They exist only while the graph renders. Each module some track listens to has a lane
  in `CanvasMidiSources` (`Source/AudioEngine/CanvasMidiSources.h`), and `ModuleBase::processBlock` copies the note
  on/offs it sends out into it, on whichever render thread that is. After the graph, `renderPass` hands the lanes to
  `MidiRecorder::captureCanvas`. A recorder block is therefore `captureInputs` (before the graph), `captureCanvas`
  (after it), `endBlock` (latches the punch and marks the position), so both kinds are held to the same pass.
- **Beats.** A sequencer starts a step on the first whole sample after its beat. The recorder puts a canvas note within
  one sample of a 1/960 beat on that beat, so a step on the punch-in is kept and a clip lines up with the grid. A note
  from a device is never moved.
- **Lanes.** 32, handed out by `setWanted` on every `publishTimeline`, by module uuid. A lane stays with its module
  after the last track lets go of it and across a delete and undo; it moves to another module only when all are taken,
  after the running callback is waited for. A source number is never given out twice. A 33rd module records nothing.
  512 notes per pass fit; more sets the take's overrun flag.
- **A deleted module** records nothing until undo brings it back.
- It works in the plugin too: the module is in the patch, not on the host.

Tests: `CanvasMidiRecordingTests.cpp` (exact beats sliced, with track workers, over a loop and a count-in; the lanes and
their threads), `MainComponentCanvasMidiInputTests.cpp` (picked, recorded, deleted, undone, saved) and
`MidiInputPickerTests.cpp`.

### Recording audio from each track's input

Each audio track has an input ([the Input row](tracks.md#audio-tracks)): No input (the default), one device input
or a stereo pair, Whole mix, or another track. One Record press records every armed audio track at once
(`MainComponentAudioTakes.cpp`), one `AudioTake` each in `MainComponent::audioTakes_`:

- **A device input** records exactly that input, straight from the device (or the host), beside the graph: the
  engine's `synth::InputTakeRecorder` (up to 16 slots at once) is fed the device-input snapshot every render pass,
  anchored at the transport sample like the Rec Tap. What you hear while playing went through the graph, so an
  input take is placed with the same round-trip latency (`getRecordingLatencySamples`: input + graph + output).
- **Whole mix** records the master through the `RecordTapModule` spliced before Audio Output, as every audio take
  used to. The tap is one take, so only the first armed Whole-mix track records it; a second says so.
- **Another track** records that track's sound: its instrument and its mixer channel's inserts, fader, pan and
  mute, as a stereo take, beside every other armed track. The source's `ChannelStripModule` is armed with a live tap
  (`setLiveTapBuffer`) pointing at a fixed stereo buffer of a strip slot of the same `InputTakeRecorder`
  (`startStripSlot`); `AudioEngine` pushes those buffers into their writers right after the graph renders
  (`pushStripSlots`, same block start sample as the device slots) and clears them, so a block the strip did not run
  records silence. The source is an internal one with no round trip through the device, so the only
  latency taken off is the delay of the source's own effects up to its strip (`synth::PathLatency`). A source track that was removed or has no mixer channel records nothing and the status bar says so
  ("Rec: its source track was removed", "Rec: its source track has no mixer channel"); one channel feeds at most one
  take per press. At commit every strip is scanned and disarmed (an undo mid-take may have rebuilt the graph).
- **Nothing to record from.** No input, or an input that is not connected (picked on another device, or turned
  off), records nothing for that track, and the status bar says why ("Vox has no input - pick one in the side
  pane", "Vox: its input is not connected"). The other tracks still record.
- **Take files** never collide: `chooseTakeFiles` skips numbers already given to another take of the same press.
  If any take cannot open its file, the whole press is refused and every file of it deleted.
- **Commit.** `commitAudioRecording` stops every take, places each one through the rate, tempo and latency frozen
  at record-on, and adds every clip in ONE `recordTimelineChange`: one undo step for the press's audio. The live
  recording strip is drawn per take, from its own peaks (the tap's or its recorder slot's).

Wait-for-Play, the count-in and a device change mid-take behave as for a single take. Tests:
`InputTakeRecorderTests.cpp`, `TakeCaptureWriterTests.cpp`, `MainComponentAudioTakesTests.cpp`,
`TimelineDocTrackAudioInputTests.cpp`.

## Return to Start button

The leftmost glyph button (a bar with a left-pointing triangle). A click runs the app's own
`transportReturnToStart` command through `TimelineTransportBar::onReturnToStart` (wired in
`MainComponent::wireTimelineRecordToggle`), so the button and the shortcut or MIDI action share one
locate-and-track-nudge path; with no hook wired it just calls `locateBeat(0)`. Like the command it
relocates only and never stops playback. It is a `GlyphButton` like the others, so it is
keyboard-focusable, draws the accent focus ring (`paintFocusRegionOutline`) and carries a title and description
for screen readers (every glyph button has a title now) plus the tooltip "Return to Start". It is not a MIDI Learn
target — the command has no assignment surface on the bar, and `collectPickCandidates` still lists only the
six learnable buttons. No shortcut is bound by default, so the tooltip names none.
Tests: `TimelineTransportBarReturnToStartTests.cpp` (bar) and
`ShortcutManagerTransportActionsTests.cpp::ReturnToStartButtonLocatesToBeatZero` (through `MainComponent`).

## Transport actions

Record has two entry points into the same gate. `AppCommands::transportRecord`
(`MainComponentCommandTable.cpp`) is a command-dispatched action a controller hardware button, or
a Settings-rebound key, can invoke via `ApplicationCommandManager::invokeDirectly`. It reaches
`handleRecordToggle` by calling `getRecordButton().triggerClick()` — the SAME button the mouse
clicks, so both entry points hit the identical armed-track gate above; there is no second, looser
path.

`transportPlay` / `transportStop` / `transportReturnToStart` call `TransportService` directly:
play and stop are guarded on the current snapshot so each is idempotent, and return-to-start is
`locateBeat(0)` with no implicit stop. The cursor moves (`transportNudge*Beat` / `*Bar`), loop
jumps (`transportJumpToLoopStart` / `transportJumpToLoopEnd`) and marker jumps
(`transportJumpToNextMarker` / `transportJumpToPreviousMarker`) also relocate through
`locateBeat` without changing play state; see `Source/Transport/TransportNudge.h` for how nudges
fired inside one audio block accumulate, and `Source/Transport/MarkerJump.h` (same accumulate
state, searching `TimelineDoc::getMarkers()` for the nearest marker ahead of / behind the current
position — never wrapping past the first or last). `transportToggleLoop` and `transportToggleMetronome` reuse
the loop and metronome buttons' own `triggerClick()` the same way `transportRecord` reuses
Record's — see [`shortcuts.md`](../control/shortcuts.md#transport-family) for the full action-id table. All
of them ship unbound by default except `togglePlayback` (Space) and `transportToggleLoop` (L), which work from every focus region.

## Gliding the cursor

With the timeline focused, **holding Cmd+Left / Cmd+Right** glides the cursor (the transport position, the
thing the cursor nudge actions move) back or forward. Two rebindable Timeline actions, `timelineGlideBack`
and `timelineGlideForward`, resolved by `TimelinePanelComponent::keyPressed` like the panel's other keys.

- **Motion.** With snap on, a hold starts at four grid steps per second, so a coarse grid (1/1) sets off
  quickly and a fine one (1/32) gently (1/16 starts at one beat per second; snap off also
  starts at one beat per second). It then eases in (cubic) to a cap of eight bars per second, reached two
  seconds after the glide starts; a grid so coarse that its start speed passes the cap simply starts at the cap.
  The grid is read when the key goes down. The position is the exact integral of that speed
  (`synth::CursorGlide`, `Source/Transport/CursorGlide.h`, clock-free), so it does not depend on the frame
  rate.
- **Tap versus hold.** Nothing moves for the first 150 ms. A key released inside that window is a tap: one grid
  step (the next grid line in the direction pressed) with snap on, one beat with snap off. A tap settles to
  its target.
- **Release.** Acceleration resets on key-up. With snap on the cursor settles to the nearest grid line over
  140 ms (`easeOutCubic`); snap applies to this final landing only, never to the motion before it. With snap
  off it stops where it is.
- **Key repeat** from the OS is swallowed: only the first key-down starts the ramp.
- **Key up** is seen through `keyStateChanged` and `modifierKeysChanged` on the panel, and every frame also
  checks whether the key and its modifiers are still down, so a release that never reaches the panel (focus
  moved mid-hold) still ends the glide. Releasing Cmd first ends it too. On macOS an arrow key's state comes
  from the window server (`physicalArrowKeyDown`, `Source/UI/Timeline/CursorGlide/PhysicalKeyState.cpp`), not
  `KeyPress::isKeyCurrentlyDown`: Cocoa drops the key-up of a Command chord, so JUCE fakes one straight after
  the key-down and would end every Cmd+arrow hold as a tap. Other keys, and every key off the Mac, use JUCE's
  state.
- **Frames.** `TimelineCursorGlide` (`Source/UI/Timeline/CursorGlide/`) runs a `ReorderFramePump` (the shared
  VBlank `AnimationDriver`) while a key is held, and another for the settle. No free-running timer; nothing
  runs when idle. The settle lands at once when the panel is not on screen.
- **Moving the position** goes through `locateTransportTracked` on the same `TransportNudgeState` the nudge
  actions use (`MainComponent` hands the panel its own via `setTransportNudgeState`), so a nudge fired during
  or just after a glide builds on the glide's target. While playing, the glide scrubs: each frame relocates
  the transport, and playback continues from wherever the key is released.
- **In view.** Every move calls the follow-playhead page flip (`pageViewToShowBeat`), regardless of the Follow
  Playhead toggle: that toggle governs playback, and a cursor you are steering must stay visible. It is skipped
  while the piano roll is open (the roll has its own view).

There is no button, so there is no hint bubble; the actions appear in Settings > Shortcuts under Timeline.

## Locate glide

An explicit jump (Option+1 / Option+2 to the loop locators, Return to Start, Jump to Loop Start / End, Jump to Next / Previous
Marker, a marker picked in the command palette) glides the *drawn* cursor from where it was to where the sound now is over
160 ms (`easeOutCubic`, `PlayheadLocateGlide`); the audio jumps at once. The code that asks for the jump arms the glide
(`TimelinePlayheadOverlay::armLocateGlide`) and the playhead overlay uses the arm on the next locate it sees; a locate nobody
armed (the ruler scrub, the Cmd+Left / Right cursor glide, which locate every frame) jumps at once, and so does a jump under
Reduce Motion or Animations Off, or with the panel off screen. While playing the glide lands on the cursor's held place (the line
stays on a locate's target until the sound reaches it). With the transport stopped the overlay runs frames for the glide and
then stops them. Page follow pages to the target at once; Smooth follow follows the drawn cursor, so the view glides with it.

## Right-click MIDI Learn (FRO133)

Each of the six learnable buttons (`TimelineTransportBar::GlyphButton`) carries its own MIDI Learn
menu on right-click, the same "MIDI Learn '<name>'..." / mapped block shown on every other learnable
surface ([`midi-remote-ui.md`](../control/midi-remote-ui.md#right-click-midi-learn--coverage)), but
the target is an **action** id, not a graph parameter — the bar stays graph-free, exactly as the
rest of this doc describes: `TimelineTransportBarMidiLearn.cpp`'s `actionIdForGlyph()` maps
Play/Stop → `"transportTogglePlayStop"`, Record → `"transportRecord"`, Loop → `"transportToggleLoop"`, Punch → `"transportTogglePunch"`,
Metronome → `"transportToggleMetronome"`, Tap → `"transportTapTempo"` — the same ids this section documents above,
so a mapping learned here and a keyboard shortcut rebind in Settings can never disagree about which
command a button drives.

A right-click opens the menu and never toggles playback/record/loop/metronome: no `juce::Button` in the app
acts on a popup press ([`juce-patches.md`](../development/juce-patches.md)).

`TimelineTransportBar::onMidiLearnRequested`/`onMidiForgetRequested`/`onQueryMidiMappingsForActions`
(actionId-keyed, not the `(nodeId, paramId)` shape `GraphEditor`'s module-card callbacks use) are
wired in `MainComponent::wireMidiRemoteEngine()` to `MidiLearnController::armAction()`/
`forgetAction()`/`queryActionMappings()`. An action assignment is a **global** setting stored on the
learned controller's `ControllerProfile`, not the project's `"midiRemote"` doc — see
[`midi-remote.md`](../control/midi-remote.md#undo): "the profile stays" applies here the same way it
does to an auto-created profile from a parameter Learn. The badge/armed-outline overlay rides the
bar's own existing 10 Hz poll (`updateFromTransport()`) and paints in a dedicated
`paintOverChildren()` (the buttons are children, so it must paint AFTER them, unlike the
readout text in `paint()`).

## Metronome and count-in

One button sits in the transport-bar strip, right after the loop button and before the BPM label: the metronome
toggle, whose corner menu holds its options and the 3-item count-in. Both settings are `TimelineTransportBar` members — not
routed through `TimelinePanelComponent`, which has no other reason to know either setting exists —
and both persist themselves via the bar's own `setApplicationProperties(props)`, restoring
`"timelineMetronomeEnabled"` (bool, default off) and `"timelineCountInBars"` (int 0–2, default 0)
and re-persisting on every change, the same restore-then-persist-on-change idiom
`TimelinePanelComponent` uses for its snap combo. `TimelinePanelComponent::setApplicationProperties`
is a pure forward to the bar's version for these two keys, and
`TimelinePanelComponent::setMetronome` forwards a `synth::Metronome*` the same way `setTransport`
forwards a `TransportService*`.

**Metronome toggle** — unlike Record, there is no owner-side veto: the click directly flips both
the button's own visual state and `synth::Metronome::setEnabled`, via the bar's non-owning
`synth::Metronome*` set through `setMetronome()`, mirroring `setTransport`'s null-safe contract. No
intent/outcome split is needed. `setMetronome()` and `setApplicationProperties()` may run in either
order: whichever runs SECOND is what makes the persisted enabled value real, since each applies the
last-known value to the metronome pointer if the other has already been supplied.

**Corner menu** — the metronome button carries the shared side-menu notch in its lower-right corner, like the Draw,
Clip sizing and Snap buttons ([the notch](edit-tools.md#the-side-menu-notch)), painted on its chip
(`ToolbarButton::paintMarkUnderBorder`, `TimelineTransportBarMetronomeButton.cpp`). A plain click toggles the click; a
left press in the corner, or one held 400 ms (`SideMenuGesture`), opens the options popover below and is never a
click. A right-click is the one exception to the shared gesture: it opens only the transport buttons' context menu
(Metronome Options..., MIDI Learn, Ask), whose Metronome Options... item opens the same popover. The metronome button is
the popover's trigger, so a press on it while the popover is open closes it (no toggle), and the release that ends a
hold does not close the popover it opened (`holdGestureDown`). Tests: `MetronomeCornerMenuTests.cpp`,
`SideMenuNotchInkSweep` and `SideMenuNotchBorder` in `SideMenuMarkSweepTests.cpp`.

**Count-in** — a segmented switch in the options popover ("Off" / "1 bar" / "2 bars", `getCountInBars()`
returning 0/1/2, `setCountInBars()` to change it), read by `MainComponent`'s record flow at the moment Record is
clicked, never cached elsewhere. There is no badge on the button: its tooltip names the current count-in on a second
line, after the toggle's key, with how the options open and their key. See
[`architecture/audio-engine.md`](../architecture/audio-engine.md#metronome--count-in) for the full
count-in choreography — locate-back, forced-on click, the punch-in filter — this selector feeds.

**Count-in only.** With the metronome off and a count-in of 1 or 2 bars, Record clicks through the pre-roll
only (the count-in forces the click on), so "count-in only" needs no option of its own.

Layout: `metronomeButton_` (a square button, like its siblings, its note glyph centred in it) stands alone between
the loop button and the BPM label, a group gap (`kGap * 2`) either side. The strip is narrower than with the old options
button and count-in box, so on a narrow timeline panel the time signature stays clear of the tool strip
(`LayoutGapShell`).

### Metronome options

A popover (`MetronomeOptionsPanel`, a `CallOutBox` opened through `PopoverSlot`, so it follows
[card-popovers](../layout/card-popovers.md)) grows out of the metronome button and shrinks back into it, and stays open
while the options change. It has a click volume slider (0 to 150 %, 100 % is the original level; each click takes the
volume when it starts, so a drag is heard on the next beat), the click sound (Beep, Wood, Tick, Soft), the count-in
(Off, 1 bar, 2 bars) and three switches: **Accent
first beat** (off: beat 1 sounds like the others), **Only while recording** (silent on plain Play; it clicks while a
take records, and through the count-in, which forces the click on) and **Click every half beat** (a click at 60 % of a
plain beat halfway between two beats, in a bar-walking meter map too). These are app settings, not graph parameters
and not undoable: `TimelineTransportBar` keeps them as `MetronomeOptions` (`Transport/MetronomeOptions.h`), restores
and persists them next to `timelineMetronomeEnabled` (`timelineMetronomeVolume`, `timelineMetronomeSound`,
`timelineMetronomeAccent`, `timelineMetronomeOnlyWhileRecording`, `timelineMetronomeHalfBeat`) and hands them to
`Metronome::setOptions`, whichever of `setMetronome` and `setApplicationProperties` runs second. The engine feeds
`Metronome::setRecording` each block from `recordingEngaged_` and the input recorder; the post-graph sum and the bounce
force-off guard are unchanged (the guard still forces `enabled` and `forcedOn` off, so no option can bring the click
into a render).

It opens from the metronome button's corner press or hold, "Metronome Options..." in its right-click menu, the
command palette row and the rebindable `transportMetronomeOptions` action (Ctrl+Alt+Shift+M), which shows the Timeline
first. In the Timeline top bar's key ring the metronome is one stop (Return/Space toggle it); the options open from the
keyboard by that action. Inside, Tab walks the volume slider (arrows step it, Shift+drag is fine), the sound switch
and the count-in switch (arrows pick), and the three switches (Space toggles); Esc closes it and gives the focus back. Checked by render, not by ear:
`Tests/Engine/MetronomeOptionsTests.cpp`; the controls: `Tests/App/MainComponent/MainComponentMetronomeOptionsTests.cpp`;
scenarios `metronome-options.yaml`, `metronome-corner-menu.yaml` and `metronome-corner-repress.yaml`.

## Tempo and time signature changes

A song can change tempo anywhere and its time signature on any bar line. Bar 1's line holds the song's own tempo and
signature (the transport bar's values in an old project); each later change says which of the two it replaces, and keeps
the other. A tempo change either jumps at its place or ramps: it glides from the tempo before it, linearly in beats,
arriving there (Cubase's Jump and Ramp points). At most 64 changes per song. They save with the project under
`transport.tempoChanges`: `bar` (from 0), a ramp as `"ramp": true` on the change it arrives at (only a change with a bpm
can ramp), and for a change inside its bar `"offsetBeats"`, the beats after the bar line. Both keys are written only when
they say something, so a project without such a change saves byte-for-byte and plays exactly as before, and a list with
anything out of range (a time signature with an offset too) is dropped on load.

**A change's place** is a `TempoPosition`: its bar and a whole number of ticks after the bar line (`kTempoTicksPerBeat`,
64 to each of the transport readout's 960). That is exact for every Snap value, triplet and dotted ones too, and finer
than a sample, so a free drag never visibly moves when it is dropped. Every write rounds to the tick, so two changes are
the same one exactly when their positions are equal, and a beat within half a tick of a bar line is that bar line.

**A bar that gets shorter.** A change keeps the bar and offset it was given. When an earlier time signature change
leaves its bar shorter than the offset, the change plays one tick before the bar's end, and of several held there only
the last one counts; it plays at its own place again when the bar is long enough. `TempoMapData::beatOf` is the one rule
for where a change plays; the map, the tempo lane, the flags and the editor all ask it.

**Where they live.** The pinned tempo lane under the ruler draws every tempo as a point and every ramp as a sloped line
([`tempo-lane.md`](tempo-lane.md)). Every change also keeps its violet flag on the ruler, starting on its beat in the row under the bar numbers, with a
dashed stem for a ramp and a solid one for a jump, so the two read apart without opening the lane
([`ruler.md`](ruler.md#the-flag-row) has how flags shorten, share the row with song markers and what hovering shows).
A flag is known by its change's position, so two in one bar hover, fade, open and delete apart.

**Editing.** Right-click the ruler for "Tempo or time signature change at bar N...", or click a change's flag to edit
it (right-click to delete); both of these and the action below make new changes on bar lines, a point in the tempo lane
makes one anywhere. For a change inside a bar the menu and the editor's Bar field name its place as bar.beat (`3.3`, or
`3.3.480` with ticks), the time signature field is off (its tooltip says why), and typing another bar number goes to that
bar's line. The keyboard path is the rebindable "Tempo / Time Signature Change at Playhead" action,
also in the command palette. In the editor an empty field keeps the value in force before that place (inside a
ramp, the tempo it has reached there), the Ramp switch makes the change glide in instead of jumping, Return applies and
Escape closes. Each edit is one undo step. The BPM and time-signature labels show the values at the playhead (mid-ramp,
the tempo playing at that moment) and edit the stretch the playhead is in (`setBpmAt` / `setTimeSignatureAt`: the last
change at or before the playhead, also with a later one in the same bar; inside a ramp that is the ramp's starting
tempo).

**What follows the changes.** Playback of notes, automation and tempo-synced modules, audio clips (an unstretched
recording keeps its real length, a stretched one follows the new tempo), the metronome and count-in, recording, bounce,
stems, Render to Audio, freeze, MIDI export, the ruler's and lanes' bar lines, snapping, and the bar readout.

**Seam.** `TempoMapData` (`Source/Transport/TempoMap.h`) converts beats, seconds and bars through every change without
allocating. Each segment has a start and an end tempo; inside a ramp the time is the closed-form integral of 60 / bpm
(`log1p` / `expm1`, so a near-flat ramp keeps its precision), and `bpmAtBeat` is the tempo at any beat. Bar lines
depend on the meter alone, so a ramp that crosses a time signature change keeps going through it, and a segment that
starts inside a bar also holds that bar's line (`barBeat`), which `barAtBeat` and `beatOfBar` count from. The audio thread owns
its own copy, rebuilt from a list handed over through an SPSC ring; the message thread reads
`TransportService::getTempoMap()`. A block that crosses a change or lies in a ramp uses the average tempo of its span,
so consumers that step through it linearly (the metronome, notes, controller lanes, audio clips, the sequencer clock)
start and end exactly where the transport does; inside a block the error is far below a sample. The MIDI export writes
a ramp as a tempo step every sixteenth, each at the average of its sixteenth, so the file keeps the song's time, and a
tempo inside a bar without a time signature event, which would start a new bar there.
Approximations kept on purpose: the host sees the tempo at each block's start, the playhead is drawn by extrapolating
the last block's tempo between ticks, and the UI's clip-length readers use one tempo per span.

**Still one value per song.** AI chat edits set bar 1's tempo and read bar numbers in bar 1's signature; drum
patterns, sections, swing and the export dialog's bar labels also count in bar 1's signature.
