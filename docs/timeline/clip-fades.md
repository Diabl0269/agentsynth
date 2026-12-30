# Clip Fade Handles and Volume Line

How an audio clip's fades and volume are shown and edited on its [clip lane](clips.md) and in the audio clip editor.

## Fade handles and the clip volume line

An **audio** clip (a MIDI clip has none) that is selected or under the pointer shows two 10 px fade handles under its name strip (fade in left, fade out right), a round **curve dot** on each fade's slope, and the **clip volume line**: a thin horizontal accent line across the whole visible clip, 2 px drawn over a faint 12 px accent band (14% opacity), 16 px tall to grab. Its height shows `gainDb` (-96 dB at the bottom, +36 dB at the top). It can be dragged from any point along it, so on a long clip the target is always under the pointer; where a fade handle sits on the line, the handle takes the press. They are drawn by `ClipFadeGainHandles` (`TimelineClipLaneArea/ClipFadeGainHandles*.cpp`) and are
not drawn on a clip narrower than three handles plus 8 px or shorter than a handle plus 14 px (38 by 24 px on the lane). The class
asks its surface everything through a small `Host` interface (document, undo, mapping and snap, which clips, their rects, the
keyboard clip); the lane answers through `LaneHost`, a nested class of a friend of the lane so the lane header stays small, and the
audio clip editor answers for itself, so both surfaces share the drag maths, commit, keys and painting.

- **The name stays put.** A clip's name is pinned at its top left (`ClipFadeGainHandles::nameBounds`, short of the link
  mark): no fade, selection or hover moves it. The lane's fade handles start 13 px down, under that name strip
  (`kNameStripHeight`), so they never cover it; the audio clip editor names its clip in its header, so its handles stay at the
  top. A row too short for the strip and a handle shows the name and no handles. With no pointer on a strongly up-bent
  fade the curve dot rests further down its slope, toward the silent end, to stay under the strip.
- **Selected or hovered.** One list, `ClipFadeGainHandles::shownClips()` (the selected clips, the clip under the pointer and
  the one being dragged), is what the painter, the press, the cursor, the tooltip, the double-click and the anchors all ask,
  so a handle that is drawn works and one that is not drawn never takes a press. Hover needs the Select tool and a track that
  is not frozen. The handles fade in over 160 ms and out over 110 (`ClipFadeGainHandlesHover.cpp`, one `KeyedTween` for all
  clips; at once under Reduce Motion or with animations off), moving from one clip to the next cross-fades them, and
  the pointer's place is kept, so a scroll, a zoom, an undo or a tool change under a resting pointer is followed at the next paint.
- **A hovered clip's line is thin to grab.** While the clip is not selected the volume line answers on the 4 px around it
  (`kGainHoverHitHeight`) and its faint band is not drawn, so a press anywhere else still selects and moves the clip; a selected
  clip has the full 16 px. A drag on a hovered clip's handle edits that clip and leaves the selection as it was (in the
  audio clip editor the piece becomes the current one, as any press on it does); a click that moves nothing selects the clip,
  and Shift+click adds it to the selection, as anywhere else on it.
  A clip under 48 px tall, such as one on a take lane, keeps the thin line when selected too, with no
  faint band, so its middle still moves it.

- **Fades.** Dragging a fade handle sets the fade length in beats from the clip's own edge, measured from where the pointer
  grabbed the handle (a handle at fade 0 sits a few px inside the edge, so the first move shifts the fade by the move only,
  never by that gap), on the snap grid, up to the clip's whole
  length. Holding Shift drags finely (a tenth of the movement) and off the grid, landing between
  grid lines; pressing or releasing Shift mid-drag never jumps. The silenced part is shaded with the ramp line over the waveform.
- **One fade pushes the other.** A fade dragged or keyed past the other shortens it (`ClipFadeGainHandles::withFade`), so the
  two never exceed the clip together and one may take all of it. It is worked out from the values the drag began with, so
  dragging back in the same gesture gives the other fade its length again; the release is one undo step for both, the held
  drag plays both and Esc drops both. While both change the readout reads "Fade in 3.25 · out 0.75". Shortening never touches
  the other fade. Where the two fade ends meet, the handles sit side by side about that point (fade in left), so each stays
  grabbable at every split, on the narrowest clip too; a curve dot a pushed handle would cover is hidden.
