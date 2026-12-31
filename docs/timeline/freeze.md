# Freeze a track

A heavy track (a big patch, a long effects chain, a hosted plugin) can be **frozen**: its instrument and effects are rendered to
audio once, the track then plays from that audio, and its chain does no work while it does. **Unfreeze** brings the live track
back exactly as it was. Freeze is the Cubase and Logic freeze, not Render to audio: it adds no track and changes no clip.

## What a frozen track is

- The track keeps its clips and notes untouched. The only new state is `Track::freeze` (`Source/Timeline/TimelineDoc/TimelineTypes.h`): the
  rendered file (a bundle-relative ref like a clip's), the channel strip it plays into, where on the timeline it starts, its
  length in beats (the release tail included) and the tempo it was rendered at.
- The render is the sound **reaching the channel strip**: the instrument and its inserts, before the strip's fader, pan, sends
  and mute. So the fader, pan, sends, mute, mixer solo and automation on the strip all stay live on a frozen track, and Freeze
  needs no decision about sends.
- The file is 24-bit stereo WAV at the engine's sample rate with a 2 second tail, placed like a take (`Audio/freeze-N.wav` and
  `Peaks/freeze-N.agpk` in a saved project, `Recordings/` before the first save).

## Freezing

`MainComponentRenderToAudio::freezeTrack` reuses the Render to audio path: the same `StemRunner` and progress window, the same
offline render, `StemSessionOptions::tapStripInput` choosing the strip's **input tap** (`ChannelStripModule::setInputTapBuffer`,
after the frozen copy and the mono duplication, before the isBypassed/isMuted branches). The span is the first start to the last
end of the track's clips that play. When the render finishes, ONE undo step (`recordTimelineChange`) sets `Track::freeze`.
Cancel or a failure leaves no file and no change. A freeze is refused while recording or while an export or another render runs.

