# Punch in and out

Record only inside a chosen range. Everything outside it stays as it was; inside it, the new take replaces what the track held. The range is the transport's, like the loop: one range for the whole song, saved with the project.

## The range

`TransportDoc` holds `punchStartBeat`, `punchEndBeat` and `punchEnabled` (`Source/Transport/TransportDoc.h`). A project with no range saves none of the three keys, so older files are byte-identical. A malformed range on load drops the punch alone. The range is never shorter than `kMinPunchLengthBeats` (1/16 beat). Switching punch off keeps the range for the next time.

`TransportService::setPunch` is message-thread only and sends nothing to the audio thread. Undo, dirty and save ride the existing transport-edit poll (`MainComponent::pollTransportEdits`), labelled "Turn punch on/off" or "Move punch range".

## Setting it

Two flags in the ruler's marker band: **In** (a tab right of its line) and **Out** (a tab left of its line), red when punch is on, grey when off with a range kept, plus a faint red wash across the range.

- Drag a flag to move that edge; it snaps to the grid, never crosses the other edge (minimum 1/16 beat) and Esc cancels the drag.
- Click a grey flag to switch punch on. Cmd+click a flag switches it off.
- Changes made by key, undo or load glide the flags to their place (Reduce Motion fades instead).

The **Punch button** sits right after Loop in the timeline's transport bar: lit in the accent while punch is on, it runs `transportTogglePunch`, so the button, Ctrl+P, the menu and a MIDI control are one switch. On a narrow bar it folds into the More menu as "Punch In/Out", just before Loop does.

Commands (rebindable, in the command palette and the Transport menu):

| Action | Default | What it does |
| --- | --- | --- |
| `transportTogglePunch` | Ctrl+P | Switches punch on or off. On with no range seeds one: the loop while looping is on, else the selection (a live range, else the selected clips' span), else the bar at the playhead |
| `transportPunchToLoop` | unbound | Range = the loop's range, punch on; says why when there is no loop range |
| `transportPunchToSelection` | unbound | Range = the selection, punch on; says why when nothing is selected |
| `transportClearPunch` | unbound | Forgets the range and switches punch off |

Each says what it did in the status bar (and in a toast when the timeline is hidden).

## Recording by playing

With punch on and a track armed, Play alone records the range (`Source/MainComponent/MainComponentPunchRecord.h`). The song plays, recording starts at In and ends at Out, and the transport rolls on.

- **Waiting.** From Play until In, both Record buttons (timeline and status bar) wait: an outline in the record red, not the solid fill, and a screen reader hears "Waiting to record. Press to cancel". They turn solid at In and go back at Out. The status bar says where recording starts. Pressing Record while it waits cancels the punch for this roll.
- **One take per roll.** A roll begins at Play or when the playhead is moved while playing; each records the range once. While looping, only the first pass through the range records. A range that runs past the loop's end is cut there, and Play from past the range waits for the loop to bring it round (`Source/Transport/PunchRoll.h` decides all of this from the playhead, the loop and the range).
- **Play from inside the range** records from the playhead to Out.
- **The first instant is never late.** The captures start two seconds before In and the commit cuts them to the range, so nothing hangs on the 10 Hz poll. The input's round-trip latency is waited out after Out before the file is closed. When the range starts at the loop start, the capture begins in the pass before; `placeTake` counts that start back from the loop start, and `PunchWindow::onlyPass` keeps the MIDI take to its own pass.
- **Leaving early.** Stop, or moving the playhead, before In leaves nothing: no clip, no undo step, no file. Inside the range it keeps what was played up to there (the MIDI recorder closes at the jump itself; an audio take drops what came in after it). Switching punch off inside the range also ends and keeps the take.
- **Changes while waiting** (the range, the loop, the tempo, which tracks are armed or their inputs) make a new plan. Once inside, the take keeps the range it began with.
- **Nothing to record** is said, never silent: no track armed, an armed track with no input, or the playhead past the range.
- Record pressed by hand works as below and keeps this roll's punch off. Audio and MIDI takes of one roll are one undo step. A render never triggers it.

## Recording

- **Starting from a stop** with the playhead at or past the range end, Record relocates to the range start minus a lead-in (the count-in bars, else one bar) and says so. Playing past the range (not looping) shows "Punch is on, but the playhead is past the punch range - nothing will record".
- **MIDI**: the audio thread filter is unchanged (it drops what is before the take's start). The range is applied on the message thread in `MidiRecorder::clipForTarget`, shared by the live preview and the commit so they cannot disagree: notes starting outside [start, end) are dropped, a held note ends at the range end, slivers under 1/32 beat are dropped, and the clip is exactly the range. A take with nothing inside commits nothing.
- **Audio**: capture stays one continuous file. The clip window is clamped to the range at commit (`computeTakePlacement` takes `punchOutBeat`); the file keeps everything, so nothing is lost on disk.
- **Replace**: `clearRangeForPunch` (`Source/Timeline/PunchReplace.h`) clears the range on the track (its take lanes are left alone, see [take comping](take-comping.md)) inside the same undo step as the new clip. An audio clip cut at the range's end reads its file through the tempo map the take was captured with. One undo restores the old content.
- A take that begins after the range end records nothing.
- The count-in's forced click still ends at the count-in end, not at the range start.

## Tests

`Tests/Timeline/PunchRecordingTests.cpp` (document, commands, placement, replace, MIDI take), `PunchRollTests.cpp` (what a roll records), `MainComponentPunchRecordTests.cpp` (recording by playing, audio and MIDI), `MainComponentAudioTakesTests.cpp` (audio flow), ruler flag tests in `Tests/UI/Timeline/`.