- **Preset shapes.** Right-clicking a fade (its handle, its curve dot or the shaded part above its slope) opens its shapes:
  Straight, Fast start, Slow start, Gentle fast and Gentle slow, with a tick on the current one; below the slope the clip
  keeps its own menu. Shift+F10 reaches them as "Fade in shape" and "Fade out shape" in the clip's menu (the lane's, the
  editor's piece menu and its selection menu). A shape is only a value of the fade's one curve (0, +/-0.6, +/-0.25), one undo
  step, and the drawn curve glides to it. The names are true in time: a fade out measures its curve from the clip's end,
  so its values carry the opposite sign ("Gentle fast (-25%)"). (`ClipFadeGainHandlesShapes.cpp`.)
- **Fade curves.** Each fade bends by its curve, `Clip::fadeInCurve` / `fadeOutCurve`, -1 to 1 (0 = straight, the linear ramp
  every older project has). The shape is the power curve g(t) = t^k with k = 4^-curve, t running from the silent end (0) to full
  level (1), so +1 bows the slope up (fast out of silence, k = 1/4) and -1 sags it (k = 4); a fade out measures t from the clip's
  end, so the same sign bows the same way. One function, `synth::fadeCurveGain` (`Source/Timeline/FadeCurve.h`), is what the
  engine plays (`TimelineAudioSourceModule`) and what the lane, the editor and the dots draw. The curves are saved only when not 0,
  so a project with straight fades saves byte for byte as before, and an older file loads straight; split, join, duplicate,
  stretch, copy and paste and section stamps carry them, and a cut edge is straight. The **curve dot** (a handle-sized round dot in
  the handles' style, shown only on a fade at least 30 px wide) rests half way along the fade on the curve. While the pointer is
  over the fade it sits on the curve at the pointer's x (10% to 90% of the fade, short of the corner handle), so it can be taken
  from any spot; a press on the dot wins over the volume line, which keeps the rest of its length, also where the two cross.
  When the pointer leaves it eases back (at once under Reduce Motion or with animations off). Dragging bends the curve so the
  point taken hold of follows the pointer, up, down and along (`curveThrough`, the closed form of the power curve; a press
  alone bends nothing, Shift counts a tenth of the travel), the readout beside the pointer reads "Curve +40%" ("Straight" at 0),
  and a double-click straightens it (one undo step; the clip under it does not open). Its cursor is the up/down one and its
  tooltip names the drag, Shift, the double-click and the keys.
- **Volume.** Dragging the line up or down changes `gainDb` by 0.25 dB per pixel in 0.1 dB steps, clamped to -96 to +36 dB
  (the model accepts any value and the engine plays silence from -100; the line keeps to a usable range, so older projects load
  unchanged). Holding Shift drags finely, a tenth of the movement (`kFineDragFactor`); pressing or releasing Shift mid-drag never makes
  the value jump. The cursor is the up/down resize one over the line. The waveform is drawn as tall as the gain makes it, and bends
  toward the clip's edge where it plays above full scale ([Louder than full scale](clips.md#louder-than-full-scale)). The value
  shows in a pill beside the pointer while the line is held ("-4.5 dB"; a fade's reads "Fade in 2 beats" under its handle), and the line's tooltip names the value and the keys.
- **Undo and redo glide.** A Cmd+Z or Cmd+Shift+Z that changes a clip's fades, fade curves or gain eases the drawn fade shading, handles, dots, volume line and
  waveform height from the old values to the restored ones over the shared 160 ms (`KeyedLevelsTween`, synced from the lane's refresh by
  `ClipFadeGainHandles::syncGlide`; the editor syncs in its own refresh). The document is final at once; Reduce Motion and Animations Off
  land it at once, and a drag's own commit never glides.
- **Preview equals commit, and the preview is heard.** A drag keeps its values in the handle object, never in the document; the
  lane paints from them, and each movement hands them to the document's mix preview (`TimelineDoc::setClipMixPreview`, at most
  every 30 ms with a trailing hand-off so a resting pointer is heard where it rests), which `TimelineSnapshot::buildFrom` plays in
  place of the stored values and the app republishes through `AudioEngine::publishTimeline`, so the drag is heard while it moves.
  The preview is beside the document: it is never saved, never an undo step, never a revision or a listener call. The release
  commits exactly the drag's values (`setClipFades`, `setClipFadeCurves`, `setClipGainDb`) in one `recordTimelineChange` and only
  then ends the preview, so the sound after the release is the held sound and one Cmd+Z undoes the drag. Esc abandons it and puts
  the old picture and sound back; a press on a handle with no movement adds no undo step. On the audio side a playing clip whose
  level changed glides from its old envelope to the new one across one block, so a live drag never clicks. A handle, a dot or the
  line takes the press before the clip's edge-resize zone and body drag, with no modifier or with Shift (the fine drag); the
  corner handles win over a dot, a dot over the line.
- **Keys.** Rebindable Timeline actions on the selected audio clip, one undo step each: `timelineClipFadeInShorter` / `Longer`
  (Shift+Alt+Left / Right), `timelineClipFadeOutLonger` / `Shorter` (Ctrl+Alt+Left / Right; Ctrl+Alt+Shift off the Mac, where Cmd+Alt+arrows stay free), `timelineClipGainUp` / `Down`
  (Shift+Up / Down; 0.5 dB), `timelineClipFadeInCurveUp` / `Down` (Shift+Alt+Up / Down) and `timelineClipFadeOutCurveUp` / `Down`
  (Ctrl+Alt+Up / Down; Ctrl+Alt+Shift off the Mac), 10% a press. Fades step one grid division and push the other fade as a drag does. The clip's screen-reader text adds
  ", gain -3.0 dB, fade in 1 beat" and, for a bent fade, " curved +40%".
- **Crossfades.** Where two audio clips on one track overlap partway (e.start < l.start < e.end < l.end), the later clip fades in and
  the earlier one fades out over the overlap, linearly, so the two gains sum to one (`synth::crossfadedFades`,
  `Source/Timeline/AudioClipCrossfade.h`). `TimelineSnapshot::buildFrom` raises the played fades and the lane shades them from the same
  rule (`synth::raisedFades`); the stored fades are never rewritten, and a longer fade of the clip's own is kept with its curve (a
  crossfaded side plays straight). A clip lying inside another or starting
  at the same beat has no meeting edge and simply sums, as before. Muted clips are left out.
