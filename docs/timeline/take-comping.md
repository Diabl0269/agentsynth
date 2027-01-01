# Take lanes and comping

An audio track can hold **take lanes**: rows of audio clips under the track that are kept but not heard, to pick the best parts from. A loop recording puts each pass on a lane of its own; clips and files can be dropped there too. Lane clips edit like the track's own. Model: `Source/Timeline/TakeComp.h` and `TimelineDoc`'s take-lane mutators; lane headers: `Source/UI/Timeline/TakeLanes/`; the clips on lanes: `TimelineClipLaneArea`, the same code as the track rows.

## The model

`Track::takeLanes` is a list of `TakeLane { id, name, clips }` (at most `Track::kMaxTakeLanes`, 64). A lane's clips are ordinary `Clip`s that live outside `Track::clips`, so nothing plays them. `ClipRow { track, lane }` names a row of clips: a track's own (no lane) or one lane. Every clip mutator finds a clip on either kind of row, so move, split, trim, mute, gain and fades need no lane version. `ClipRow::newLaneOf(track)` is the empty lane always shown last; `TimelineDoc::settleRow` turns it into a real lane inside the edit that first needs one, so the lane and the clip are one undo step.

**The comp is the track's own clips.** There is no list of segments: picking a take over a stretch (`compTakeLane`) cuts what the track plays there and puts in a copy of the lane's sound, and the later of two neighbours starts up to `kCompCrossfadeBeats` (1/64 beat) before the cut so the clip crossfade (`synth::crossfadedFades`, see [clips](clips.md)) joins them without a click. The crossfade ends at the cut, never past it: cuts sit on beats, where notes start, so a crossfade that ran on would let the first milliseconds of the earlier take's next note through (heard as a tick) and dull the first note of the later one. Where the later clip has no sound before the cut they meet there, and the automatic edge ramps ([clip fades](clip-fades.md)) cover it. Playback and the engine know nothing about takes.

**Lit is read back, never stored.** `litSpansOf` asks which stretches of a lane clip the track plays now: same file, same place in the file, same place in the song. So a comp clip that is moved, trimmed or deleted takes its lit stretch with it, and a soloed lane is the only lit one. When several lanes hold the same audio at the same place, one is lit: the lane the clip was picked from (`Clip::pickedLane`), else the first. `pickedLane` is set by a pick, or by moving, copying or pasting a clip from a lane to a track; it goes along with move, split, duplicate, paste and a duplicated track, and only ever breaks this tie, so a wrong or deleted one cannot light a lane that does not hold the sound. Picking the other of two identical lanes is an edit, one undo step, though nothing sounds different. A muted lane clip is never the lit one. A tempo change moves the sound under a stretch that was picked from inside a take (audio that does not follow the tempo), so that stretch is no longer lit: the lane really would play something else there.

Takes that do not play still count as assets: `forEachStoredVariationClip` and `remapStoredAssetRefs` visit them, so unused-asset cleanup, adopting recordings and bundling keep them.

## Saved and loaded

`"takeLanes"`, `"soloLane"` and `"takeLaneHeightScale"` are written only when set, so a project without lanes is byte-identical. `"pickedLane"` on a clip likewise; one that names no lane is kept and ignored. A malformed lane or an escaping `assetRef` fails the load. A comp saved when the crossfade straddled the cut (two takes overlapping by exactly 1/64 beat, neither with a `pickedLane`) has the earlier clip trimmed back to the cut on load. A project saved with the older `"takeSets"` opens with take *n* of each set on lane *n*; its comp was already plain clips, so it sounds the same.

## Recording

When an audio take is committed and the transport was looping at record-on, the capture (one continuous file) is cut into one pass per trip round the loop (`splitIntoPasses`): the first runs from where recording started to the loop end, later ones are whole loops, and the last runs as long as it lasted (under 1/32 beat it is dropped). The cuts are measured in time through the tempo map frozen at record-on, so tempo changes keep every pass whole. A recording longer than 64 passes keeps its newest 64; the file keeps all of it. The loop is frozen at record-on too (`AudioTake::captureLooping` and its two beats), so changing the loop mid-take does not move the cuts. Turning the loop off lets the pass that was playing run on to the end of the recording (`TakeResult::loopToggleFrames`).

