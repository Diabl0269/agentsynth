# Render to audio track

To keep a heavy track editable and cheap instead of replacing it with a new track, see [freeze](freeze.md).

Turns what a MIDI or Audio track plays over a stretch of time into a real audio clip on a new Audio track right under it, the
way Bounce to New Track, Bounce in Place and Render in Place do in other DAWs. There is no options dialog.

## Four ways in, one code path

- The Range tool's right-click menu over a selection: **Render to audio track** (every covered track).
- A clip's right-click menu: **Render to audio track**. With several clips selected, each selected clip's track is rendered over
  the union of the selected clips on that track.
- The rebindable shortcut **Render Range or Selected Clips to Audio Track** (`timelineRenderToAudioTrack`, default Shift+Cmd+R;
  Ctrl+Alt+Shift+R off the Mac, where Ctrl+Shift+R is Repeat) acts on the live range, else on the selected clips, when the clip lanes have focus. Both menu items
  name it as their shortcut. The menu items are reached the way every context menu is (right-click, Shift+F10, Return on the focused row).
- [Dragging MIDI clips onto an Audio track](#dragging-onto-an-audio-track) renders them onto that track.

`TimelineClipLaneArea` works out the spans (`RenderSpan`: track plus beats) and hands them to `MainComponentRenderToAudio::request`;
the lane area never sees the graph. It asks the host which tracks qualify (`renderableTracks`).

## Dragging onto an Audio track

A clip drag of MIDI clips whose pointer is over an unfrozen Audio row renders instead of moving (`ClipRenderDrop.h`,
in the clip lanes). The dragged clips stay where they are and a ghost on the audio row, labelled "Render to audio" and in that row's track colour,
covers exactly the clip the release adds: the union of the dragged clips' span, moved by the drag's snapped travel
(never before beat 0). The release hands the host one `RenderSpan` with `dropTrack` and `dropStartBeat`; the render
lands on that track (no new track), and the source is split and muted exactly as [the edit](#the-edit) says, in the
same one undo step. Back over a MIDI row the drag is an ordinary move again; Escape abandons it.

The ghost holds its place from the release until the render has landed, failed or been cancelled, then fades, so
nothing blinks out between letting go and the clip appearing. The host keeps `RenderSpan::hold` alive for exactly that
long.

Clips of more than one track, or a track with no mixer channel, cannot render there: the text beside the pointer says
which, and the release does nothing. A drag that includes an audio clip is an ordinary move. If the target track is
deleted or frozen while the render runs, nothing changes.

The keyboard way to the same audio is Shift+Cmd+R or the clip menu, which put it on a new track under the source.

## Which tracks

Every MIDI or Audio track in the spans whose sound reaches a mixer channel (`synth::resolveTrackChannelLink`). A track with no
channel is skipped; when none qualify the menu item is greyed with "Render to audio track (no mixer channel)" and the shortcut
reports "Nothing to render: no track in the selection has a mixer channel". A render is refused with a status-bar message while
recording or while an export or another render runs.

## What is rendered

The source channel's sound over the span exactly as heard from that channel: the instrument, its inserts, fader and pan. It does
not depend on the channel's mute or on a solo elsewhere: the render arms the strip's live tap (after mute, before the solo gate)
and temporarily un-mutes a muted source, restoring the mute afterwards ([stem export render options](../mixer/stem-export.md#render-options)).

The file is a 24-bit stereo WAV at the engine's current sample rate with a 2 second tail kept in the FILE: the clip ends at the
span, and dragging its right edge reveals the tail (clip resize has no cap at the file's length). All sources render in one pass over
the union of the spans; each clip starts at its own offset in that file (`sourceStartSeconds`).

**Pre-roll.** The render does not start from a freshly switched-on graph. Before the first written block it plays up to 8 seconds
unwritten, so a gliding oscillator's first note glides in from the note before it, and LFO phases and delay and reverb tails are
where playback has them (`synth::planRenderPreRoll`, [stem export options](../mixer/stem-export.md#render-options)):

- A range that is the transport's loop (it starts on the loop start and ends inside the loop) pre-rolls the end of the loop and
  wraps into the range with the transport's own loop wrap, so the render sounds like the second pass of the loop.
- Any other range after beat 0 pre-rolls the music before it (at most 8 seconds, never before beat 0).
- The pre-roll is a whole number of blocks; under one block there is none. A pre-roll that has to start at the first block of the
  song begins inside it, so a note that starts in the song's first 11 ms is not in the pre-roll.

**Clip edges.** Where the rendered file is not silent at the clip's start or end (the peak within 1 ms of the edge is above
-60 dBFS), that edge gets a 4 ms fade (`RenderEdgeDeclick`), the length other DAWs use for "create fades on clip edges", stored as
the clip's ordinary fade in or out; a silent edge gets none. Without it the cut of a held note is a one-sample step, heard at every loop wrap.

The clip length in beats is the span at the project tempo. A tempo change inside the span is rendered as heard, but the clip then
plays the audio as-is: it does not follow later tempo changes (no warping).

## Where the files go

Like takes (`MainComponent::chooseTakeFiles`, stem `render`): a saved project gets `<bundle>/Audio/render-N.wav` and
`<bundle>/Peaks/render-N.agpk`; an unsaved one gets `Recordings/render-N.wav` and `.agpk` in app data with the `Recordings/` ref
prefix, which the first save adopts. The peaks file is written with `PeaksFile::writeForAudioFile`, the same accumulator a take uses, so the
waveform draws at once.

## The edit

ONE undo step (`recordGraphTimelineAndMacroChange`, queued with `callAsync` when the render completes because it rebuilds the clip
lanes):

- for each source track, a new Audio track directly below it, built like **Add Track > Audio Track** (a macro-boxed channel), named
  "<source> audio" in the source's colour with input No input, holding one clip at exactly the span, named after the source;
- the source's clips are split at the span's edges (`TimelineDoc::splitClipsAtRangeEdges`, the same as **Split at edges**) and
  every clip now inside the span is muted.

Undo removes the new tracks and their channels and un-splits and un-mutes the source; redo restores them. The status bar says
"Rendered 2 tracks to audio".

## While it runs

The render is chunked on the message thread (`StemRunner`), so the UI never freezes. A small modal window (`RenderProgressDialog`,
"Rendering to audio") shows a progress bar and a **Cancel** button (named "Cancel render", the initially focused control; Escape does
the same). `isBounceInProgress_` is set exactly as for an export, so autosave, recording and graph edits wait. Cancel or a failure
deletes every temporary and rendered file, adds no track and restores the engine, transport and mutes; the status bar says
"Render cancelled" or why it failed.
