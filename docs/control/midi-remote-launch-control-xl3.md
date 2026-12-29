# Controllers: the Launch Control XL 3 runs the mixer

Plug in a Novation Launch Control XL 3, add it with its template, and its faders, knobs and buttons drive the mixer
with nothing to assign. The lights take the channels' colours and the screen names what is touched. This doc covers
the automatic half: what each control does, how it lives beside the user's own assignments, and what is sent back.
The model of profiles, assignments and pages is [midi-remote.md](midi-remote.md); how the device is put into its DAW
mode is [midi-remote-device-handshake.md](midi-remote-device-handshake.md); the [Mackie Control](midi-remote-mcu-hui.md)
is its sibling and shares the drain, the router and the strip actions.

## What each control does

| Control | Mixer mode |
|---|---|
| Faders | the channel's volume |
| Knob rows 1 and 2 | its sends 1 and 2; Page down shows 3 and 4 |
| Knob row 3 | pan |
| Top buttons | solo, or record arm after a press on Solo/Arm |
| Bottom buttons | mute, or select after a press on Mute/Select |
| Track left / right | one channel; with Shift, eight |
| Play, Record | the transport |

- The channels are the mixer's Strip and Bus columns in its own order. Direct and Master are left out.
- **Record arm** acts on the one track that feeds the channel. With none, or several, the button is dark and does
  nothing: it would have to guess which one was meant.
