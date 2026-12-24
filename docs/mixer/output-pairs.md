# Output pairs: a channel on other interface outputs

Each track's Mixer strip has an **Output** chip in its bottom row, beside M and S. It picks which outputs of the audio
interface the channel plays on: **Main 1/2** (the default, through Master), or any other pair the device has (3/4,
5/6, ...), or a last odd output as a mono one (7). The app only; the plugin has a fixed bus layout and shows no chip.
What a channel is lives in [`mixer.md`](mixer.md).

---

## What the DAWs do

- **Ableton Live**: a track's "Audio To" chooser picks its output; "Ext. Out" lists the interface's outputs as mono or
  stereo pairs (as set in the Channel Configuration), and Master is only one of the destinations
  ([manual](https://www.ableton.com/en/manual/routing-and-i-o/)).
- **Cubase**: each output bus set up in Audio Connections has its own physical outputs; a channel routed to a bus other
  than Main plays straight there, so it bypasses the Main output's chain
  ([Sound On Sound](https://www.soundonsound.com/techniques/cubase-signal-routing)).

So here too: **a track sent to 3/4 goes straight there, not through Master** (no master inserts, no master fader).

## Choosing a pair

- Click the chip, or with the Mixer focused walk into the strip's rows (Down) to its last row, **Output**, and press
  Return. Shift+F10 on a strip also has an **Output** submenu.
- The menu lists the pairs the current device has, the chosen one ticked. Picking one opens those outputs on the
  device (the same setting as the Outputs switches in Settings > Audio) and is one undo step, named
  "Set <channel> output to 3/4".
- Each pair ends in an on/off switch ([menu switch rows](../layout/theming.md#menu-switch-rows)) that turns those
  outputs on or off on the device without choosing them. The switch is on only when both outputs are. The last output
  that is on cannot be turned off: its switch is dimmed and its tooltip says why. Picking a pair that is off turns it
  on. The plugin has no switches.
- The chip names the pair ("Main", "3/4", "7"); its tooltip and screen-reader text say the full label.

## When the pair is not there

The choice is saved with the project (`"output": "3/4"` in the strip's state; a project from before loads on Main).
If the device does not have the pair, or its outputs are switched off in Settings > Audio, the channel **plays on
Main** instead of going silent, and keeps its choice:

- the chip shows the pair in the warning colour, and its tooltip says "3/4 is not available, so this channel plays on
  Main 1/2";
- the menu keeps the pair ticked, with its switch off and a row tooltip saying "Off in Audio settings: playing on Main
  1/2" (the label stays short), or, for a pair the device lacks, with the reason "not on this device";
- when the device has the pair again, the channel goes back to it.

A pair chosen without the menu (a project that opens, an undo, a redo) opens its outputs once, and so does a device
that comes back or changes its output count (JUCE drops outputs a smaller device lacks from the setup). Outputs the user
switches off in the Audio tab stay off until a pair is chosen again.

## How the sound gets there

Not through a graph edge: an edge into the Audio Output node's channel 3 would be re-routed by the master splice and
dropped when the device shrinks.

1. The strip renders as usual: gain, pan, meter, stem tap and the solo gate.
2. Last in its block, a strip whose pair is live moves its main legs into an engine-owned slot
   (`synth::DirectOutBus`) and leaves silence on its outputs to Master; a change glides over 10 ms both ways.
3. `AudioEngine::renderPass` clears the slots before the graph and adds them into the device's callback channels right
   after it, before master mute and the non-finite scrub. The callback gets the open outputs only, in order, so the
   physical output goes through the device's active-output mask (with 1, 2, 5 and 6 open, output 5 is the third
   callback channel). A mono output gets half of each leg.
4. `AudioEngine::refreshOutputRouting` is the one place that arms a strip: on a timeline publish, a graph change, a
   device start and the engine's 10 Hz timer (which notices an undo, a device change or a removed strip).

The metronome and the sound preview stay on Main 1/2.

## Trade-offs

- **Master is skipped**, so its inserts and fader do not touch the channel, and the master chain's latency is not
  compensated for it.
- **A bounce or mixdown of Main leaves out channels on other outputs**, as in a DAW; stem export still has them (the
  stem tap comes before the divert).
- **The plugin** never routes: `AudioEngine::canRouteOutputPairs()` is false there, the chip is hidden, and the engine
  never diverts a strip.

## Testing

- `Tests/Mixer/OutputPairRoutingTests.cpp`: through the real device callback with a 4-output fake device, a track on
  3/4 is heard only on 3/4 and on Main only on 1/2; a pair with outputs off between; a mono output; a device that
  loses the pair (Main) and gets it back; the plugin; saving and an old project; undo and redo; a removed strip.
- Test mode: `settings: {audio: {outputs: 4}}` and the `audioDevice` command's `outputs` give the silent device more
  outputs ([test-mode](../development/test-mode.md#audio-device)). Scenario `mixer-output-pair`.
- A real interface with 4+ outputs has not been tried.
