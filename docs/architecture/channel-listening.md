# Channel listening

The engine that lets a view read the live spectrum of any mixer channels and find where two of them clash. The
Parametric EQ window's [Compare](../layout/visualizers.md#comparing-with-other-tracks) is its user. Code:
`Source/AudioEngine/Listening/`, and `Source/Mixer/CompareChannels.h` for which channels to offer.

A view owns one `synth::ChannelListener` and works on the message thread only:

```cpp
const auto point = synth::findEditedListenPoint(graph, connectionIndex, eqNodeId);
listener.setChannels({"this EQ", point.tap}, {{stripUuid, synth::listenTapOf(graph, stripNodeId)}, ...});
if (const auto frame = listener.latest()) // every timer tick; frame->serial says whether it is new
    ...                                   // per channel: pointsDb, bands, sounding, closed, clashes, clashStrength
```

Call `setChannels` when the set changes, never on every tick. A channel that stays keeps its levels and its marks, but
`latest()` is null until the first pass over the new set, so a view keeps drawing the frame it has. `clashes` are the
merged ranges to draw; `clashStrength` is the strength of all 60 bands, for a measurement that adds them up. There is no
limit on the number of channels. `stop()`, an empty edited channel or the destructor ends the listening.

## Where a channel is heard

**After its fader, pan and mute, before the solo gate**: the same point as the strip's live tap
([tracks](../timeline/tracks.md#the-input-row)). The edited track and the compared ones are read at the same point,
after their own EQ, so cutting the shared band on either side ends the clash, and soloing the edited track does not hide
the others. A bypassed strip is heard as its dry pass-through, a muted one as silence.

`findEditedListenPoint` finds the point for an EQ:

| Where the EQ is | What is heard |
|---|---|
| An insert, or on the canvas ahead of one strip | that strip: the first strip reached over audio cables, never a bus behind it |
| Wired to no strip, or to several | the EQ's own finished output (`ownOutput` is true) |

The fallback is before any fader, so its level is not comparable with a strip's to the decibel. Clashes still work:
loudness is judged against each track's own peak first.

Every module can be listened to, not only strips. `ModuleBase::processBlock` captures the finished output on its way
out, after Mix, Pan and the bypass and mute fades. A module whose point is inside its render (the strip, whose solo gate
comes last) calls `listenPoint().captureInsideRender()` in its constructor and captures there itself, on every exit path.

## What an EQ can be compared with

`findCompareChannels` answers it from the graph and the project, for one edited module; ask again after any change.

- **Every mixer channel but its own**, in mixer order. Left out too: any channel the edited sound flows on into (a bus,
  or a track it sends to). That channel holds the edited sound, so it would clash with itself;
  `playsInto` names these.
- **A folder or a bus is a shortcut for the tracks in it**, a bus inside a bus included. The bus itself is never
  listened to. A key send is not sound, so a kick that keys the bass is still an ordinary track to the bass.
- **An EQ on a bus or the master** lists the tracks that feed it, but they never count as playing together with it.

**Playing at the same time** is every channel with a clip inside the locators, or, when none are set, with a clip that
overlaps a clip of the edited channel's own tracks (any clip, when those have none). Muted clips, tracks, folders and
strips do not count. A channel driven by a sequencer that is on plays all the time. Locators count as set while the loop
is on, or once its span is not the one a new project starts with (`setLocators`).

## Threads

- **The render copies samples and nothing else.** `ListenTap::push` writes both legs into a ring of atomics and
  publishes its position in chunks. It never locks, allocates or waits, and while nobody listens it is two atomic loads.
- **Listeners are counted**, so two windows may listen to one channel and each lets go of its own share.
- **One background worker transforms**, about 30 times a second, shared by all listeners (`ListenHub::shared()`), each
  tap once a pass however many listeners share it. It starts with the first channel, sleeps while nobody listens and
  ends with the last listener. Tests drive a hub by hand (`ListenHub::Drive::Manual`).
- **Results are immutable frames** handed over under a mutex that is never held during a transform.

## Lifetime

The module and its readers share the tap. Deleting the module closes it: a reader keeps a valid, silent tap and the
frame says `closed`. The graph frees a removed module up to half a second after the edit, so `closed` comes late (the
sound stops at once): a view also looks its channels up again on every graph change. An undo makes a new module with a
new tap, so a view that sees `closed` looks the channel up again. A listener may outlive the engine.

A new sample rate starts a new window. The render only notes the rate; the reader allocates the ring for it, and old
rings stay until the tap dies, so the render never holds a freed one. A ring takes about 128 KB at 48 kHz.

## Window and levels

A window is 8,192 samples, doubled until one bin is narrower than 10 Hz: 5.4 Hz at 44.1 kHz, 5.9 Hz at 48 and 96 kHz
(16,384 samples). `ChannelSpectrum` transforms both legs, adds their power (so opposite legs do not cancel) and keeps:

- 512 points on the EQ's own frequency axis, for drawing (quick attack, slow release);
- 60 bands of a sixth of an octave, for clash detection and for a longer measurement.

The levels hold for a quarter of a second without new samples, so a long audio block does not make them dip, then fall
away. Silence is not transformed.

## Clashes

`stepClashes` is pure: the state before, both tracks' bands and the time step in; the new state and the marked clashes
out. A band clashes when both tracks are above -54 dB, within 24 dB of their own recent peak, within 24 dB of each other,
and it stands out of each track's own sound: no more than 2 dB under that track's average over an octave either way, and
fully from 4 dB over it. Its strength is smoothed (0.3 s up, 1 s down) and marked at 0.3, unmarked only below 0.12, so a
mark does not flicker. Neighbouring marked bands make one clash per hill, with its strongest frequency, its range and a
strength from 0 to 1: a dip under 80% of the peaks on both its sides parts two clashes.

**Standing out is what keeps the marks few.** Loudness alone marks up to half the plot on a real song, because two rich
sounds are loud together nearly everywhere, and one mark could cover four octaves. On three songs of 9 or 10 channels,
with every other channel compared, the merged marks now cover at most a third of the plot nine tenths of the time and no
mark is wider than 1.5 octaves.

**Leakage is not sound.** At the low end the window spreads a tone over the bands beside it, so a band more than 12 dB
under a neighbour within three bins does not count. Without this rule 60 Hz and 80 Hz read as a clash.

## Scanning the whole song

The All EQs window can also ask where in the song the edited channel clashes. The song is rendered once, silently and
faster than realtime, and every EQ and every channel is listened to in that one pass, so switching to another EQ counts
again without a second render. `synth::ui::EqClashScan` is all the window sees; `MainComponentClashScan` is the app's
side of it.

| Part | Does |
|---|---|
| `ClashScanSession` (`Source/Transport/`) | Renders beat 0 to the end of the last clip as [an export](audio-engine.md#whole-song-scan) does and writes no file. Every 50 ms of audio it reads each tap |
| `ClashScanRunner` (`Source/Transport/`) | Steps it from a timer, about 12 ms at a time. Destroying the runner cancels: the engine is live again when that returns |
| `ClashScanResult` | The levels per listen point, and which point each EQ and each strip has. Plain data |
| `findClashPlaces` | Pure: two channels' levels in, the bars they clash in out |

**A reading belongs to the middle of its window.** The window is the last 170 ms or so, so its middle is about 85 ms
behind the render, and the scan renders half a window past the end.

**A bar counts when two things are true in it**: a mark of `stepClashes` is up, with the live view's settings, and at
the same frequencies there is a clash in a single reading taken wholly inside the bar, with no memory. The mark alone
would add the bar after every place, because it takes a second to fall; so would a reading that hears both sides of a
bar line. A kick on every beat against a long bass note passes both. Bars that follow each other are one place, named
by the frequency where it was strongest. Bars come from the tempo map the song was rendered with.

**What the user does next comes first.** The window is not modal, so while a scan runs everything else still works, and
whatever is pressed ends the scan before it happens, with the device, the loop and the playhead back:

- any undoable edit, undo or redo: `AppUndoManager::setBeforeEdit`;
- play, stop, record, a seek, a loop, a tempo: `TransportService::setGiveWay`. A control that reads the transport before
  it acts asks `refusesUser()` first, or it would read the render's position. An action at the playhead reads
  `getDisplaySnapshot()`, which stands still at the user's;
- New, Open, a preset and Quit, a graph change, closing the All EQs window, and the app going away: `cancel()`.

`endRender()` is the only way out. A cancelled scan leaves the result of the one before it.

**A result is stale** once an edit could have changed the sound (`AppUndoManager::getSoundSerial`), or the tempo, time
signature or key moved. The loop and the punch range cannot change it, so neither going to a place, which loops it, nor
that step's undo makes a result stale. Another project forgets it.

A muted track is silent and clashes with nothing. With a solo on, the other tracks are silent in the render as they are
in playback, and the scan says so. It is refused in the plugin, while recording, while an export or a render runs, and
for an empty song.
