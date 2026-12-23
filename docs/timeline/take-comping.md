# Take comping

Loop-recording on an audio track keeps every pass as a **take** and lets you build a **composite** from the best parts. Model: `Source/Timeline/TakeComp.h`; lanes: `Source/UI/Timeline/TakeLanes/`.

## What is kept

When an audio take is committed and the transport was looping at record-on, the capture (one continuous file) is cut into one pass per trip round the loop (`splitIntoPasses`): the first pass runs from where recording started to the loop end, later ones are whole loops, and the last runs as long as it lasted (under 1/32 beat it is dropped). One pass commits a plain clip as before. Two or more commit a **take set** on the track (`Track::takeSets`, at most 64 takes a set) and the latest pass plays everywhere to begin with.

The loop is frozen at record-on (`AudioTake::captureLooping`, `captureLoopStartBeat`, `captureLoopEndBeat`), like the capture rate and tempo, so changing the loop mid-take does not move the cuts.

## The composite is ordinary clips

A set holds its takes and a list of comp segments (a beat range and the take that plays it). `paintComp` is the one edit: it overwrites a range and merges same-take neighbours. The segments are **materialised as plain audio clips** on the track, and neighbouring stretches of different takes overlap by `kCompCrossfadeBeats` (1/64 beat), so the clip crossfade (`synth::crossfadedFades`, see [clips](clips.md)) joins them without a click. Playback, the snapshot and the engine know nothing about takes.

A comp clip is recognised, never listed: a clip whose `assetRef` is one of the set's takes and whose start lies in the set's span (`isCompClipOf`). So it survives split, duplicate and section stamping, and a stale id list cannot exist.

Takes that are not in the composite still count as assets: `forEachStoredVariationClip` / `remapStoredAssetRefs` visit their refs, so unused-asset cleanup, adopting recordings and bundling keep them.

## Saved and loaded

`"takeSets"` is written only when a track has some, so a project without takes is byte-identical. A malformed set, an escaping `assetRef` or a comp outside its take fails the load (`detail::readTakeSets`). Undo snapshots serialise the doc, so a swipe is one undo step.

## The lanes

An audio track with takes gets a **Takes button** in its header, in the bottom row left of Freeze, beside the binding chip (`TrackTakesButton`: stacked lines and the take count). It appears only on a track that has takes. Pressing it, or Ctrl+L (Ctrl+Alt+L off the Mac, where Cmd is Ctrl and Ctrl+L is Auto Arrange), folds out one 30 px lane per take directly under the track row; there is no summary row, and nothing is reserved while the lanes are closed. The fold is 200 ms with the shared `TrackFolderFold` motion (cropped not squashed, honours Reduce Motion), and the button's accent fill fades in and out with it. Fold state is not saved. Automation lanes sit below the takes block.

The icon and the count are centred on one horizontal line (`TrackTakesButton::layoutFor` is the one place that decides it). The header never widens: the button takes its slot from the binding chip. Under `kMinHeightForCount` (14 px, the smallest track heights) the number is dropped and the icon stands alone; the tooltip then says the count. Tab reaches the button (accent focus ring), Space and Enter press it, Up from the first lane returns to it. Its screen-reader name is "Show takes of Vocal, 3 takes" or "Hide takes of ...", its tooltip "Show takes (Ctrl+L)" / "Hide takes (Ctrl+L)" with the live binding.

