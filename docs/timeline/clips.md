# Timeline Clip Lanes

`Source/UI/Timeline/TimelineClipLaneArea/` (`synth::ui::TimelineClipLaneArea`, declared in
`TimelineClipLaneArea.h`) fills the lanes region below the ruler — `getLanesBounds()` minus the
ruler strip, the same rect the bar/beat grid is painted into — with per-track rows of `synth::Clip`
rects: drag to move, drag an edge to trim, a context menu to split/duplicate/delete, and marquee
multi-select.

Selection is backed by `synth::ui::ClipSelectionModel`
(`Source/UI/Timeline/ClipSelectionModel.h`), the clip analogue of `SelectionModel`
(`docs/layout/selection.md`) — a `std::set<synth::ClipId>` with the same
add/remove/toggle/setSelection/retainOnly contract, ordered ascending by id so a batched move or
delete always walks clips in a stable order regardless of click order.

## Source layout

One file per concern; the class is declared in `TimelineClipLaneArea.h`, with constants shared by
two or more units in `TimelineClipLaneInternal.h`:

| Unit | Concern |
|------|---------|
| `TimelineClipLaneArea.cpp` | Ctor, `TimelineDoc` wiring, row/rect geometry, hit-testing, core `paint()` |
| `TimelineClipLanePainting.cpp` | Tool affordances (drag/draw/split-preview ghosts), the peaks cache, live-recording strip |
| `LiveMidiTakeLayer.cpp` | A recording MIDI take's notes, drawn over the lane (and on the piano roll) until it commits ([transport](transport.md#notes-appear-while-a-midi-take-records)) |
| `TimelineClipLaneWaveform.cpp` | Waveform painting: filled outline and RMS body paths; interpolated peaks zoomed in; the real samples from disk below one bucket per pixel (see app-wiring) |
| `WaveformLevel.h` | How tall a sample draws once the clip's gain is counted, bent toward the edge above full scale |
| `WaveformSampleCache.*`, `WaveformDraw.h` | The cached raw-sample blocks the zoomed-in waveform reads, the asset-rate sample span, and the filled-path column drawing shared with the live strip |
| `TimelineClipLaneMouse.cpp` | Mouse handling, drag-preview/auto-scroll, double-click clip creation, file drag/drop |
| `TimelineClipLaneSelection.cpp` | Selected-clip span query, panel-scoped `keyPressed`, marquee begin/update/end |
| `TimelineClipLaneKeyboard.cpp` | Clip keyboard mode: stepping/opening/moving the keyboard clip, its accent ring, its screen-reader description |
| `TimelineClipLaneEditTools.cpp` | Active tool/cursor/gestures and their previews, clip renaming, clip context menu |
| `TimelineClipLaneRange.cpp` | The Range tool: the range drag and Shift-extension, range painting, the range verbs and menu |

## Ownership and z-order

`TimelinePanelComponent` owns the `ClipSelectionModel` and the lane area (`getClipSelection()` /
`getClipLaneArea()`); the lane area holds the selection model and the shared `TimelineViewState` by
reference, exactly the relationship the ruler has with the view state. `MainComponent` forwards its
one `AppUndoManager` in (`TimelinePanelComponent::setUndoManager`), the same wiring block that
installs the doc, transport and track-header host ([tracks](tracks.md)).