- Page and Track light only when they can move.
- **Control mode** keeps the faders, the buttons and the transport; its knobs are [below](#control-mode).
- **The device's Custom modes** (and any mode that is not Mixer or Control) pause every automatic job. Only the
  user's own assignments act there, and nothing is drawn on the device.
- The mode, the page of sends and the channel offset last for the session. Nothing is written to the project.

## Control mode

Knob rows 1 and 2 run the selected module; row 3 runs the timeline. Code: `LaunchControlUnitControl.cpp`.

- **Rows 1 and 2** are the module's on-card parameters, sixteen a page, in the order the focus bank uses
  (`eligibleOnCardParameters`, `Source/MidiRemote/OnCardParameters.h`). With no module or several selected the
  knobs are dark and the screen says "Select a module".
- **Page** moves sixteen settings. **Shift + Page** selects the previous (Page up) or next (Page down) module in the
  channel's signal path: the track's source, its inserts, then the channel, read from the mixer's own columns. A module
  in no channel's chain has no neighbours.
- **A change of selection** shows the new module from its first page and ends any move still open on rows 1 and 2.

| Row 3 knob | What it does |
|---|---|
| 1 Playhead | across the loop when looping, else the arrangement (whole bars, 8 at least) |
| 2 Zoom | the timeline's horizontal zoom, logarithmic between its limits |
| 3 Track height | the one height of every track |
| 4, 5 Loop start, Loop end | 0 to the arrangement's end, in whole beats; the start stays before the end, and only the edge turned moves |
| 6 Loop | upper half of the travel on, lower half off |
| 7 Marker | the markers spread over the travel; with none, dark, and the screen says "No markers" |
| 8 Tempo | 60 to 187 BPM, one BPM a step |

- A loop or tempo turn is one undo step, as the same edit in the transport bar.
- Every knob stays in absolute mode and is told where its value stands, so a change made in the app (or the song
  playing) moves it. Values that move on their own are rounded to the knob's 128 steps.

## The device

Every number is from Novation's *Launch Control XL 3 Programmer's Reference Guide*; `LaunchControlProtocol.h` is the
only place they live in code, and `LaunchControlProtocolTests` holds them to the shipped template.

| What | Message (DAW port, DAW mode on) |
|---|---|
| Mode report and select | channel 7, CC 30: 1 Mixer, 2 Control, 6-9 and 18-29 Custom |
| Shift | channel 7, CC 63 |
| Faders, knobs | channel 16, CC 5-12, CC 13-36 |
| Buttons | channel 1: top 37-44, bottom 45-52, Play 116, Record 118, Page 106/107, Track 103/102, Solo/Arm 65, Mute/Select 66 |
| Light | `F0 00 20 29 02 15 01 53 <cc> R G B F7`, 7 bits a colour |
| Knob position | the knob's own CC on channel 16 |
| Screen | configure `04 <target> <config>`, text `06 <target> <field> <text>`; targets 5-36 per control, 0x35 at rest, 0x36 temporary |

- **The mode follows the report, never the button.** The app's own switch sends the select message and moves at once,
  so it also works with a device that does not answer.
- **A value sent to a button's own CC is read as a palette colour**, so nothing but a light message ever goes there.
- A profile is recognised by its handshake's opening bytes (`lcxl::isLaunchControl`), not by name: it stays a
  `generic` profile, so learn, pages and own assignments work as for any other controller.
- Knobs stay in the device's absolute mode. The app tells each knob where its parameter stands, so a turn starts from
  there and needs no takeover. Relative mode would lose the position the device shows on its own screen.
- Faders have no motors. After the channels move, the takeover chosen in Preferences (Scale by default) settles the
  difference, worked out along the fader's travel rather than in decibels. The device's own pick-up is turned off so
  the two do not fight.

## One port shared with the user's assignments

`LaunchControlSurface` is a `ProtocolSurface` that **shares** its port (`sharesPort()`), where a Mackie Control owns
its port whole. `RemoteSinkRouter` asks the engine first (`offerMessage`) and acts on the answer:

| The engine says | What happens |
|---|---|
| `mapped` / `mappedAndPassed` | the user's own assignment took it; the automatic job never sees it |
| `learning` | a learn is listening; nothing moves |
| `unmapped` / `ignored` | the surface decodes it |

- "The user's own" is an enabled project assignment on the active page or an enabled global action. It wins in Mixer
  and in Control, and clearing it brings the job back.
- The message is consumed either way, unless the profile passes mapped messages on. A control with nothing assigned
  drives the mixer, never the patch.
- The device's own messages (mode, Shift, touch) skip the engine, so a learn can never bind the mode switch.
- The focus bank's transient assignments step aside while Mixer or Control runs, and act in a Custom mode.
- The mode is an atomic written on the MIDI thread, so the message right after a report already obeys it. Nothing here
  locks, allocates or logs ([threading](midi-remote.md#threading-the-mapping-table-crosses-threads)).

## One job table

`LaunchControlUnit` (message thread, one per bound profile, with channels, page and mode of its own) keeps
`LaunchControlJobs`: for each of the 56 controls, what it does, for whom, whether it can, its value and its colours.
The lights, the screen and the Controllers panel all read that table, so they cannot disagree. Whose control it is
comes from the same mapping snapshot the MIDI thread routes by.

- The layout is rebuilt only when the mode, page, channels or mapping changed (`layoutRevision`); values are read once
  per 60 Hz tick (`revision`). An idle tick changes neither counter.
- `SurfaceController` owns the units and the strips. A graph change refreshes them through the reconcile funnel; a
  track's name, colour or arm marks them stale (`stripsMayHaveChanged`), and they are re-read a few times a second.
- A move is one gesture and one undo step: it ends when the control has rested for the engine's idle time, or when the
  mode, page or channels move under it. Solo goes through `AudioEngine::setChannelStripSoloed` like every other solo.

## Lights and screen

`LaunchControlRenderer` sends the difference between the table and what the device already shows.

- A knob wears its channel's colour. A button is dim in the channel's colour and bright in its own when on. A dark
  control has nothing to do. The user's own controls are violet.
- In Control mode the module's settings wear the module's colour, and the screen at rest names the module.
- A knob being turned is not echoed until it rests. A dark knob turned by hand is told its place when it rests or
  gets a job. An own control's position is echoed by `RemoteEngine`, which for
  this device sends positions only (`setSurfaceEchoes`), never button values.
- When a control changes hands, its light, position and text are sent again. Coming back from a Custom mode sends
  everything again, because the device drew its own.
- Screen text is ASCII, at most 20 characters; accented letters lose their accent.
- Nothing is sent without an open handshake, and the renderer goes away before the closing bytes: a light sent after
  them would land on a device that is its own again. The controls still work without an output.

## In the Controllers panel

Code: `MidiRemotePanelModes.cpp`, `ControllerSurfaceJobs.cpp`, `ControllerSurfaceCellJob.cpp`,
`ControllerSurfacePageStrip.cpp`.

- A **Mode** switch (Mixer, Control) stands before the pages, which are then labelled "Yours". In a Custom mode
  neither half is lit.
- Each control names its channel in the channel's colour; an unused one rests; the user's own reads violet with its
  target, and stands where that target stands (one of a command shows the hardware). Each row's job is written to its right, as long as its controls still sit side by side.
- The inspector says what an automatic control does. Over an own assignment it says "Used in Mixer and Control" and
  Forget reads **Clear**.
- **Motion:** the switch's fill slides; labels, row names and the controls' colours cross-fade,
  a control going to rest or waking with them; knobs and faders glide to a jump. The cells
  are kept, so a press, a selection or the focus survives. Under Reduce Motion only the fades run.
- **Keyboard:** Tab reaches the switch, Left and Right change it, Down goes to the controls, where the arrows walk from
  one to the next. Each says its job and value to a screen reader.

## Tests

`LaunchControlProtocolTests` (bytes, decode, renderer), `LaunchControlUnitTests` (jobs, paging, own assignments, arm,
modes, beside a Mackie Control), `LaunchControlControlModeTests` (module settings, signal path, row 3),
`LaunchControlPanelTests` (panel), and the test-mode scenarios `Tools/ui-verify/scenarios/lcxl3-*.yaml`.