- **Swipe**: drag across a lane; the range snaps to the grid, is clamped to the take, and on release plays that take (`swipeTakeComp`, one `performTrackEdit`). Played stretches are outlined, the rest dimmed.
- **Keys** (rebindable): in a lane, Left/Right slide a bar range (it starts at the bar under the playhead), Shift+Left/Right stretch it, Enter swipes, Esc cancels, Up/Down move between lanes. Actions: Show or Hide Take Lanes (Ctrl+L), Select Take Lane Above/Below (Cmd+Alt+Up/Down), Swipe Bar into Composite (Cmd+Alt+Return: the bar under the playhead from the active lane), Keep Composite (Cmd+Alt+Shift+K).
- **Solo** (`toggleSoloTake`): each lane has an **S** at the right of its name, in the track header's solo look (the theme's solo yellow, easing in and out like the header's S). Pressing it plays only that take over its own span in place of the composite; pressing it again, or the S of another lane, goes back to the composite or to that take (one take soloed per set). The comp and its clips are not touched: `clipsAsPlayed` (used by the snapshot, so the engine, an export and a bounce) swaps the set's comp clips for one clip of the soloed take with the comp's gain and fades, and everything else on the track plays as usual. The composite clips on the track row read "Take 2 (solo)" while it lasts. `TakeSet::soloTake` is saved (`"soloTake"`, written only when set, so older files stay byte-identical) and, like the track's own S, every press is one undo step. Keys: the S is a Tab stop (Space and Enter press it), and plain T (rebindable, "Solo Focused Take", `timelineSoloTake`) solos the lane that holds the focus. Tooltip "Solo this take (T)", screen-reader name "Solo Take 2 of Vocal" with its on/off state.
- **Keep composite** (`keepTakeComposite`) forgets the takes and leaves the clips as they are.

Each lane has an accessible name ("Take 2 of Vocal, plays 3.0 of 8.0 beats"), a tooltip and a focus ring.

## Make a sound

"Make a sound" is in an audio track header's right-click (menu key) menu and an audio clip's menu, and on Cmd+Alt+M (rebindable, "Make a Sound", `timelineMakeSound`) for the focused track. It works on any audio track with a clip that plays, takes or not; the header item is greyed when there is none. All three open the same panel, which grows out of the header or the clip and returns to it (shared popover motion, Esc). What gets flattened: the header and the key take the track's comp when it has one, else all of its audio; a clip's menu takes that clip, or the whole comp when the clip belongs to one. The panel's first line says which. While it opens, the track's composite (comp clips with crossfades, gains and fades, through the track's own strip, no tail) or the clip's span is rendered to ONE file, `Audio/sound-N.wav` in the project (the app's Recordings folder for an unsaved project): `MainComponentRenderToAudio::flatten`, the same offline render as Freeze and Render to audio track, changing nothing in the project. A track with a mixer channel is tapped where its strip receives it (so its Gate, EQ and Compressor are in the file); an audio track with NO channel (its "Track Audio" node cabled straight to Audio Output, as in a comp project built by hand) is taken from that node's own output (`TimelineAudioSourceModule::setOutputTapBuffer` through `StemSessionOptions::onlySources`): the same clips, crossfades, gains and fades the timeline plays, with nothing downstream, so Make a sound never refuses an audio track with audio. A null test against the comp's own bounce proves the file is the comp.

The panel has two tiles, **Play as grains** and **Looped instrument**, each with **Listen** (plays C3, E3 and G3 through a Sampler of that kind, through the sound preview) and **Create**. Left / Right move between tiles, Space listens, Enter creates, Tab cycles, Esc stops the preview and closes. **Create** adds a track below the source with a Sampler built the standard way (Granular mode for grains, scanned to 100%; Instrument mode with the whole file looped on every key, root C3, for the looped instrument), as ONE undo step. The file is deleted when the panel closes without Create; after Create the Sampler holds it, and save and reload in the same project bundle keep it. A Sampler stores the file's full path, so a project saved elsewhere with Save As still points at the first bundle's file until it is collected (Collect & Archive). Cut into slices and New audio clip are not offered yet.

## Limits

A swipe stays in one lane, and does not auto-scroll at the view edge (use the keys for a range outside the view). Duplicating or pasting a track copies its takes and comp picks with it (one undo step, the audio files stay shared; take-set ids are per track, so the copy keeps them). A section does not carry them: stamping or duplicating a section copies the composite clips as plain clips, because takes belong to the track, not to a section's stored music.