- **Automatic edge ramp.** An edge that cuts into its file (the start of a clip that starts inside it, the end of a clip that
  stops before the file does) plays a 4 ms linear ramp, so a trim or a split in the middle of a sound does not click. It is
  never stored: it applies only where the edge has no fade or crossfade, and never at a seam where the neighbouring clip
  carries on the same file at the same gain and `sourceBpm` (an untouched split plays sample for sample like the unsplit
  clip; [pitch-shifted](clips.md#pitch) halves ramp anyway, their stretchers' phases do not meet). Change the tempo so the seam no longer lines up and both sides ramp. A clip too short for two ramps shares its
  length between them. `Source/Timeline/AudioClipEdgeDeclick.h`: the snapshot records which edges are eligible and which
  clips meet them; `TimelineAudioSourceModule` and the lane read `synth::clipEdgeRamps`, so the drawn shade (visible once
  zoomed in far enough for 4 ms to be a pixel) is what plays. The handles stay on the stored fades. A frozen track's
  playback gets none: the ramps are already in its file.
- **Test mode.** The lane's state probe reports `clipMix` (each audio clip's stored fades and gain, plus `fadeInCurve=` /
  `fadeOutCurve=` when bent), `clipEdgeRamps` (which edges ramp) and `handleReadout`; the hidden anchors `clipHandleFadeIn`, `clipHandleFadeOut`, `clipHandleGain`,
  `clipHandleCurveIn` and `clipHandleCurveOut` sit over the first selected (else the hovered) audio clip's fade handles, the centre of its volume line
  and its curve dots (`Tools/ui-verify/scenarios/audio-clip-fade-gain-handles.yaml`, `fade-curves.yaml`, `clip-handles-hover.yaml`).