- **One pass, no lane picked**: a plain clip on the track.
- **Several passes, no lane picked**: each pass on the first free lane from the top, and the latest plays.
- **A lane picked** (click its header, or reach it with the keys; `TimelinePanelComponent::recordLaneFor`): the first pass goes on that lane and later ones on the lanes below. A lane with sound at those bars is skipped, and a new lane is added when none is free: recording never wipes a take. The newest pass also plays on the track, so what was recorded is heard. Picking the track row puts recording back on the track.

## The lanes

Every audio track has a **Takes button** in its header, in the bottom row left of Freeze (`TrackTakesButton`: stacked lines and the number of lanes, 0 with none). Pressing it, or Ctrl+L (Ctrl+Alt+L off the Mac, where Ctrl+L is Auto Arrange), folds the lanes out directly under the track row, above its automation lanes. An empty lane is always last ("Empty lane: drop a file or clip here, or record"). The fold is 200 ms with the shared `TrackFolderFold` motion (cropped, honours Reduce Motion). Fold state is not saved.

Under `kMinHeightForCount` (14 px) the button drops the number and its tooltip says it. The header never widens: the button takes its slot from the binding chip.

| Lane header | Mouse | Key, with the header focused |
|---|---|---|
| Insert an empty lane | right-click | Shift+Option+T (`timelineInsertTakeLane`) |
| Rename | double-click the name | Option+R or F2 |
| Reorder | drag the header | Option+Up / Option+Down |
| Height, all lanes of the track | drag a bottom edge | Option+= / Option+- |
| Delete, duplicate | right-click | Backspace, Cmd+D |
| Solo | S | T (`timelineSoloTake`) |
| Keep composite: forget the lanes, keep what plays | right-click | Cmd+Option+Shift+K |
| Move between lanes | click | Cmd+Option+Up / Down, or Up / Down |

**Solo** plays that lane's clips alone, at their own volume and fades, in place of the track's clips that came from any lane or lie under it (`clipsAsPlayed`, read by the snapshot, so the engine, an export and a bounce agree). The document's clips are not touched; the ones on the track row read "Take 2 (solo)". One lane per track, saved, one undo step a press.

## Clips on lanes

Select, Shift- and Cmd-select, marquee, drag, Option-drag, resize, fades, volume, Split, Glue, Erase, Mute, copy, paste, duplicate and delete do on a lane what they do on a track, with the same keys. Clips move freely between lanes, tracks and the empty lane; Option+Up / Down moves the selection one row, and Cmd+A with a lane focused selects that lane's clips. Audio files drop on any lane. `TimelineClipLaneRowParityTests` runs each gesture on a track row and a lane row and fails where they end up different.

What a lane does differently:

- **Range tool (2)**: dragging across a lane selects the stretch and, on release, makes it the playing take there; every other lane gives way. One undo step, and the stretch stays selected for copy and delete. On a track row Range only selects. By keys, with a lane focused: Left / Right pick a bar, Shift+Left / Right stretch it, Return plays it, Esc clears it. Cmd+Option+Return plays the selected stretch, clip or bar with any tool.
- **Draw** makes MIDI clips, so on an audio track or a lane it says so instead of drawing.
- Split at playhead with nothing selected cuts what the track plays, not its lanes; selected lane clips are cut.
- Render to audio, Make a sound and Zoom to song leave lanes out, because lanes are not heard.
- MIDI clips and automation lanes refuse a take, and a take lane refuses MIDI.

Colours: filled is playing, pale is unused, an outline is the selection, the tinted box is the range, the ring is the keyboard focus. A stretch that starts or stops playing fades over 160 ms (`LitSpanGlide`), as do the lane's name and colour bar; Reduce Motion lands at once.

## Make a sound