`TimelinePanelComponent::paint()` paints the bar/beat grid directly — that stays the ONE place the
grid is painted ([view](view.md#the-lanes-grid)). The lane area is added as a child positioned over
exactly that same rect, *before* the playhead overlay (added last). Since JUCE always paints a
parent before its children, the result is grid → clips → playhead with no extra bookkeeping.

## Row geometry

`Metrics::timelineTrackRowHeight` (56 px, code-only) is the single row height both the track-header
column and the clip-lane area lay out at — see [tracks](tracks.md#the-track-header-column).
`TimelineTrackHeaderComponent::kRowHeight` is kept as the matching headless literal fallback rather
than deleted, read by both components' `dynamic_cast<AppLookAndFeel*>`-with-fallback pattern.

`TimelineClipLaneArea::computeClipRect(viewState, trackIndex, startBeat, lengthBeats, rowHeight)`
is a pure static function — no doc, no component — computing `[beatToX(start), beatToX(start +
length)]` × `[row * rowHeight, rowHeight]`, so geometry is unit-testable with no component or
LookAndFeel at all.

## Rendering

Every track in doc order gets one row; every clip on it, a rounded rect filled with
`synth::ui::resolveTrackColour(track.colourArgb, trackIndex, track.muted || clip.muted)` — the
track-header colour resolver ([tracks](tracks.md#colour)), reused rather than re-invented, dimmed
when **either** flag is set, since the two are independent in the model: a clip the user muted
individually dims exactly like one sitting on a muted track. Plus a name (width > ~40 px) and a
thin pitch-mapped note preview (width > ~24 px, clip-relative note beats offset by the clip's
current — possibly mid-drag — start).

A muted clip keeps its shape, its selection border and its waveform or notes, and loses only the
fill/border brightness and its name label's alpha (`kMutedClipLabelAlpha`) — painted straight from
`synth::Clip::muted` on the doc, **never** from a `TimelineSnapshot`, which does not contain a
muted clip at all (see [`architecture/timeline.md`](../architecture/timeline.md#timelinesnapshot-the-audio-threads-view-of-the-timeline)).
Selected clips get a brighter border and a slight fill lift.

Repaints happen only on doc changes (`refreshFromDoc()`, routed in from
`TimelinePanelComponent::timelineChanged()`, which also calls `ClipSelectionModel::retainOnly` so a
clip removed by any path can never stay selected), view-state changes (zoom/scroll/snap), and
interactions — never a timer. The one exception is an undo or redo: a clip whose start, length or row it changed glides its rectangle from where it was drawn (`TimelineClipLaneArea::glideRestoredClips`, a `KeyedRectTween` keyed by clip id, 160 ms `easeOutCubic`, off screen and under Reduce Motion at once). The notes glide with it by the sizing rule: a moved or Carry-contents clip shifts them with its left edge, a Stretch clip scales them from the old span to the new, a Trim clip leaves them at their absolute beat so the edge slides over them ([undo-glide.md](../layout/undo-glide.md)).

## Select-tool gestures

Everything below is `EditTool::Select`'s gesture table — the only tool that drags, resizes,
marquees or double-click-authors. Switching away from Select disables all of it; see
[edit-tools](edit-tools.md) for what the other five do instead.

| Gesture | Effect |
|---|---|
| Click a clip | Selects it, replacing the selection unless Shift/Cmd/Ctrl, which toggles just that clip |
| Click empty lane space | Deferred: only a press that never becomes a drag clears the selection on mouse-up — the same `pendingEmptyCanvasClick` trick `GraphEditor::mouseDown/mouseUp` uses for the canvas, so a drag is never mistaken for a deselect |
| Drag from empty lane space | Marquee — intersection hit-test (`clipHitTestMarquee`), additive with Shift. There is no drag-to-pan here (scrolling is wheel-only, see [view](view.md#wheel-and-trackpad-bindings)), so a plain drag also starts a non-additive marquee |
| Drag a clip's body | Moves it, and every other selected clip, by one Snap-quantised beat delta shared across the whole selection, computed from the clip that was grabbed and clamped so no clip's start goes below 0 (the clips are drawn standing there, and "Starts at bar 1" shows beside the pointer while the drag asks for earlier; no toast follows), **plus** one shared track-row delta (see **Cross-track drag**) |
| **Alt** + drag a clip's body | Copy-drag: the originals stay exactly where they are, doc and screen both; release commits a `duplicateClip` + `moveClipToTrack` per dragged clip at the destination, and the **copies** end up selected. Alt is re-read on every drag event, so it can be pressed or released mid-drag to switch between copy and move without restarting the drag. There is no Alt-**click** action — copying a clip onto itself is not something anyone asks for by clicking. A copy that would run past the end of the section it lands in makes that section longer so the whole copy fits (see below); a plain move is trimmed instead |
| Drag within 6 px of the right edge | Resizes the clip's length, Snap-quantised, floored at 1/16 beat, and held at the end of the section placement the clip starts in (`capToPlacementEnd`; while held, "Make the section longer first" shows beside the pointer and no toast follows; no sections, no cap); the left edge likewise stops at the start of the placement the clip starts in, with the same hint; what happens to a MIDI clip's notes is the **Sizing** mode (see **Edge sizing**) |
| Drag within 6 px of the left edge | Moves the start and shrinks or grows the length so the **end** stays fixed; the notes follow the **Sizing** mode (see **Edge sizing**). One undo step restores geometry and notes |
| **Option** + drag an edge | Stretches that one drag whatever the Sizing mode says (Logic, Reaper and Bitwig's key). Option is re-read on every drag event, on a bare modifier change and on every display frame of the drag, so pressing or releasing it mid-drag switches the drag in place, the pointer still or not |
| Right-click a clip | `PopupMenu`: **Split at pointer** (enabled only when the Snap-quantised pointer lands strictly inside the clip), **Split at playhead** (Opt+X; the clicked clip, or the whole selection when it is one of several; greyed unless the playhead is strictly inside one of them), **Glue with next** (enabled only when a legal join target exists — greyed out, not hidden, so the menu's items never move around), **Duplicate**, **Duplicate linked** (greyed for an audio clip) and, on a linked clip only, **Make unique** ([linked clips](linked-clips.md)), **Fit to key** (a MIDI clip with notes and a key; moves every note to the nearest note of the clip's key as one undo step; greyed otherwise), **Fit all clips to key** (only when the clicked clip is one of two or more selected clips: fits each selected MIDI clip to its own key, the song key when it has none, as one undo step; audio clips and clips with no key are skipped; greyed when none can be fitted; `synth::fitClipsToTheirKeys`), **Mute**/**Unmute** (one toggling item, labelled for what the click will do), **Rename…**, **Delete**, and — for an audio clip only (non-empty `assetRef`), below a separator — **Relink audio…**, **Convert to melody** and, below another separator, **Reverse** and **Normalize** ([below](#reverse-and-normalize)), **Pitch up a semitone**, **Pitch down a semitone** and **Reset pitch** ([below](#pitch)), then, below another separator, **Render to audio track** ([render to audio track](render-to-audio.md); greyed with "(no mixer channel)" when the clip's track reaches no channel). It preserves the existing selection, the same rule `GraphEditor`'s cable and canvas menus follow |
| Double-click a clip | Opens its editor (`onClipDoubleClicked` → `TimelinePanelComponent::openClipEditor`): an audio clip the audio clip editor (see **The audio clip editor**), a MIDI clip the drum machine on a Drum Kit track, else the piano roll |
| Double-click empty lane space | Authors content on the row under the pointer — see **Adding content** |
| Drop an audio or MIDI file from the OS | Imports the first one onto the audio or MIDI row under the cursor, or onto new tracks under the last one — see **Adding content** |
| Delete / Backspace | Deletes every selected clip as ONE undo step; returns `false` (key falls through) when the selection is empty. Cmd+Z brings them back **selected** (and the keyboard clip on the one the delete took from keyboard mode), the view following the first; Cmd+Shift+Z deletes them again and leaves nothing selected |
| Escape | Mid-drag (move, edge resize, stretch, marquee, range, draw): abandons the drag (`cancelDrag`): the document, preview and undo history are as before the press, the release commits nothing, and the selection is untouched (a marquee puts back the selection it replaced; a range returns to the previous range). Otherwise clears the selection; returns `false` when it is already empty |
| P | **Loop the selection** — see **Loop the selection** below |

## Edge sizing

What an edge drag does to a MIDI clip's notes is the user setting `timelineClipSizingMode` (`trim`, `carry`,
`stretch`; Trim when unset), the same in every project and chosen with the **Sizing** field on the edit-tool strip
([edit tools](edit-tools.md#the-sizing-field)):

| Mode | Left edge | Right edge |
|---|---|---|
| **Trim** | Notes keep their absolute beat: a shrink drops the notes before the new edge and cuts a straddling one (it keeps its id), a grow leaves the new space empty. The clip leaves its link group | Notes stay put; a note past the new end is kept, unheard, so growing the edge back brings it back |
| **Carry contents** | Notes keep their place inside the clip, so they travel with the edge (the behaviour before the left-edge trim existed); the end crops them | Same as Trim (notes are anchored to the clip's start) |
| **Stretch to fit** | Note starts and lengths scale by new length / old length (a note never shrinks under 1/1024 beat) | Same |

One rule, `synth::clipEdgeResult` (`Source/Timeline/TimelineDoc/ClipEdgeSizing.h`), decides all six: the lanes paint
the drag's preview from it (`TimelineClipLaneArea::resizePreviewFor`) and the drop commits it through
`TimelineDoc::resizeClipEdge`, so the last drag frame is the frame after release. A linked copy shares notes and
length, so it previews and takes every mode's change too, except a left Trim, which unlinks the dragged clip
([linked clips](linked-clips.md)).

**With snap on, the drawn clip glides from one grid line to the next** instead of popping. The preview jumps to each
new line at once (hit tests and the drop read it, never the drawn rectangle) and `TimelineClipLaneArea::updateDragPreviewFromLastPointer`
retargets the clip's `clipGlide_` tween, the one an undo uses, from where the clip is drawn to the new line, for the
dragged clip and its linked copies. The notes inside follow by the sizing rule (Trim keeps them on their beat under the
sliding edge, Carry takes them along with the left edge, Stretch scales them), and a whole-clip move drag glides the same
way. A step under 1 px (snap off, where the preview moves a pixel or less per pointer event) is not eased, so the clip
stays with the pointer. The glide still running at the drop carries across the commit, and Cmd+Z glides back. An
Option copy-drag moves ghosts, not the clips, so nothing glides until Option is let go; then `setCopyDrag` eases the clips
from their places to the drag's, and pressing it eases them back home. Plain under Reduce Motion and Animations Off.

While stretching, a small pill on the clip's top right shows the new length as a percentage of the original audio's
length (`synth::stretchShareOfOriginal`): a clip first stretched to 150% and dragged on to 200% reads "200%", and "100%"
once it is back at the original length.
An **audio** clip under **Trim** keeps its sound where it is in the song. Dragging its left edge hides or uncovers its
beginning (the end stays): `sourceStartSeconds` moves with the edge by the playback mapping
(`sourcePositionForClipBeat`, so a clip that follows the song's tempo and a tempo change are both right), and the edge
stops where the asset begins (source 0). The waveform stands still under the moving edge, in the drag preview, the glide
and undo. A fade keeps its length, shortened only when the clip becomes shorter than it. A reversed clip is a new file
read from 0, so it can be trimmed and uncovered again, but not extended past that file. Under **Carry contents** the
audio travels with the left edge, so the clip only changes span. Under **Stretch** (the mode or Option) its audio is time-stretched to the new length at
the same pitch, with the Signalsmith engine the Sounds view uses for loops: on the drop the lanes hand the new span to
`onAudioClipStretchRequested`, and `MainComponentAudioImport::stretchAudioClip` renders the audio the clip plays now
(`synth::audioStretchWindow`: from its source offset for its length at the current tempo) with
`soundbrowser::renderStretchedWindow`, imports the copy like a dropped file (`<name>-stretch<percent>.wav` in the
bundle's `Audio/`, or `Recordings/` before the first save) and points the clip at it from 0 s, fades scaled, as one undo
step (`synth::applyAudioClipStretch`). Undo plays the previous file again; every file stays in the project. The render
blocks for about a second per minute of audio, so a clip over a minute (`kMaxStretchWindowSeconds`), or one whose file
is missing, resizes instead and the status bar says why.

**Stretching again starts from the original audio.** The clip saves `Clip::stretchOrigin` (original `assetRef`,
`offsetSeconds`, `ratio`): time t in the clip's asset is `offsetSeconds + t * ratio` in the original. The next stretch
maps the clip's window through it (so a trim or split after a stretch keeps just the part shown) and renders the
original with the cumulative ratio, so 150% and back to 100% never stacks artifacts. At a cumulative ratio of exactly 1
nothing is rendered: the clip points at the original and its window again, and the origin is cleared. The status bar
percentage is the cumulative one. If the original file is gone the current asset is the source and starts a new
origin. `setClipAsset` to a different asset (relink, a destructive edit) clears the origin, so the next stretch starts
from the audio the clip then plays. Split, duplicate and copy/paste carry it; the unused-asset cleanup and the
`Recordings/` adoption on save treat the origin ref like `assetRef`. It is saved as an optional `"stretchOrigin":
{"assetRef", "offsetSeconds", "ratio"}` on the clip (written only when set; a project without it, or with an unreadable
one, loads as none), and untrusted timeline input may not carry it. The drag previews the stretch already: an audio clip's
waveform is always drawn from its stored span into the dragged rectangle.

**A clip that follows the tempo stretches without a render.** On a clip with a `sourceBpm`
([loops follow the tempo](#loops-follow-the-tempo)) a Stretch drag keeps the file and only scales the clip's tempo by
new length / old length (`synth::applyWarpedClipStretch`, fades scaled, one undo step), so the same audio now covers
the new span; the status bar names the new tempo. A tempo that would leave 10 to 1000 BPM refuses the stretch and the
clip resizes instead.

## Fade handles and the clip volume line

An **audio** clip (a MIDI clip has none) that is selected or under the pointer shows two 10 px fade handles under its name strip (fade in left, fade out right), a round **curve dot** half way along each fade's slope, and the **clip volume line**: a thin horizontal accent line across the whole visible clip, 2 px drawn over a faint 12 px accent band (14% opacity), 16 px tall to grab. Its height shows `gainDb` (-96 dB at the bottom, +36 dB at the top). It can be dragged from any point along it, so on a long clip the target is always under the pointer; where a fade handle sits on the line, the handle takes the press. They are drawn by `ClipFadeGainHandles` (`TimelineClipLaneArea/ClipFadeGainHandles*.cpp`) and are
not drawn on a clip narrower than three handles plus 8 px or shorter than a handle plus 14 px (38 by 24 px on the lane). The class
asks its surface everything through a small `Host` interface (document, undo, mapping and snap, which clips, their rects, the
keyboard clip); the lane answers through `LaneHost`, a nested class of a friend of the lane so the lane header stays small, and the
audio clip editor answers for itself, so both surfaces share the drag maths, commit, keys and painting.

- **The name stays put.** A clip's name is pinned at its top left (`ClipFadeGainHandles::nameBounds`, short of the link
  mark): no fade, selection or hover moves it. The lane's fade handles start 13 px down, under that name strip
  (`kNameStripHeight`), so they never cover it; the audio clip editor names its clip in its header, so its handles stay at the
  top. A row too short for the strip and a handle (under 24 px of clip) shows the name and no handles. On a strongly
  up-bent fade the curve dot moves down its slope, toward the silent end, to stay under the strip.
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
  the handles' style, shown only on a fade at least 30 px wide) sits half way along the fade on the curve; dragging it up or down
  bends the slope 1% per pixel (Shift: a tenth), the readout beside the pointer reads "Curve +40%" ("Straight" at 0), and a
  double-click straightens it (one undo step; the clip under it does not open). Its cursor is the up/down one and its tooltip
  names the drag, Shift, the double-click and the keys.
- **Volume.** Dragging the line up or down changes `gainDb` by 0.25 dB per pixel in 0.1 dB steps, clamped to -96 to +36 dB
  (the model accepts any value and the engine plays silence from -100; the line keeps to a usable range, so older projects load
  unchanged). Holding Shift drags finely, a tenth of the movement (`kFineDragFactor`); pressing or releasing Shift mid-drag never makes
  the value jump. The cursor is the up/down resize one over the line. The waveform is drawn as tall as the gain makes it, and bends
  toward the clip's edge where it plays above full scale ([Louder than full scale](#louder-than-full-scale)). The value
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
  clip; [pitch-shifted](#pitch) halves ramp anyway, their stretchers' phases do not meet). Change the tempo so the seam no longer lines up and both sides ramp. A clip too short for two ramps shares its
  length between them. `Source/Timeline/AudioClipEdgeDeclick.h`: the snapshot records which edges are eligible and which
  clips meet them; `TimelineAudioSourceModule` and the lane read `synth::clipEdgeRamps`, so the drawn shade (visible once
  zoomed in far enough for 4 ms to be a pixel) is what plays. The handles stay on the stored fades. A frozen track's
  playback gets none: the ramps are already in its file.
- **Test mode.** The lane's state probe reports `clipMix` (each audio clip's stored fades and gain, plus `fadeInCurve=` /
  `fadeOutCurve=` when bent), `clipEdgeRamps` (which edges ramp) and `handleReadout`; the hidden anchors `clipHandleFadeIn`, `clipHandleFadeOut`, `clipHandleGain`,
  `clipHandleCurveIn` and `clipHandleCurveOut` sit over the first selected (else the hovered) audio clip's fade handles, the centre of its volume line
  and its curve dots (`Tools/ui-verify/scenarios/audio-clip-fade-gain-handles.yaml`, `fade-curves.yaml`, `clip-handles-hover.yaml`).

## The audio clip editor

Double-clicking an **audio** clip (or pressing the Open Clip key on it) opens the audio clip editor in the clip lanes' place, the
way Cubase opens its Sample Editor in the lower zone: `TimelinePanelComponent::openClipEditor` sends a clip with an `assetRef` to
`openAudioClipEditor` (`TimelinePanelComponent/TimelinePanelAudioClipEditor.cpp`), a MIDI clip to the drum machine or the piano
roll as before. The editor is `AudioClipEditorComponent` (`Source/UI/Timeline/AudioClipEditor/`), held in an
`AudioClipEditorHost` beside the roll and the drum machine, at the same rect, with the same cross-fade in (`FadeVisibility`) and
the same leaving picture out (`FadeOutPicture`); `clipEditorOpen()`, `openClipEditorGrid()`, the ruler's mapping override and
the playhead's local client all include it, and opening any editor closes the other two.

- **What it shows.** A header with the shared Clips back chip, the clip's name (`ClipEditorHeader.h`) and, on the right, the
  gain and fades ("Gain -3.0 dB, fade in 2 beats (Curve +40%), fade out 0 beats"; a live drag's values). Below the ruler band, the
  clip, opened fitted to the width (16 px in from each side), in its track colour, with its waveform drawn by the lane's own painter
  (`TimelineClipLaneArea::paintWaveformFor`: the same peaks and sample caches, so zoomed this far it draws the real samples), as
  tall as the clip gain makes it, and the lane's fade shading and handles over it at 14 px. The playhead is drawn at the
  editor's own x. What it opened on is its **span** (`AudioClipEditorSpan.h`: the track and the clip's start and end). The
  clip and every piece cut from it are shown, and one of them is the **current piece** that the header, handles and keys
  act on. A separate clip of the track that already lay over the opened one is not a piece: it is not drawn here and no
  edit here touches it (the span records it as an outsider when the editor opens, and an undo that brings one back does
  not make it a piece).
- **Zoom and scroll** (`AudioClipEditorViewport`). The view is the editor's own: the hidden lanes never move. Cmd+wheel and
  pinch zoom about the pointer (over the editor or its ruler); a wheel or two-finger swipe scrolls; Zoom In / Zoom Out glide
  about the middle. Shift+Z fits the whole span, Z the selected part or else the current piece, Opt+Z the loop, Opt+Shift+Z goes back, the lanes' own
  keys and `TimelineViewFit` glide (160 ms; lands at once under Reduce Motion or Animations Off). Zoom goes as deep as the
  lanes' and as far out as the lanes', or further when a long recording needs it to fit; scrolling stops at the span's ends.
  **An edit never refits**: the view stays where it was put (a resize refits only a view still fitted). While playing, with
  Follow on, the view follows the playhead inside the span (Page or Smooth, as set); scrolling by hand holds it until play
  starts again or Follow is switched back on. A fade handle or a selection held at the left or right edge scrolls, and
  Follow waits until that drag is over.
- **Edits.** The handles and curve dots are the lane's (`ClipFadeGainHandles`): the same drag maths, snapped to the timeline's snap
  setting at the editor's zoom (Shift: fine and off the grid), the same preview kept apart from the document and heard while held,
  the same one `recordTimelineChange` on release, the same double-click that straightens a curve and the same rebindable keys
  (Shift+Alt+Left / Right / Up / Down, Ctrl+Alt+Left / Right / Up / Down or Ctrl+Alt+Shift off the Mac, Shift+Up / Down) on the current piece. The lane reads the
  same document, so it shows the change at once.
- **Selecting a part** (`AudioClipEditorSelection`, `AudioClipEditorSelectionEdits.cpp`). A drag across the waveform with the
  Select or Range tool selects a part, on the lanes' `RangeSelectionModel` and look (`RangeWash.h`): both ends snap to the
  timeline's snap setting, then stop at the span's ends, so an off-grid clip end can still be reached. Shift+click or
  Shift+drag moves the end that was dragged last and keeps the other; Shift+Left / Shift+Right step it one grid line, starting at
  the playhead when it is inside the span, else at the current piece. A click lets the selection go; so does picking a tool
  that works on whole pieces.
  - **The press rule.** In the Select tool a handle drawn under the pointer takes the press first (a fade corner, the gain
    or volume control, whatever `ClipFadeGainHandles::press` says it covers), and only a press no handle wants starts a
    selection. So a control added to the handles wins its own band without a change here. In the Range tool every press
    selects. A press with Shift is never a handle's.
  - **Zero crossings with snap off.** With the timeline's snap off, each edge of a drag (and of a Shift+click) lands on the
    nearest place within 10 ms where the audio under it crosses zero, so a cut there does not click; with none there, or
    in a gap, the edge stays at the pointer, and a piece's own start and end stay reachable. The crossing is judged on the
    sum of the channels (`synth::nearestZeroCrossing`), read through the lane's sample cache a block at a time, never on the
    audio thread. Shift+Left / Shift+Right follow the same rule, keeping the unmoved grid step when a crossing would hold
    the end back.
  - **The strip.** On release a small strip grows out of the part, near its foot, with **Delete**, **Keep only this**,
    **Split at edges**, **Reverse** and **Normalize** (`AudioClipEditorStrip`, built from one list of actions that a new edit
    is added to), in the timeline bar's [neutral look](../layout/chrome.md#neutral-chips). It follows scrolling and zooming over what is on screen of the part, shows icons only where the editor is too narrow for the
    captions, and shrinks back when the part goes. Reduce Motion fades it; Animations Off lands it.
  - **The edits.** Delete (Delete or Backspace) removes the part and leaves its gap; Keep only this (Shift+Opt+K,
    `timelineClipKeepSelection`) removes everything else in the span; Split at edges cuts at both ends and makes the part the
    current piece. Nothing moves, each is one undo step, and the strip goes afterwards (freezing the track closes the editor).
    These three cut the pieces shown and nothing else (`audiospan::cutAtEdges`), so a separate clip lying over them on
    the track keeps its audio, even one that lies wholly inside the span. A track too full for the cuts (4,096 clips)
    refuses the edit with a message and nothing changes. New edges play the automatic 4 ms ramp of any cut into a file; a split alone changes nothing you hear. An edit with
    nothing to do is greyed: all three over a gap, Split when both ends are already edges, Keep only this when the part is
    everything. A right-click inside the part offers the same edits.
  - **Reverse and Normalize on the part** (`AudioClipEditorPartEdits.cpp`) cut at both edges and do the clip menu's own
    [Reverse and Normalize](#reverse-and-normalize) to the pieces inside, each piece by itself (a part over two pieces
    reverses each in place; their order stays). Their keys, Shift+Opt+R and Shift+Opt+N, act on the part while there is
    one, from the waveform and the strip. The cut and the change are **one undo step**; the audio is read first, so a
    refusal (silent, missing file, over five minutes) cuts nothing and shows the lanes' message. The same part **stays
    selected** with the strip up, to hear it, undo it or apply the other. Both are greyed over a gap. The waveform
    cross-fades to its new shape as after a cut, and again on undo. A reversed part gets the short edge fades of
    [Reverse](#reverse-and-normalize), so it does not click.
  - **P** loops the part, or the whole span with nothing selected.
- **Tools and pieces** (`AudioClipEditorTools.cpp`). The timeline's tool applies inside the editor, with the same cursor:
  Split cuts the clicked piece at the pointer (snapped), Glue joins it with the next piece shown, Erase deletes it (the gap stays, so
  the other pieces do not move) and Mute toggles it; Range selects a part (above) and Draw does nothing here. Opt+X cuts the pieces shown at
  the playhead, never another track's clips. The previous and next clip keys move the current piece and Delete removes it.
  A cut, the zero-crossing search and the glue check find their place in the file through the song's tempo map
  (`Timeline/ClipSourceTime.h`), as playback does, so a cut after a tempo change sounds no different. The lanes' own
  splits (Split at pointer, Split tool, Split at playhead, the range's Split at edges) use it too.
  A right-click, or the context-menu key, offers Split at pointer, Split at playhead, Glue with next, Mute and Delete. Every
  edit is the lane's own, so each is one undo step and a frozen track refuses it. **Glue keeps only the first piece's
  settings**, so it is refused, with a message saying why, unless the two would play exactly as one: they touch, play the
  same audio straight on, and have the same gain, tempo and mute, with no fade where they meet. A cut, glue, erase, mute,
  reverse or normalize, and its undo, cross-fades from the pieces as they were, with the time and curve of the lanes' cover over a split clip
  (a plain fade, so Reduce Motion keeps it, shorter; Animations Off lands).
- **Closing.** Escape cancels a live drag first (a selection drag goes back to what was selected before), then lets the
  selected part go, then closes; the back chip closes too. The lanes fade back with the keyboard
  on them, the clip still selected. The editor closes itself when no piece is left in its span (an undo of the import, the last piece deleted) and when
  the project is replaced.
- **Keyboard and screen reader.** The editor is one Tab stop (Tab from a track row reaches it while it is open); Tab walks to
  the strip's buttons while it shows, then the back chip, the Pitch box, and back; on the strip Left / Right step
  between its buttons,
  going round at the ends, Home / End jump to the ends, Down goes back to the waveform and Return presses. The
  selection's keys work from the strip too, and Space still plays. It is titled "Audio clip editor", its value is the clip's
  name with the readout and the selected beats, and the handles'
  tooltips name their keys.
- **Pitch.** A **Pitch** box at the right end of the header shows the current piece's shift and takes a new one
  ([below](#pitch)).
- **Not in it yet.** Slicing, trimming inside the editor and warp markers.
- **Test mode.** The editor's id is `timelineAudioClipEditor`; its hidden probe `audioClipEditorState` reports `open`, `clip`,
  `readout`, `pitch`, `pitchBox`, `handleReadout`, `dragging`, `focused`, `pieces`, `pixelsPerBeat`, `firstBeat`, `fitted`, `tool`, `mutedPieces`, `splitPreviewBeat`,
  `selectionStart`, `selectionEnd` (-1 with nothing selected) and `strip`; the hidden anchors `audioEditorHandleFadeIn`, `audioEditorHandleFadeOut`,
  `audioEditorHandleGain`, `audioEditorHandleCurveIn` and `audioEditorHandleCurveOut` sit over its handles and dots (`Tools/ui-verify/scenarios/audio-clip-editor.yaml`,
  `audio-clip-editor-view.yaml`, `audio-clip-editor-tools.yaml`, `audio-clip-editor-select.yaml`,
  `audio-clip-editor-part-edits.yaml`).

## Reverse and Normalize

An audio clip's menu (right-click, or Shift+F10 on the keyboard clip), below Relink and Convert to melody, has **Reverse**
and **Normalize**. Both act on every audio clip of the selection when the clicked clip is one of several (MIDI clips and
clips on a frozen track are left out), as one undo step; both are rebindable Timeline actions (`timelineClipReverse`,
Shift+Opt+R, and `timelineClipNormalize`, Shift+Opt+N) and rows in the command palette, greyed until an audio clip is
selected; with a part selected in the open audio clip editor the palette rows act on that part. The undo history names them "Change clip audio" and "Change clip gain".

- **Reverse follows the stretch pattern.** `MainComponentAudioImport::reverseAudioClips` reads the audio the clip plays now
  (from its source offset for its length, at its own tempo when it follows the song's, else the song's), writes it backwards
  with `soundbrowser::renderReversedWindow` (32-bit float WAV at the file's rate, at most two channels, so nothing rounds or clips), imports it like a dropped
  file (`<name>-reversed.wav` in the bundle's `Audio/`, with its waveform sidecar) and points the clip at it from 0 s
  (`synth::applyAudioClipReverse`). The clip keeps its start, length, fades, gain and tempo; the stretch origin is cleared with
  the asset change, so a later stretch starts from the reversed audio. Only the part of the window the file holds is written
  (never padded with silence), so Reverse twice plays the original window again, sample for sample, from a second copy. The
  original file stays in the project, so undo plays it again. The copy is a whole file, which takes no automatic edge ramp,
  so where the window was cut out of a longer file the clip gets a stored fade there, the one
  [Render to audio](render-to-audio.md#what-is-rendered) uses (4 ms, only where the edge is sounding): at its start when
  the file went on past the window, at its end when the window began inside the file. A fade already at that edge is kept,
  and the fades are part of the same undo step. A clip over five minutes (`kMaxReverseWindowSeconds`), or whose
  file is missing, is refused with a status-bar message and nothing changes.
- **Normalize is a clip gain write, no audio.** `soundbrowser::windowPeak` reads the loudest sample of the same window and
  `synth::normalizeGainFor` turns it into the gain that brings it to `kNormalizeTargetDb` (-1 dBFS, 1 dB of headroom), in 0.1 dB
  steps and inside the handle's -96 to +36 dB range; a clip that needs more is held at +36 dB and the status bar says so.
  The write replaces any gain the clip had (it lowers a clip above the target), so the result is the same whatever the gain
  was; a silent clip is refused. Undo is the gain handle's own `setClipGainDb` step.
- **The waveform fades, it never pops.** The lane records what each audio clip was last drawn from, preview included
  (`WaveformMorph`); when a refresh finds the clip on other audio or at another gain (Reverse, Normalize, Relink, any undo or
  redo of them), the old picture fades out over the new one in place (`FadeAmount`, 110 ms, 80 ms under Reduce Motion, at
  once with Animations Off). A gain-handle drag draws its preview, so its commit changes nothing visible, and an
  undo of one glides the drawn gain, so it takes no cross-fade on top (`WaveformMorph::sync` skips a clip whose gain is easing).
- **Tests**: `Tests/Timeline/AudioClipProcessTests.cpp`, `Tests/Project/ClipReverseNormalizeTests.cpp`,
  `Tests/UI/Timeline/TimelineClipLane/TimelineClipLaneProcessTests.cpp`; on a selected part
  `Tests/UI/Timeline/TimelinePanel/TimelinePanelAudioClipEditorPartEditTests.cpp` and `Tests/Timeline/ZeroCrossingTests.cpp`; scenario `Tools/ui-verify/scenarios/audio-clip-reverse-normalize.yaml`.

## Pitch

An audio clip can be shifted in semitones and cents **without changing its speed or length** (Cubase's Transpose on the
Info line). `Clip::pitchSemitones` is kept to the cent within two octaves each way (`Timeline/ClipPitch.h`).

- **Setting it.** The audio editor's **Pitch** box (type and Return; Up / Down a semitone, Shift ten cents; Escape or
  clicking away drops an unapplied edit); `timelineClipPitchUp` / `timelineClipPitchDown` (Cmd+Up / Down, Ctrl off the Mac,
  rebindable) on the selected audio clips or the open one, each keeping its own offset; the clip menu's **Pitch up**,
  **Pitch down** and **Reset pitch**; the command palette. One undo step each. MIDI and frozen clips are skipped.
- **Showing it.** A shifted clip draws `+3 st` at its bottom right, clear of the fade handles that show on hover (it fades in, out and
  between values); screen readers hear "pitch plus 3
  semitones". The waveform is unchanged.
- **Playback.** The same live stretch as a loop that follows the tempo ([below](#loops-follow-the-tempo)), at ratio 1 when
  it keeps its own speed, offline export included. At 0 st a clip needing no stretch is the plain copy, bit for bit.
  A clip first shifted while the song plays sounds unshifted until the prefetch thread has made its stretch.
- **Carried by** split, duplicate, copy/paste, range copies, linked sections and Glue (the first clip's, as for gain).
  Relink, Reverse and Normalize keep it. Pieces with different pitch cannot be glued in the audio editor, and Convert to
  melody writes its notes at the shifted pitch.
- **Saved** as an optional `"pitchSemitones"`, written only when set; a value outside -24 to 24, or on a clip with no
  audio, makes the project malformed.
- **Tests**: `ClipPitchTests.cpp`, `ClipPitchAudioTest`, `TimelinePanelClipPitch`.

## Loops follow the tempo

An audio clip with a tempo of its own (`Clip::sourceBpm` above 0) **follows the song's tempo**: each of its beats is
the same piece of its file at any song tempo, and playback stretches the audio live at the same pitch, so a tempo change
never cuts the loop off or leaves a gap (Cubase's Musical Mode, Ableton's Warp). A clip with `sourceBpm` 0 (a recording,
an imported file, every clip from before this) plays its file at its own speed, as it always has.

- **Where the tempo comes from.** A Loop from the Sounds view whose tempo is known: a drop on an audio track or the "New
  audio track" strip, and Return with an audio track selected. The clip is made from the original file (or, with Match
  key shifting it, a key-only copy at the loop's own tempo, [loops match the song](../layout/sound-browser.md#loops-match-the-song)),
  `lengthBeats` is the file's length at the loop's tempo, and the tempo is set in the same undo step as the clip.
- **The mapping.** Source seconds for beat `b` of a clip at `start` are `sourceStartSeconds + (b - start) * 60 /
  sourceBpm`, with no song tempo in it (`synth::clipSecondsPerBeat`, `sourcePositionForClipBeat`). Split, trim, range
  copies, duplicate, copy/paste and linked sections carry the tempo and advance the source by the clip's own beat; the
  waveform draws the same span.
- **Playback.** The stretch ratio is song BPM / clip BPM (clamped to 1/4 to 4); at a ratio of 1 the file plays
  bit-exact through the normal copy path ([streaming](../architecture/app-wiring.md#live-warp)).
- **Saved** as an optional `"sourceBpm"` on the clip, written only when set; a value outside 10 to 1000 BPM makes the
  project malformed.
- **Tests**: `Tests/Timeline/AudioClipWarpTests.cpp` (offline bounces at twice and half the loop's tempo keep the
  pitch and fill the clip's beats, the loop's own tempo plays the file untouched, a recording keeps its speed,
  consecutive warped reads have no gaps, a locate recovers), `Tests/Timeline/TimelineDoc/ClipLiveWarpTests.cpp` (the
  setter, split, trim, ranges, duplicate, save and load).

## Cross-track drag

A plain (non-copy) move drag previews **one shared track-row delta** for the WHOLE dragged set,
derived from the vertical drag distance (`round(dy / rowHeight)`), legal only if **every** dragged
clip's destination row exists and accepts its payload. `TimelineDoc::moveClipToTrack`'s kind rule:
an audio clip (non-empty `assetRef`) only onto a `TrackKind::Audio` row, a MIDI clip only onto
`TrackKind::Midi`, neither onto `Automation`.

The exception: MIDI clips dragged onto an Audio row [render there](render-to-audio.md#dragging-onto-an-audio-track)
instead.

An illegal drop for **any** clip in the set clamps the whole group's row delta back to 0 — a
same-lane move — rather than dropping only the clips that would have fit and silently tearing the
selection apart. `getPreviewRowDeltaForTest()` is the row delta the in-flight drag would apply.

A copy-drag never moves the originals on EITHER axis: `effectiveGeometryFor` and `effectiveRowFor`
share the same `copyDrag_` guard — they must agree, or the original slides while its row holds — so
the destinations paint as translucent ghosts (`paintDragGhosts`: source-track colour at 0.4 alpha
plus a 1 px outline, no name label; a real blur would be per-frame image filtering, which
`docs/layout/rendering.md` rules out) while the source clips keep painting where they
are. Ghost geometry comes from one helper (`dragGhostRectFor`) shared with
`getDragGhostRectsForTest()`, the same single-enumeration reasoning as `buildVisibleCables()`.

## Edge auto-scroll

`Source/UI/Timeline/EdgeAutoScroll.h` is a small pure helper — the function
`edgeScrollVelocity(pos, lo, hi, zonePx, maxSpeed)`, the press rule `EdgeIntent`, and the shared constants `kEdgeZonePx`
(24 px edge-zone width) and `kEdgeAutoScrollMaxPxPerSec` (540 px a second). It deliberately holds no
timer and no component reference, so "how fast does an edge-drag scroll" is one decision
the clip lanes and the piano roll both read rather than two that could silently drift apart.

Velocity is 0 in the dead middle band, ramps linearly with penetration depth from 0 at the zone's
inner edge to `maxSpeed` right at the component edge, and clamps at `maxSpeed` beyond it — a
pointer JUCE still reports after being dragged off the component entirely must not fly the view
away.

`TimelineClipLaneArea::updateAutoScrollArming()` hands the pointer to its `EdgeScrollTimer`, whose frames (one per
display refresh, on the shared `EdgeScrollPump`) run gated on **both** a Move or Resize drag being active AND the last known pointer
sitting inside the edge zone — the timer never runs for any other reason, including a marquee or a
plain hover. Each `autoScrollTick()` re-checks both conditions (the drag can have ended, or the
pointer moved back to the dead zone, since the last check), scrolls `TimelineViewState` by
that frame's eased step (`horizontalStepPx() / pixelsPerBeat` beats), and — because no `MouseEvent` fired this frame, only the
view moved — calls `updateDragPreviewFromLastPointer()` to re-derive the in-flight drag preview
against the same last-known pointer position but the NEW scroll offset.

**That re-derivation only works because the drag-delta maths is beat-anchored, not pixel-anchored.**
`deltaBeats = viewState_.xToBeat(pointer.x) - mouseDownBeat_` reads the delta through `xToBeat`'s
own `firstVisibleBeat` term every time, rather than caching a pixel offset computed against the
view position at `mouseDown`, so a scroll mid-drag — from an auto-scroll tick, or in principle any
other scroll — is absorbed by that term instead of silently invalidating a stale pixel delta.

Every scroll tick fires `onViewScrolledByDrag` so `TimelinePanelComponent` repaints the ruler and
itself; the ruler has no other way to learn the shared view state moved, since it is not a drag
participant. Headless seams: `tickAutoScrollForTest()` drives one tick without a real timer, and
`isAutoScrollTimerRunningForTest()` observes the gating.

## Inline rename

`beginRenameClip(ClipId)`, reached from the context menu's **Rename…**, opens a `juce::TextEditor`
over the clip's name area, pre-filled and `selectAll()`ed: Return commits through `renameClip()`
(which calls `TimelineDoc::setClipName` — trims, rejects a blank result, one undo step), Escape
cancels, and losing focus **commits**. Clicking away is a commit, not a cancel, the same as every
other in-place rename in this app.

Any rename already in flight commits first if a second one opens, and the editor detaches itself
**before** either outcome runs, so the `onFocusLost` callback its own teardown fires re-enters to a
null editor and stops rather than double-committing. `getRenameEditorForTest()` is the test seam: a
live `juce::TextEditor` is no more testable than a `juce::PopupMenu`.

## One undo step per gesture

Every drag and trim previews locally — a member offset or length, read back by `paint()` through
`effectiveGeometryFor()` — and commits to the doc exactly once on mouse-up, through
`AppUndoManager::recordTimelineChange`. A multi-clip move or a multi-clip Delete is one
`recordTimelineChange` call however many clips it touches, mirroring
`GraphEditor::dragSelectionBy()` / `finalizeSelectionDrag()` and `deleteSelection()`'s
one-transaction contract for modules.

`showMenuAsync` never runs headlessly, so the context menu's Split/Glue/Duplicate/Mute/Delete
actions are exercised in tests through `applyClipContextChoice(ClipId, choice, pointerBeat)` — the
same menu-without-the-menu idiom `TimelineTrackHeaderComponent::applyBindingMenuChoice` /
`applyContextMenuChoice` establish ([tracks](tracks.md#test-seams)). `ClipContextChoice` also
carries `Rename`, which is deliberately **inert** in that function: renaming opens a
`juce::TextEditor` rather than mutating the doc, so its commit path is `renameClip()` and this enum
case exists only so the menu's whole vocabulary is enumerable.

## Edit tools

`handleToolMouseDown()` routes every non-Select tool. Split, Glue, Erase and Mute act **immediately
on press** — a DAW's tool click is expected to land under the finger, not on release — and hit-test
a clip first: a click on empty lane space with any of these four held does nothing at all,
deliberately, rather than falling through to a selection change, which would make an Erase click
look like it selected something.

All four route straight into `applyClipContextChoice` — **the tool and the menu item are the same
code path**, which is what keeps "the tools are an accelerator for the menu" literally true:

- `Split` → `SplitAtPointer` at the Snap-quantised pointer beat
- `Glue` → `GlueWithNext` against `findGlueTarget(id)` — the clip on the SAME track with the
  smallest `startBeat` at or after `id`'s end. **A gap is a legal join target**, since
  `TimelineDoc::joinClips` treats a gap as silence and only rejects an overlap; picking the
  abutting clip only would make the tool silently inert on the very arrangement — clips with gaps
  — where gluing is most useful
- `Erase` → `Delete`
- `Mute` → `ToggleMute`

None of the four ever starts a drag, a marquee, a trim or the double-click authoring gestures:
every mouse-move and mouse-up is a no-op while one of them is active, so a mis-aimed drag can never
silently move or trim a clip instead of doing the click action.

**Draw** is the one exception with a drag. Press anchors on the **floor-snapped** beat of the row
under the pointer (`floorSnappedBeatAt` — the grid line at or *before* the click, so the clip lands
in the cell it was aimed at) on a **Midi** row only: an Audio row's content is an imported asset and
an Automation row's is breakpoints, neither of which a pencil can draw. Drag grows a ghost rect to
the **ceil-snapped** beat under the pointer (`ceilSnappedBeatAt`, floored at one snap division — or
`kMinClipLengthBeats` with Snap off — so a drag that has entered a cell always includes the whole
cell); release commits. A press that never dragged falls back to `createMidiClipAt`, the SAME
one-bar-clip authoring gesture the empty-lane double-click uses, so a plain pencil click and a
plain double-click land in the same place.

## Range tool

**Range** (key **2**) selects a span of TIME rather than objects: a rectangle of beats across a
contiguous run of track rows, held by `synth::ui::RangeSelectionModel`
(`Source/UI/Timeline/RangeSelectionModel.h`). It is independent of `ClipSelectionModel` — a range
covers parts of clips and empty space alike — and stored as the two corners the user dragged
between, an **anchor** and an **extent**, each a `(TrackId, beat)` pair. Holding track ids rather
than row indices means a range survives a track reorder and dies cleanly (`refreshFromDoc` clears
it) when either corner's track is removed. The lane area owns the model; the panel reads it
(`getRangeSpan()`) for Copy/Cut.

- **Drag** anywhere — on a clip or on empty space — to make a range. Both edges snap to the grid
  (never below beat 0); dragging above the first row or below the last clamps to it. A press that
  never gains width is a click, and a click dismisses the range. Pressing never moves, trims or
  selects a clip.
- **Shift+click / Shift+drag** extends the live range from its anchor, so the far edge stays put.
- **Exclusive with the clip selection.** Making a range clears the clip selection, and a range lives
  only while the Range tool is active — `setActiveTool` clears it on the way out, as do a paste and
  Select All (both end with clips selected). So Copy/Cut/Delete are never ambiguous about which of
  the two they act on.
- **Painting** is deliberately unlike the marquee (accent fill + accent border all round, gone on
  release): the range washes its covered rows in `textPrimary` at low alpha and marks only its two
  time edges with accent lines, because it is a span that stays. The drag repaints only when the
  snapped extent or its row changes, and only the union of the old and new rects, through the same
  `requestToolPreviewRepaint` seam the other tool previews use.

**Verbs.** Each is ONE `recordTimelineChange`, with the transport's tempo (`songTempo()` for Split at edges, else `secondsPerBeat()`,
120 bpm with no transport) handed to the doc so an audio clip cut from the left keeps playing the
audio that was under it (see [the doc's range edits](../architecture/timeline.md)). The range stays
after a verb, as in Cubase.

| Input | Verb |
|---|---|
| **Delete / Backspace** | delete the range's contents (`RangeChoice::Delete`) — clips inside go, clips crossing an edge are trimmed or split back to it |
| **Shift+Delete** | the same, then close the gap — every later clip on the range's tracks moves left by its length (`DeleteCloseGap`); automation and markers stay put |
| **Right-click inside the range** | the range menu: Split at edges / Delete / Delete and close gap (`showRangeContextMenu`, protected virtual; headless tests drive `applyRangeChoice` instead) |
| **Cmd+C / Cmd+X** | copy / cut the range (`TimelinePanelComponent::copyRange` / `cutRange`) — see below |
| **Cmd+V** | paste at the playhead, the same paste a clip copy uses |
| **P** | loop exactly the range's span |
| **Escape** | dismiss the range |

A verb over empty time (nothing to split or delete) changes nothing and leaves no undo entry.

**Copy/Cut** fill the SAME clip clipboard a clip copy does, so paste — kind-aware target rows,
snapping, one undo step, the pasted clips ending up selected — is shared rather than written twice.
Each entry is `TimelineDoc::clipToRange` of a clip on a covered track: the part inside the range,
notes clipped and re-based, an audio fragment's `sourceStartSeconds` advanced by what was cut off
its left, and the fade at any cut edge zeroed. Its relative start is measured from the **range
start**, not the earliest clip, so leading empty space in the range survives the paste. A cut is
the copy followed by the lanes' own `Delete` verb, so Cut and Delete can never remove different
things; `MainComponent`'s Copy/Cut commands route to the range whenever
`TimelinePanelComponent::hasRangeSelection()` is true.

## Split at playhead

The rebindable `timelineSplitAtPlayhead` action (Timeline category, default Opt+X, Alt+X off the Mac; Cubase's Split at
Cursor key, since Logic's Cmd+T is Add...) cuts at the playhead's exact beat (no snap). Targets: the selected clips that
have the playhead strictly inside them; with nothing selected, every clip the playhead is inside, on every track. A
selection the playhead misses cuts nothing and says so in a toast (it never falls back to unselected clips). This is
Cubase's and Logic's rule as we know it; neither was re-checked live. It is the same `TimelineDoc` cut as the Split
tool (`synth::splitClipAtSongBeat`: an audio clip's right half keeps the audio under the cut, through tempo changes, fades are zero at the cut, a linked
clip leaves its group), one undo step for all clips, the selection stays on the left halves (the left half keeps the clip's id; a redo of
the cut brings the right half back but selects it only when nothing selected is left, see
`TimelineClipLaneArea::glideRestoredClips`), and playing or paused makes no difference. The cut has no animation of its own: nothing moves, so Reduce Motion changes nothing. The panel's
`keyPressed` takes the key from any timeline focus (not with a clip editor open); the clip menu item and the command
palette row call the same `synth::ui::splitatplayhead::splitAt` (`UI/Timeline/ClipSplitAtPlayhead.cpp`). It is
panel-scoped (an edit of the timeline's own selection). Tests: `TimelinePanelSplitAtPlayheadTests.cpp`.

## Split and draw previews

The audio clip editor shows the same Split line (`UI/Timeline/SplitPreviewLine.h`) over its pieces: at the snapped
beat, only where a click would cut, and gone when the pointer leaves, the tool changes or the view moves under it.

Both previews are gated on the previewed STATE changing, never on raw pointer movement, mirroring
the paint-count discipline `TimelinePlayheadOverlay::requestRepaintStrip` establishes.
`updateSplitPreview(pos)` recomputes the hovered clip plus snapped beat, compares against the
cached pair, and only then calls the virtual `requestToolPreviewRepaint(region)` with the union of
the old and new preview rects — pointer movement inside one snap cell over the same clip costs zero
repaints. `updateDrawGesture` / `commitDrawGesture` follow the identical rule for the Draw ghost
rect.

`requestToolPreviewRepaint` is the ONE seam both previews cost through — a test subclass overrides
it and counts, the same pattern `PianoRollComponent::requestRepaintPreviewStrip` and the playhead
overlay's own seam use; `getSplitPreviewForTest()` / `getDrawGhostRectForTest()` expose the state
itself, so a test can assert on it without decoding pixels. `mouseEnter` re-applies the active
tool's cursor and `mouseExit` drops the Split preview, so a hover line never survives the pointer
leaving the lanes.

## Waveform look

An audio clip's waveform is one solid shape in a deep shade of the clip's own colour, with a denser core inside
it, on a linear amplitude scale. Picked against other DAWs:

| DAW | Default look | Scale |
|---|---|---|
| Cubase | Event-colour tint, darker outline, optional interior fill | Linear |
| Audacity | Peak shape in blue, RMS as a lighter inner layer | Linear (dB optional) |
| Pro Tools, Reaper, Bitwig | Peak shape in a contrasting shade of the clip colour; RMS optional or absent (from public descriptions, not checked side by side) | Linear by default |

The common thread is that the peak envelope is the solid, readable shape and RMS, when shown, is a quieter
inner layer; nobody draws the waveform as a grey wash. So:

- **Peak shape** (min to max per column): the clip colour as it shows on the lane (its fill over `bg-1`) moved
  toward black, or toward white on a dark clip, until it reaches 3:1 contrast with the clip
  (`kWaveformMinContrast`). It is opaque, so the lane never shows through.
- **RMS core** (+-rms): the same shade, a further step toward black or white. A sine's core sits at about 70% of
  its peak, a drum hit's is thin, so the core shows how loud a part sounds, the peak shape how far it swings.
- **Sample line** (zoomed past 2 samples per pixel) and a version 1 sidecar without RMS: the peak shade. From 3 px
  per sample a dot fades in on every sample, full at 6 px.
- **Zoom depth**: the timeline zooms to 8 px per sample ([view](view.md#beat-and-pixel-mapping)); only the columns and
  samples on screen are computed.
- **Scale**: linear, so a part 6 dB quieter draws half as tall. No dB or log display. The one exception is a clip its own
  gain takes past full scale, next.
- **Live strip**: the same rule from the strip's own fill (accent over `bg-1`), so a take looks the same while it
  records and once it is a clip.

`waveformInkFor()` (`TimelineClipLaneWaveform.cpp`) is the one place the colours come from.
`TimelineClipLaneWaveformLookTests.cpp` checks the contrast for every palette colour (plain, selected, muted) in
every built-in theme, the core step, the linear scale and live/committed parity.

### Louder than full scale

A clip whose gain takes its peaks above full scale (0 dBFS) does not draw a flat block cut off at its edge.
`WaveformLevel` maps each sample to a height:

- At a gain of 0 dB or below, or when the clip's loudest peak stays under full scale, the height is the plain linear one.
- Above that, heights are linear up to a knee and grow with the logarithm of the level from there, so the clip's loudest
  peak just reaches the edge, nothing leaves the clip and a louder part always draws taller. The knee is found from how far
  over the loudest peak goes, so the shape moves smoothly while the gain is dragged and does not jump at 0 dB. A logarithm
  keeps parts apart even at +36 dB, where a soft clip curve would draw them all at the edge.
- What plays above full scale is drawn in the theme's warning colour (`overLevelInkFor`), moved away from the clip and
  the wave until it stands apart from both. The tint says "over full scale here": the clip's own level, before the
  track's fader and effects, so it is not a clipping light.

It is the drawing only; the sound is untouched. The lane, the audio clip editor and the undo glide share it
(`TimelineClipLaneBoostedWaveTests.cpp`).

## Waveform sidecar backfill

An imported or relinked audio clip gets its `Peaks/<stem>.agpk` sidecar when it is imported. A project saved before
that has audio clips with no sidecar, which draw no waveform. When a project bundle opens,
`MainComponentAudioImport::backfillMissingPeaks` collects every audio clip whose audio resolves but whose sidecar does
not, writes each missing sidecar once on a background thread (the load is not held up), then clears the lane area's
peaks cache and repaints so the waveforms appear. It never touches the document, so the project is not marked
unsaved. Tests: `Tests/App/MainComponent/MainComponentPeaksBackfillTests.cpp`.

## Relink audio

Offered whenever the clicked clip's `assetRef` is non-empty, whether the asset currently resolves
(a plain re-point) or is missing — see
[`architecture/app-wiring.md`](../architecture/app-wiring.md#asset-management)'s asset-management section for the
missing-asset placeholder this same field drives.

Unlike the three tool actions above, this is a plain callback (`onRelinkAudioRequested`) rather
than a `ClipContextChoice`: it needs a host `juce::FileChooser` and a `synth::AssetManager` import,
neither of which `TimelineClipLaneArea` has. `MainComponent::promptRelinkClipAsset` opens the
dialog and calls `relinkClipAsset(id, chosenFile)`; the headless path,
`MainComponent::relinkClipAssetForTest(id, chosenFile)`, calls the same function directly and never
goes through the menu (or `showMenuAsync`) at all.

The import lands in the current bundle's `Audio/`, or — with no bundle yet — the app-data
`Recordings/` convention. Every other clip that shared the OLD ref is rewritten alongside the
clicked one, as ONE undo step.

## Convert to melody

Two items follow "Relink audio..." on an audio clip's menu: **Convert to melody (as sung)** and **Convert to melody
(snap to key and grid)**. Both pitch-track the clip's audio, cut it into notes, and add a NEW instrument track named
"<clip name> melody" (the plain Add track > Instrument > Oscillator build) holding a MIDI clip over the same bars. The
track, the clip and its notes are one undo step, and the new clip is selected. They are a callback
(`onConvertToMelodyRequested(id, snapToKey)`), like relinking, and are hidden when the host does not set it.

- **As sung**: each note's pitch is the nearest semitone of its median pitch, each note on its own;
  starts and ends stay where the singer put them (no grid).
- **Snap to key and grid**: pitch goes to the key note nearest the sung pitch (tuning taken out, never rounded to a
  semitone first) in the song key; with no song key the key is detected from the notes
  (pitch classes weighted by length) and set on the new clip, so it carries the key it was snapped to. Starts and ends
  snap to the timeline's current snap division, never coarser than a 1/16 note (a quarter of a beat; the timeline's
  default quarter-note snap is for placing clips, and would merge quick notes), a note is at least one step, and the
  line is one voice: a note running into the next one's start is trimmed to it, and two notes that snap onto the same
  step are spread to consecutive steps so none is lost.

**The take's tuning.** When snapping to a key, a hum that is flat or sharp all the way through is corrected with one
offset for the whole take (as sung is not corrected): the duration-weighted circular mean of the notes' fractions of a
semitone (`synth::melody::tuningOffset`), subtracted before snapping and in key detection. It is 0 with fewer than
`kMinTuningNotes` notes, or when the fractions agree less than `kMinTuningAgreement` or less than a take of that length
could by chance (`sqrt(kTuningChanceBound / notes)`). Drift inside a take is not corrected.

**The clip keeps the take.** `Clip::humTake` holds the cut notes (seconds, fractional pitch as sung, level), the tempo,
the take length and the fix settings. It is saved as an optional `"humTake": {"secondsPerBeat", "lengthBeats",
"settings": {"tuning", "cleanUp", "octaves", "gridBeats", "gridAmount", "key"?}, "notes": [[startSec, endSec, midi,
rmsDb]]}` on a MIDI clip. A project without it loads as before; a block with any missing or out-of-range value loads as
none. Untrusted timeline input may not carry it. Duplicate, linked copies, copy/paste, track duplicate and undo carry
it; splitting, joining, trimming the clip or giving it audio drops it.

**Fixes.** Every fix is recomputed from the take, so no setting degrades another. The order is clean up (join fragments
under 60 ms apart and under a semitone, then drop notes under 120 ms), octave (a note over 9 semitones from the median
moves by whole octaves), key, grid (an amount from 0, as sung, to 1, on the grid). Key and grid are separate settings.
`refixTake` changes the settings of a clip that was edited by hand: edited, deleted and added notes are left as they are
and counted. `rankTakeKeys` lists the keys a take could be in with how many of its notes each holds. No menu or panel
calls the fixes yet; Convert uses the take's settings for its two modes.

The new melody clip can then be selected and a song asked for in the AI chat: the plan is built around that melody
([song steps](../ai/song-steps.md#a-given-melody)).

The analysis runs on a background thread (`MainComponentConvertToMelody::request`): it reads the clip's range with its
own reader, mixes it to mono, pitch-tracks and cuts it, and places the notes with `takeMelody`, while the status bar says "Finding the melody in
...". The result is applied on the message thread only if the clip still exists; with no notes the status bar says
"No melody found in this clip" and nothing changes. Limits: one voice (a chord or a full mix gives noise), a
60-1000 Hz range, at most the first 10 minutes of the clip, and at most `TimelineDoc::kMaxNotesPerClip` notes.

The DSP is in `Source/Timeline/Melody/`: `PitchTracker` (YIN, streaming-capable), `NoteCutter` (vibrato and scoop do not
split a note), `TakeTuning`, `TakeFixes` (the one quantiser), `TakeRefix`, `TakeKeys`, `MelodyQuantize` and the
`humToMelody` entry. Tests: `Tests/Timeline/HumToMelodyTests.cpp` (synthetic hums), `TakeFixesTests.cpp` (tuning and
fixes, with a real singer's cut notes), `TimelineDoc/ClipHumTakeTests.cpp` (the saved take), `Tests/UI/Timeline/TimelineClipLane/ConvertToMelodyMenuTests.cpp` (the menu) and
`Tests/App/MainComponent/MainComponentConvertToMelodyTests.cpp` (the track, clip, notes and one undo step).

## Adding content

Recording and the AI tools are not the only ways in: the gestures below (and
[Import MIDI](#importing-a-midi-file)) author content directly, and each is ONE undo step.

**Double-click empty lane space.** The row under the pointer decides what happens. A **Midi** row
gets a new clip at `floorSnappedBeatAt(x)` — the snap grid line at or *before* the click, never
after it, so the clip lands in the cell it was aimed at — one bar long (the transport's time
signature, 4 beats with no transport), auto-named `"Clip N"` from the row's clip count, selected,
and then fired through the SAME `onClipDoubleClicked` hook a clip double-click uses, so the user
lands straight in the piano roll ready to draw notes.

**Two Sections preferences** sit beside it (Preferences > Timeline), both read at use time: `timelineShowSectionsStrip`
(default on) shows the [Sections strip](sections.md), and `timelineSectionsCoverOnDrop` (default off) makes dropping a
section cover the music where it lands instead of pushing it later.

**Except when it spans the loop locators.** `locatorSpanForDoubleClick(clickedBeat)` is the pure
rule: when the `timelineDoubleClickSpansLocators` preference is on (**default ON**), a transport is
installed, the locators define a real span (`loopEnd > loopStart`) AND the clicked beat falls inside
`[loopStart, loopEnd)`, the clip is authored at `startBeat = loopStart` with `lengthBeats = loopEnd
- loopStart` instead. Every other case keeps the one-bar behaviour exactly. Four details that are
decisions, not accidents:

- The beat tested is the **RAW, unsnapped** beat under the pointer. Snapping first could push a
  click that landed outside the span into it, or the reverse, and the question being asked is where
  the user actually clicked.
- The span is **half-open**: a click exactly ON the right locator is a click in the bar *after* the
  loop, and authoring a locator-length clip there would run past where the user pointed.
- Looping being switched **off** does not matter — the locators are a *range*, and a degenerate
  span (`end <= start`) is also what "no locators set yet" looks like, so both fall back to one bar.
- Only the double-click path asks. The **Draw tool** goes through the same `createMidiClipAt` but
  passes no length override, because a pencil drag states its own length.
- Whatever the length, a new clip **stops at the end of the section placement it starts in**
  (`TimelineDoc::capToPlacementEnd`, applied in `createMidiClipAt` and to a Draw drag), so a locator span over
  two repeats of a section, or a one-bar clip in a short section, never crosses into the next one. A start with
  no placement is unchanged, and AI clips are not capped. An existing clip follows the same rule through
  `TimelineDoc::capClipToPlacement`: a plain move (the preview already draws the trimmed length), a
  keyboard nudge, a plain paste and a Duplicate / Repeat trim the clip's END to the end of the placement its start
  lands in (the start stays), in the same undo step. The keyboard, paste and duplicate paths then show one toast:
  "This clip now ends at its section's end. Hold Option to make the section longer instead." A move drag instead
  shows "Hold Option to grow the section" beside the pointer while its preview is trimmed, and no toast. A linked clip's trim is shared with its link group
  (length is shared content); "Duplicate linked" is not capped.
  **Option grows the section instead** (an Option copy-drag, and Paste and Grow Section, Option+Cmd+V, the
  rebindable `pasteGrowSection` action): `TimelineDoc::growSectionsToFit` makes the section the copy lands in longer by
  the overshoot, to a length of whole bars, and every repeat of that section grows by the same amount (each placement
  opens that time at its end, so the music and sections after it move later and the new bars are empty). The copy keeps
  its whole length (the ghost already draws it uncut), the toast says "Section made longer to fit the clip.", and the
  growth and the copies are one undo step. Option is read live, not at the press: pressing or releasing it mid-drag (the
  pointer need not move: `TimelineClipLaneArea::modifierKeysChanged`, and every display frame of the drag reads the
  held keys too, through `EdgeScrollTimer::onDragFrame`) switches the drag between copy and move, so between
  growing the section and trimming the clip. The ghosts fade in or out (`FadeAmount`, `copyGhostFade_`; Reduce Motion
  fades in 80 ms, Animations Off lands at once), the originals ease between their places and the drag's, and the cursor
  follows. The release commits the mode that is live then; Esc drops either. A move with Option is a copy by design (Option is the copy key), so a
  plain move never grows a section.

The preference is read **at use time** through the duplicated-string-key idiom (the same one
`timelineLoopSelectionArms` uses), from a non-owning `juce::ApplicationProperties*` the panel
forwards in `setApplicationProperties`. Nothing is cached and nothing is pushed live: flipping the
toggle in `Settings → Preferences → "Timeline: double-click inside the locators spans them"` takes
effect on the very next double-click. A null properties pointer, or no user-settings file, means
"take the default", which is ON.

An **Audio** row asks for a file through `audioFileChooser_` — a `std::function` seam defaulting to
a real async `juce::FileChooser` filtered by
`juce::AudioFormatManager::getWildcardForAllFormats()`, which a test replaces with a lambda that
answers synchronously (`juce::FileChooser`, like `showMenuAsync`, never runs in a test process) —
and reports the choice through `onAudioFileDropped`, exactly as a file drop does. An **Automation**
row, and a double-click below the last row, do nothing.

**OS file drag-and-drop.** `TimelineClipLaneArea` is a `juce::FileDragAndDropTarget`
(`TimelineClipLaneFileDrop.cpp`). `isInterestedInFileDrag` is EXTENSION-based — no dragged file is ever opened — and
true when at least one file is readable audio or a `.mid` / `.midi`. The first such file decides which rows take the
drop: `fileDragMove` highlights the **audio** row under the cursor for audio, the **MIDI** row for a MIDI file, with
an accent wash, repainting only the rows involved and only when the row changes (`fileDragExit` / `filesDropped` clear
it); no other row highlights or accepts it, and a frozen one says why. `filesDropped` takes that ONE file — a
multi-file drop does not fan out.

**Under the last track.** When `onAudioFileDroppedBelowTracks` is set, the empty space under the last row (the whole area when there are no tracks) takes a file too: a strip (outlined, rounded) reading "New audio track", or "New MIDI track" for a `.mid` ([Import MIDI](#importing-a-midi-file)), lights up under the pointer and `MainComponentAudioImport::addAudioTrackWithClip(mc, beat, file)` makes the track, its mixer channel and the clip in ONE undo step (the file is imported first; a failed import changes nothing). A Sound dragged out of the Sounds view takes the same rows and the same strip ([sound-browser](../layout/sound-browser.md#dragging-a-sound)), through `SoundDropAdapter`. The strip needs room under the rows; a lane filled to the bottom has none.

**Who imports.** Neither gesture imports anything here: `onAudioFileDropped(TrackId, snappedBeat,
File)` hands the decision outwards and `MainComponent::importAudioFileToClip` does the work, for
the same reason **Relink audio…** does — the lane area owns no `AssetManager` and no bundle root.
That method reuses `relinkClipAsset`'s policy verbatim: a saved project imports into the bundle's
`Audio/` (`AssetManager::importAudioFile`), and an unsaved one into the app-data `Recordings/`
convention `chooseTakeFiles()` writes takes into, so `saveToFile`'s `adoptRecordingsAssets` sweep
moves it into the bundle on the first save. The clip's length is the file's own duration in beats
(`MainComponentAudioImport::audioFileLengthInBeats`, at the transport's current bpm), `sourceStartSeconds` is 0, and the clip
plus its asset binding are batched into ONE `recordTimelineChange`. A failed import — unreadable or
non-audio — reports through the status bar and mutates the document not at all. Headless seam:
`MainComponent::importAudioFileToClipForTest`.

**Empty-row hint.** A row with no clips paints one dim line, centred, straight from doc state — no
timer, no animation, `Theme::Colors::textMuted`: **"Double-click to add a clip — or arm (R) and
record"** on a Midi row, **"Drop an audio file — or arm (R) and record"** on an Audio row, and
nothing on an Automation row, whose content is breakpoints authored in its lane rows. The
line is dropped rather than truncated when the row is shorter than 24 px or narrower than the text
plus its padding.

## Panel-scoped Delete

The lane area grabs keyboard focus on `mouseDown` (same as `GraphEditor::mouseDown`), so pressing
Delete right after a click lands on `TimelineClipLaneArea::keyPressed` rather than whichever panel
had focus before. This is the *local* half of Delete-key arbitration; [focus](focus.md) formalises
the cross-panel rule that decides which of the graph editor, clip lanes or piano roll a given
keypress belongs to in the first place.

## Loop the selection

**P = loop the selection** (Cubase's locators-to-selection) rides on that same local half: an
unmodified `P` handled in `TimelineClipLaneArea::keyPressed`, **not** a `ShortcutManager` command,
for exactly the reason Delete and Escape are not (see [`shortcuts.md`](../control/shortcuts.md) and
[focus](focus.md#delete-stays-panel-local)) — a bare letter in the app-wide table would fire from
any panel that does not consume it first.

The lane area owns no transport: `getSelectedClipSpan()` computes `[min startBeat, max endBeat]`
across the selection (any row, ignoring anything unselected) and hands it outwards through
`std::function<void(double startBeat, double endBeat)> onLoopRangeRequested`, which `MainComponent`
wires to `transport.setLoop(start, end, /*enabled=*/true)` — the same "the lane decides what, the
owner does it" division as `onAudioFileDropped` / `onRelinkAudioRequested`. Nothing selected, or no
owner listening, returns `false` so the key keeps its meaning elsewhere.

With the piano roll open, P loops the selected notes instead ([piano-roll](piano-roll.md#arrow-key-editing)); the roll forwards its span into this same callback.
With the audio clip editor open, P loops the part selected in it, else all it shows ([above](#the-audio-clip-editor)).

## Importing a MIDI file

A `.mid` comes in by a drop on a MIDI row (at the snap line at or before the pointer), a drop on the strip under the
last track, or **File > Import MIDI...** (command `importMidi`, unbound by default, also in the command bar; at the
snapped playhead onto the selected MIDI track, or onto new tracks when none is selected). `MainComponentMidiImport`
(`MainComponentImportMidi.cpp`) does the work, `MidiClipFile::importFromFile` reads the file.

- **Parts.** The file's Nth part lands on the Nth MIDI track from the target downwards (audio, automation and folded-away
  rows are passed over), so an export dropped on its first track goes back where it came from. A part past the last
  MIDI track gets a new one (the same kind Add Track > MIDI makes, so it has no instrument of its own). With no target,
  all of them get new tracks. A named part with no notes keeps its place and adds no clip. A drag lights every row that
  would take a part, and the under-tracks strip when one would make a new track. If any landing track is frozen or
  full, nothing is imported. A clip landing where a clip already is overlaps it, as a paste does.
  Clips and new tracks take the file's track names, else the file name. A type 0 file is one clip, its notes keeping
  their channels.
- **Timing.** The file's beat 0 is the clip's start, so leading rests are kept and an export of the arrangement dropped
  at bar 1 puts every note where it was. The file's tempo and time signature are ignored: the song keeps its own
  tempo and meter, changes included, and the notes stay on their beats. A clip
  is as long as the file's track (its end of track), so a loop that ends in silence keeps its length.
- **Controllers** 0..119 come in as held steps in the clip's controller lanes. Pitch bend is not read.
- **One undo step** takes away the clips and any new tracks. A clip landing on an existing track grows in as a returning
  clip does (`showArrivedClips`; a pasted clip and a file dropped on an audio row use the same path).
- **A file is untrusted.** Refused with a status-bar message and no change: not a readable SMF, SMPTE time, over 4 MB,
  over 64 tracks with notes, over 16384 notes or controller points in one track, over 65536 notes in all, notes
  ending past beat 100000, or no notes.

## Exporting the arrangement

**File > Export MIDI...** (`MainComponent::promptExportMidi`, `MidiClipFile::exportArrangement`) writes the whole arrangement as a Standard MIDI File, type 1, 960 ticks per quarter note.

- **Track layout.** Track 0 is a conductor track named "Tempo" holding one tempo event and one time-signature event at tick 0; after it comes one named track per MIDI timeline track, in document order. Audio and automation tracks are skipped. Every note lands at its absolute position (clip start + note start), with its own channel, pitch and velocity.
- **Tempo and signature changes.** The conductor track carries bar 1's tempo and time signature and then one event pair per change; a range export starts from the values in force at the range.
- **Muted content is skipped.** Muted notes, clips and tracks contribute no notes, exactly as they contribute nothing to playback. A muted track still gets its (empty, named) track so the track count matches the timeline.
- **Range = trim.** When the transport has a loop range (end after start, whether or not looping is armed) the menu item first asks "Whole arrangement" or "Loop range". A loop-range export drops notes wholly outside the range, cuts a note crossing either edge at that edge, and shifts everything so the range start is tick 0. A range with end <= start is rejected.
- **Empty is valid.** No tracks, no clips or no notes still writes a readable file (the conductor track plus one empty track per MIDI track).

The default destination is `Exports/<patch name>.mid` in an open project bundle, the same folder Export Audio uses. Unlike the audio exports it needs no render, so it is never greyed out while a bounce runs. `MidiClipFile::exportClip` (the per-clip export) is unchanged and still writes no tempo event.

## Tests

`Tests/UI/Timeline/TimelineClipLane/` — `ClipSelectionModel` and `clipHitTestMarquee` unit coverage
(`TimelineClipLaneSelectionTests.cpp`), pure-geometry tests for `computeClipRect`
(`TimelineClipLaneAreaTests.cpp`), mouse interaction driven by hand-built `juce::MouseEvent`s
against a bare `TimelineDoc` + `AppUndoManager` + `TimelineClipLaneArea`, no `MainComponent` needed
(`TimelineClipLaneMouseTests.cpp`), edge sizing in every mode on both edges, Option, the readout, linked copies
and the painted last-drag-frame-equals-release check (`TimelineClipLaneSizingTests.cpp`, through the fixture's
`dragEdgeExpectingPreviewEqualsCommit` guard; `DragSurfaces.EveryMouseDragOverrideIsRegistered` fails for a drag class that names no such guard, see [undo-glide.md](../layout/undo-glide.md#registration)), painting (`TimelineClipLanePaintingTests.cpp`), the tool
layer (`TimelineClipLaneEditToolsTests.cpp`) and the Range tool — the model, the drag and its
Shift-extension, the repaint gate and every verb (`TimelineClipLaneRangeTests.cpp`). The doc-level
range edits are `Tests/Timeline/TimelineDoc/TimelineDocRangesTests.cpp`, and the range clipboard is
`TimelineRangeClipboardTest` in `Tests/UI/Timeline/TimelinePanel/TimelinePanelToolStripTests.cpp`.

The authoring gestures are split across three places, each covering the half it owns: the lane
area's (`TimelineClipLaneAuthoringTests.cpp` — snapping, one-bar length, one undo step, the
injected chooser, drag interest and the row highlight, the hint text and its paint), the panel's
(`Tests/UI/Timeline/TimelinePanel/TimelinePanelAuthoringGestureTests.cpp` — a new clip really opens
the piano roll), and the import's (`Tests/Project/AssetManagerTests.cpp` — saved-bundle vs
`Recordings/` destination, length from the file, failure mutating nothing).

`Tests/Timeline/TimelineClipEditing/` covers the document-level edit layer the tools sit on: each
tool's click-acts-immediately behaviour and its empty-space no-op, `findGlueTarget`'s gap-bridging,
Alt-copy vs plain move, the cross-track kind check (legal drop, illegal drop clamping the whole
group back to 0), the split and draw preview seams' repaint-only-on-change discipline via a
counting subclass overriding `requestToolPreviewRepaint`, the inline rename's commit/cancel/
focus-loss paths, and the clip clipboard's audio-field round trip
([focus](focus.md#clipboard-verbs-route-by-surface)).
