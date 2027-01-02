# Hardware MIDI out

A **Hardware** module plays an external synth: the notes cabled into it leave through a MIDI output of the computer, on
one channel. Cable a Track In, MIDI Input, External MIDI or sequencer into its MIDI jack and choose a port. Its audio
jacks are for the synth's sound and are silent for now.

Only the standalone app sends. A hosted plugin, an automation launch and a bounce, stem export or clash scan send
nothing.

## What is sent

| On the cable | Sent |
|---|---|
| Notes, CC, pitch bend, program change, channel and key pressure | the same message on the module's channel |
| All notes off, all sound off | note-offs for what this module holds from that input channel, never the message itself: another track may play on the same port and channel |
| SysEx, clock, start, stop | nothing; the clock has [its own switch](midi-clock.md) |

Each message leaves when its sample is heard: the block's wall time, plus its place in the block, plus the audio
device's output latency.

## No note is left sounding

Every note-on that was sent gets its note-off. Two places see to it, because neither can do it alone.

The **module** (render thread) ends its notes at the top of a block, before that block's own events:

| When | Which notes |
|---|---|
| Transport stop, or a locate during playback | all but those held on a MIDI input right now |
| Mute, bypass, channel change | all, on the channel they were sent on |
| The start of a silent span | all but those held on a MIDI input |

A loop wrap ends nothing by itself: Track In and the sequencers end their own notes, and a key held through the wrap
keeps sounding. Keys of the on-screen keyboard and note previews are not a MIDI input, so a stop ends them.

The **sender** (`synth::MidiOutPorts`) covers everything that happens with no further audio block: the module deleted or
the project replaced, the audio device stopped or detached for a bounce, another port chosen, the port gone or reopened,
quit. It knows, per port, channel and key, which modules hold it, so two tracks on one port and channel do not cut each
other: the note-off goes out when the last one lets go. It tracks the sustain pedal the same way.

Releasing a module bumps its generation. An event carries the generation its block began with, so one that was still on
its way cannot start the note again. Events that had to be thrown away (a full slot or ring) may have been note-offs, so
the sender then releases the whole module, as it does for a module that stopped rendering (a frozen track).

## The synth's own keys

Most synths send what is played on their keys and also play it. Sent back, each note would sound twice, so a module
drops what came in on the input of its own device. "Send Its Own Keys Back" (parameter `sendOwnKeys`, off by default)
turns that off, for a synth set to Local Off.

The collector merges all inputs, so a message in the graph no longer says where it came from. `MidiInputSources`
remembers the last messages of each input (`RecentMidi`), and the module asks whether this very message arrived there
in the last 30 ms plus three blocks. A clip's note can match by chance; then the synth has just played that note itself.
A dropped note-on also drops its note-off, and a note that was sent is always ended, match or not.

Which input belongs to an output is decided by name (`inputsPairedWithOutput`): equal names, or Windows' `MIDIIN2 (X)`
and `MIDIOUT2 (X)`. Two devices of one name pair up by order.

## Ports

- The module saves the port's identifier and name. A device that returns under another identifier is found by its name.
- A port that is not there keeps being the choice; it connects when the device appears, also when only an output did.
- A port is opened once, whoever uses it. A notes-only port never gets clock bytes, and the clock offset never moves a
  note.
- When the device list changes only the ports that went or came are closed and opened. Anything else keeps playing.

### Ports kept free for an editor plugin

A synth's editor plugin needs a port of its own, and many synths have two: "Synth MIDI" and "Synth VST". A port whose
name's last word is "VST" (`isEditorOnlyMidiPort`) is never opened by the app, for input, notes or clock, whatever a
project or a setting says. Settings shows its rows switched off with the reason.

## Threads

| Thread | Does |
|---|---|
| Render (audio thread or a track worker) | `HardwareModule` writes the block's events into its own `HardwareNoteSlot` |
| Audio thread | `HardwareMidiOut::beginPass` arms the slots; `finishPass` pushes them all into the sender's ring after the graph |
| Sender | `MidiOutPorts` queues per port and writes each message when it is due |
| Message thread | `HardwareMidiOut::refresh` matches slots, ports and loop guards to the modules in the graph |

Modules render in parallel, so none of them may touch the ring, which has one writer. No part of the render locks or
allocates. A pass that is not a live device block leaves the slots unarmed and the module does nothing.

## For the card

The card shows three rows, in this order: **Port**, **Channel** and **Send its own keys back**.

The Port row (`UI/ModuleViews/HardwarePort/`, placed by the layout as the `hardwarePort` view) lists "No port", then
every port in `AudioEngine::getHardwareMidi().offerablePorts()`. A saved port that is missing stays listed and chosen
as "<name> (not connected)". The list is read again each time it opens or is stepped through with the arrows, and on
`HardwareModule::portChanges()`. The line under it says the state in words. Choosing a port is one undo step, recorded
as the module's extra state.

The module's side: `setPort` / `getPort`, `getPortStatus` (none, not connected, connected), `portChanges()` to listen
to, and `setSilentSpans` for the beats in which a recording of the synth plays instead.