"Make a sound" is in an audio track header's right-click (menu key) menu and an audio clip's menu, and on Cmd+Alt+M (Ctrl+Alt+O on Windows and Linux; rebindable, "Make a Sound", `timelineMakeSound`) for the focused track. It works on any audio track with a clip that plays, takes or not; the header item is greyed when there is none. All three open the same panel, which grows out of the header or the clip and returns to it (shared popover motion, Esc). What gets flattened: the header and the key take all the audio the track plays; a clip's menu takes that clip, or every clip that came from the take lanes when it is one of them. The panel's first line says which. While it prepares, playback stops and the Play button, playhead and position readouts stay as they were (`TransportService::holdDisplaySnapshot`). While it opens, the track's composite (comp clips with crossfades, gains and fades, through the track's own strip, no tail) or the clip's span is rendered to ONE file, `Audio/sound-N.wav` in the project (the app's Recordings folder for an unsaved project): `MainComponentRenderToAudio::flatten`, the same offline render as Freeze and Render to audio track, changing nothing in the project. A track with a mixer channel is tapped where its strip receives it (so its Gate, EQ and Compressor are in the file); an audio track with NO channel (its "Track Audio" node cabled straight to Audio Output, as in a comp project built by hand) is taken from that node's own output (`TimelineAudioSourceModule::setOutputTapBuffer` through `StemSessionOptions::onlySources`): the same clips, crossfades, gains and fades the timeline plays, with nothing downstream, so Make a sound never refuses an audio track with audio. A null test against the comp's own bounce proves the file is the comp.

The panel's tiles are **Play as grains**, **Looped instrument**, **Cut into slices** and **New audio clip**, each with **Listen** (through the sound preview: an instrument plays C3, E3 and G3 through a Sampler of that kind, Cut into slices plays the slices in order with a short gap between, New audio clip plays the file as it is) and **Create**. Left / Right move between tiles, Space listens, Enter creates, Tab cycles, Esc stops the preview and closes. After **Create** the keys go back to where the panel was asked from (the source track's header, or the clip lanes). **Create** on an instrument tile adds a track below the source with a Sampler built the standard way (Granular mode for grains, scanned to 100%; Instrument mode with the whole file looped on every key, root C3, for the looped instrument), as ONE undo step. **New audio clip** adds an audio track below the source, with its own mixer channel, holding the file as one clip at the beat the flattened span started on (the same track builder as Render to audio track), as ONE undo step; the source is left playing, so mute it to hear only the copy. The file is what reaches the source's strip, so the source's fader, pan and sends are not in it. The file is deleted when the panel closes without Create; after Create the Sampler or the clip holds it, and save and reload in the same project bundle keep it. A Sampler stores the file's full path, so a project saved elsewhere with Save As still points at the first bundle's file until it is collected (Collect & Archive).

**Cut into slices** adds a Sampler track in Instrument mode with one slice per key from C1 (MIDI 36, at most 92) and a clip on that track that replays them where they were cut from (velocity 127), as ONE undo step. It cuts at the seams between the comp's clips when it has several, else at the hits it finds, else on every beat (`synth::makeasound::planSlices`); it also cuts where sound comes back after a silence of 0.45 s or more (the Sampler ends a voice that stays silent for 0.5 s) and leaves silent pieces out. Each slice is its own file, `Audio/slice-N.wav`, running 64 frames into the next: the Sampler's end fade and the next note's attack (64 samples) add up to the original, and each region gives back the Sampler's 9 dB voice headroom. So the clip nulls against the flattened sound except for the first 1.3 ms, at the sample rate the file was made at; peaks above the Sampler's soft-limit knee are rounded, and at sample rates above 64 kHz the Sampler's 1 ms minimum attack leaves a small dip at each cut.

## Limits

Lanes belong to the track. Duplicating a track copies them; a section copies only what plays, a section that moves carries its lane clips along (a take that runs past its edges is cut there first), and inserting or deleting time shifts lanes with the song.

## Punch

A punch recording replaces what the track plays in the range and leaves the lanes alone, so the earlier takes can be picked again; see [punch](punch.md).
