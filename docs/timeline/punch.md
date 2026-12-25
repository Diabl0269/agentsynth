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

Commands (rebindable, in the command palette and the Transport menu):

| Action | Default | What it does |
| --- | --- | --- |
| `transportTogglePunch` | Ctrl+P | Switches punch on or off. On with no range seeds one: the loop while looping is on, else the selection (a live range, else the selected clips' span), else the bar at the playhead |
| `transportPunchToLoop` | unbound | Range = the loop's range, punch on; says why when there is no loop range |
| `transportPunchToSelection` | unbound | Range = the selection, punch on; says why when nothing is selected |
| `transportClearPunch` | unbound | Forgets the range and switches punch off |

Each says what it did in the status bar (and in a toast when the timeline is hidden).

## Recording

- **Starting from a stop** with the playhead at or past the range end, Record relocates to the range start minus a lead-in (the count-in bars, else one bar) and says so. Playing past the range (not looping) shows "Punch is on, but the playhead is past the punch range - nothing will record".
- **MIDI**: the audio thread filter is unchanged (it drops what is before the take's start). The range is applied on the message thread in `MidiRecorder::clipFromNotes`, shared by the live preview and the commit so they cannot disagree: notes starting outside [start, end) are dropped, a held note ends at the range end, slivers under 1/32 beat are dropped, and the clip is exactly the range. A take with nothing inside commits nothing.
- **Voice** (a MIDI track with a voice input): the take is analysed from the range's start, where an audio take's clip would start, and its notes are cut to the range like any MIDI take's.
- **Audio**: capture stays one continuous file. The clip window is clamped to the range at commit (`computeTakePlacement` takes `punchOutBeat`); the file keeps everything, so nothing is lost on disk.
- **Replace**: `clearRangeForPunch` (`Source/Timeline/PunchReplace.h`) clears the range on the track (a take set touching the range keeps its composite first, see [take comping](take-comping.md)) inside the same undo step as the new clip. One undo restores the old content.
- A take that begins after the range end records nothing.
- The count-in's forced click still ends at the count-in end, not at the range start.

## Tests

`Tests/Timeline/PunchRecordingTests.cpp` (document, commands, placement, replace, MIDI take), `MainComponentAudioTakesTests.cpp` (audio flow), ruler flag tests in `Tests/UI/Timeline/`.
