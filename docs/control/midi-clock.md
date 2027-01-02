# MIDI clock out

The standalone app sends the project's tempo, Play and Stop to hardware MIDI outputs, so an outside synth's arpeggiator,
sequencer or synced LFO follows the song. A hosted plugin sends nothing: its host owns the clock.

## What is sent

| Moment | Messages |
|---|---|
| Playing | Clock (`0xF8`), 24 per quarter note |
| Play from the start of the song | Start (`0xFA`), then clocks |
| Play from anywhere else | Song Position Pointer (`0xF2`, in sixteenths), Continue (`0xFB`), then clocks |
| A locate during playback | Song Position Pointer + Continue (Start at the start of the song) |
| A loop wrap | the same, for the loop start |
| Stop | Stop (`0xFC`) |
| A port is switched on mid-song | Song Position Pointer + Continue at the next block |
| A port is switched off | Stop to that port |

The clocks sit on every 1/24 of a beat of the transport's position, so tempo changes, tempo ramps and loops follow by
construction. A position that is not a sixteenth note rounds up to the next clock; the synth is then up to five clocks
early or late until the next announcement.

## Which outputs

Settings > Audio > MIDI has a "Send clock to <output>" switch per MIDI output. The choice is saved as the user setting
`midiClockOutputs` (identifier plus name; a device that returns under a new identifier matches by name). It is
independent of the "MIDI output" choice above it. When the device list changes the app opens the saved outputs that came
back, so a synth switched on and plugged in later starts receiving. An output kept free for an editor plugin never gets
a clock ([why](hardware-midi-out.md#ports-kept-free-for-an-editor-plugin)).

## Threading

`MidiClockGenerator` (`Source/Transport/`) is pure: a transport block in, up to 96 timed events out, no allocation.
`AudioEngine::renderPass` calls `MidiClockOut::onBlock` right after the tick, only during a live device block (never a
bounce or hosted block), with the callback's wall time and the device's output latency. `onBlock` pushes each event with
the wall-clock time it should leave into one `SpscRing`; it never locks, allocates or logs.

The ports and the thread that writes to them are `MidiOutPorts`, shared with [the notes](hardware-midi-out.md): a port
both use is opened once. Its thread (real-time where the system allows it), started only while a port is open, pops events, sleeps until a message
is due ([how it waits](hardware-midi-out.md#threads)) and writes it. The message thread opens and closes ports (`setPorts`,
`reopen`). A port that loses only its clock gets its Stop and stays open for notes.

## Clock offset

Each output has a clock offset field beside its switch: -100 to +100 ms, 0 by default, off while its clock is off. A
positive value sends that port's clock later than the audio is heard, a negative one earlier, for hardware that lags. A
message can never leave before the audio callback that made it, so an earlier offset is held at the device's output
latency; the value typed is kept and the hold follows a change of device or buffer size. The offsets are saved as the
user setting `midiClockOffsets`, apart from `midiClockOutputs`, so switching a clock off keeps its offset. The sender
keeps a clock queue per port, so a late port never holds back an early one, and a note queue the offset does not touch; a port switched off gets its Stop with
nothing queued after it.