The render pre-rolls like Render to audio does ([what is rendered](render-to-audio.md#what-is-rendered)), so the first notes of the
copy match live playback. A freeze has no edge fades: the copy is played over its own length with the 2 second tail, so its end is
silent, and its start is the start of the first clip that plays.

## Which tracks can freeze

`MainComponentRenderToAudio::freezeProblem` answers in a plain sentence for a warning toast; the control stays enabled and a click
that cannot freeze shows it. A track freezes when:

- it is a MIDI or Audio track with at least one clip that plays, not armed, and not muted or solo-gated by the timeline (that
  would render silence into the copy);
- it reaches a mixer channel strip that no other track feeds, and the strip is not a bus (`synth::resolveFreezeChain`);
- nothing in its chain also feeds a module outside it (a shared instrument, a modulator that drives another track), and nothing
  in its chain listens to a sidechain key from outside.

Everything else is refused with its reason ("Can't freeze: its mixer channel is shared with another track"). These are the safe
defaults: a shared chain would go silent for the other track, and a sidechained or externally keyed chain would not follow its
key once it is a file.

## Playing a frozen track

Nothing about freezing is stored in the graph. `AudioEngine::refreshFrozenTracks` runs on every `publishTimeline` and derives it
from the doc, so a load, an undo, a redo, an unfreeze and a graph edit all land in one place:

- every module upstream of the strip (`synth::findStripFeedNodes`, the same edge rule as the track-to-channel link) gets
  `ModuleBase::setChainFrozen(true)`: `ModuleBase::processBlock` clears its buffer and MIDI and returns, so the chain costs
  almost nothing. This is runtime state, never saved, and the module's own bypass, mute and parameters are untouched;
- the strip gets `setFrozenPlaybackEnabled(true)`: it owns a `synth::FrozenPlayback`, a Track Audio source running outside the
  graph, which adds the copy to the strip's input.

The snapshot (`TimelineSnapshot::buildFrom`) carries the copy as one more Audio entry bound to the strip's uuid, with the track's
folded mute and solo, so a track's own M/S, a folder's mute and a solo elsewhere silence it exactly as they silence the live
chain. It follows the song's tempo from the tempo it was rendered at.

If the engine cannot honour a freeze (the file is missing, the chain no longer belongs to the track alone, the strip changed) it
does **nothing**: the track still plays live and still reads as frozen, and Unfreeze works. A track is never left silent.

## Locking

The doc refuses every edit of a frozen track's music, whoever asks (keys, drags, AI plans): `findClip` and `findNote` skip a
frozen track, `addClip`, `addLane` and `moveClipToTrack` into it refuse, and time insert/delete and section moves refuse while any
track is frozen (they would leave the copy behind). Reading is not locked, and neither are mute, solo, name, colour, fader or
pan. The UI says why ("Unfreeze <track> to edit it"). Duplicating a frozen track copies the music, unfrozen.

A refused time or section edit (move, place again, option-drag copy, delete with bars, variation switch, or a paste or
Option copy-drag that would grow a section) changes nothing, adds no undo step and shows one warning toast over the
timeline, "Unfreeze <track> to move sections or change time", naming the first frozen track. The doc keeps the reason
(`TimelineDoc::takeRefusal`) and `AppUndoManager::recordTimelineChange`, which every such gesture goes through, reports it
once (`onTimelineEditRefused`), so a new gesture needs no message of its own. An AI `placeSection` plan is refused before
it applies and says the same in the reply.

## Unfreeze

One undo step that clears `Track::freeze`. The engine switches the chain on and the copy off at the next publish. The rendered
file stays in the project, like a take, so redo plays it again. Modules resume with whatever internal state they had when they were
switched off (a delay line or a reverb tail is not flushed), so the first notes after an unfreeze can ring with an old tail.

## The header chip, the key and the look

Every MIDI and audio track row has a snowflake chip beside the show-module button (`TrackFreezeButton`, id `trackFreezeButton`). Its
screen-reader name is the verb it will do ("Freeze Lead" / "Unfreeze Lead") and its tooltip says what freezing does and shows the
shortcut. The chip stays enabled when a freeze would be refused: pressing it puts the reason in a warning toast over the timeline. The same action is the
row menu's Freeze Track / Unfreeze Track and, on a frozen clip, the menu's Unfreeze item. The key is `timelineFreezeTrack` (default
Cmd+Shift+Opt+F, rebindable, acts on the focused row).

`TrackFreezeUi` owns the one 160 ms tween (80 ms with Reduce Motion, instant with Animations Off, never on a project load) that lights
the chip and eases the clips; `FrozenTrackLook.h` holds the colours (drained clip, cool tint, hatch, snowflake mark) so the header and
the lane agree. The hatch is drawn by `paintAnchoredHatch` (the missing-audio hatch uses it too): its stripes take their phase from the clip's true left edge, never from the area being repainted, so the playhead's narrow repaints add up to the same stripes one whole paint draws (`TimelineClipLaneHatchTest`). Every lane and panel edit entry point asks one predicate (`TrackFreezeUi::isTrackFrozenForUi`, via `refuseEdit` /
`refuseClipEdit`), which says "Unfreeze <track> to edit it" once per 1.5 s per track, as a warning toast over the timeline. Every refusal (a freeze or unfreeze that cannot start, a render that is refused or fails, an edit of a frozen track) goes through `MainComponentRenderToAudio::refuse`; only the success and cancel lines ("Froze ...", "Unfroze ...", "Rendered ...", "Render cancelled") stay on the status bar, and `RefusalToastGuard` scans the render and freeze files so a new refusal cannot call the status bar directly. The design card is `TrackFreeze` in the design
system.

## Dragging clips onto a frozen track

A frozen track takes no clips. While any clip of a dragged selection would land on a frozen track's row or take lane,
or the pointer is over one, the whole selection stays where it was: no sideways move, no Option copy, no render drop.
The same warning toast says why as the pointer arrives, and dragging off the frozen row carries the drag on. A selected
clip that is itself frozen holds the selection the same way. A file held over a frozen row says the same while it hovers.

## Save format

`freeze` is written on a track only while it is frozen, so a project that never froze anything is byte-identical to one saved
before freezing existed. A malformed freeze loads as not frozen and never fails the load.
