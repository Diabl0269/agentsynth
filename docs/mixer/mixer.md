# Mixer

What a mixer channel is, how one comes into existence, and the rules every channel obeys. This doc
is the area hub; the topics with a surface of their own live beside it:

- [`docs/mixer/panel.md`](panel.md) — the mixer panel, its columns, placement, detachable windows,
  the EQ thumbnail and keyboard navigation.
- [`docs/mixer/track-presets.md`](track-presets.md) — what a track preset is, how it is saved,
  loaded and defaulted.
- [`docs/mixer/sends-and-buses.md`](sends-and-buses.md) — sends as strip-owned output legs, group
  buses, and the per-leg solo mask.
- [`docs/mixer/stem-export.md`](stem-export.md) — one render pass, one file per strip.
- [`docs/mixer/meters.md`](meters.md) — the peak latch, the dB scale, ballistics and colour zones.
- [`docs/mixer/fader.md`](fader.md) — the fader's taper and drag conventions.

---

## What a channel is

> **The `ChannelStrip` node is the channel; a macro is the box you keep it in.**

The mixer panel enumerates `ChannelStrip` nodes in the live graph, plus a synthetic **Direct** column
and **Master**. Nothing else is a channel.

**Why a node and not the macro around it.** The graph is free-form: any node can wire to any other,
and nothing about a node's position or type says "this is a channel". Tying channel identity to a
single node is what makes the question answerable at all. Three alternatives were weighed and each
breaks somewhere specific:

- **The macro is the channel.** A macro and a channel would then have a two-part identity that can
  disagree. Ungrouping removes a macro's *ports* but never its ordinary members, so ungrouping a
  channel macro would leave the fader, pan and solo controls with no box around them, still alive,
  still processing, just no longer presented as a channel. A box with no strip is just a macro; a
  strip with no box is still a channel.
- **A hidden per-track sub-graph.** This is the container-node option the macro I/O design already
  rejected ([`docs/macros/macros.md`](../macros/macros.md#macro-ports-are-proxy-nodes-on-a-flat-graph)),
  for the same two reasons: it moves member nodes out of uuid-addressable space, orphaning timeline
  bindings and automation lanes that point at them, and it opens a second, nested
  latency-compensation domain on top of the one hosted plugins already strain.
- **Anything wired to Audio Output.** There is no fixed location to put a fader, mute or solo
  control — a signal "wired to the output" is a cable, not a node with state. And once two such
  signals have summed upstream of the output, solo can no longer separate them; there is nothing left
  to silence independently.

**The mapping between timeline tracks and instruments is many-to-many** — several MIDI tracks can
drive one sampler, one track can layer two synths — so "one channel per track" does not hold either.
See [Channels follow audio, not tracks](#channels-follow-audio-not-tracks).

## Node types

Two `ModuleType` entries: **`ChannelStrip`** and **`Master`**. Both are internal-only, with the same
three exclusions as `TimelineMidiSource`, `Rec Tap` and the macro port types: no library row, no
replace-menu entry, never model-authorable (`kNonAuthorableModuleTypes`,
`Source/AI/AIStateMapper/AIStateMapperInternal.h`). **Adding them to the factory without adding them
to that set fails `AIStateMapperTest.AuthorableModuleTypesGolden`** — that failure is intended and is
how the golden test catches this exact addition.

`Master` is spliced in front of Audio Output **when the first channel is created**, following
`ensureMasterRecordTap()`'s existing pattern: singleton by construction, one compound undo step,
every audio connection that fed the output re-routed through it. The ordering becomes:

```
... channel strips ... -> Master -> [Master inserts] -> Rec Tap -> Audio Output
```

The bracketed part is empty until the user adds something to it — see [Master inserts](#master-inserts).

### Safety limiter

Master ends with an always-on brickwall at −1 dBFS (the `safetyLimiter` param, default ON, also for a project saved before it existed), so a hot mix or an AI-made song cannot clip the output. It is the Limiter module's Ceiling stage, runs after the gain and before the meter, and does nothing below the ceiling; bypass and mute skip it. Its toggle is on Master's card. See [`modules.md`](../modules/modules.md#master-module-mix-bus-hidden).

**Placement and protection.** Master, the Rec Tap and Audio Output are the canvas's *output dock*: always the
rightmost cards, x derived and y shared with Audio Output
([`docs/layout/layout.md#output-dock`](../layout/layout.md#output-dock)), so Master takes Audio Output's row the
moment it is spliced in. Audio Output can never be deleted, and Master can't while any channel exists (the card's
Delete item is disabled, with the reason in its label; the AI patch "remove" list honours the same rule).

`Master` exposes a **Direct** input block that receives whatever cables previously went straight to
the output — the same re-routing `ensureMasterRecordTap()` already does for the record tap, one level
upstream of it.

**Master's jacks follow Dual I/O.** With Dual I/O off Master shows one **Mix** jack and one **Direct**
jack (each a stereo pair on the same raw channels); with it on, four: Mix L, Mix R, Direct L, Direct R.
A Master created by a track, a preset or "Make channel" follows the **Split Left/Right jacks** preference
like every other new module; a project saved before this opens with the shape it was saved in (split).

**Layouts.** A strip carries 5 raw channels a side: Left ch0, Right `kRightBase` = 4, ch1 to ch3
reserved, with `gain` (dB), `pan` and `muted` as parameters and its shape plus solo flag in trusted
extra state. It declares `kMaxSends` send slots on top of that — see
[`docs/mixer/sends-and-buses.md`](sends-and-buses.md#channel-layout). `Master` carries Mix L and R on
ch0 and ch1 and Direct L and R on ch2 and ch3, sums Direct in before the fader, and under bypass is a
unity sum that still keeps Direct.

The splice itself is `synth::ensureMasterNode` (Core, `Source/Mixer/MasterSplice.h`) wrapped in one
`recordCombinedChange`; the non-undoing `synth::spliceMasterNode(graph, position)` is the mechanism it
and every larger transaction call directly.

## Channels follow audio, not tracks

| Track kind | Own channel? | What gets created |
| --- | --- | --- |
| Audio track | Yes, automatic | Track Audio, default modules, strip, boxed as one channel when the track is added. |
| Instrument track | Yes, automatic | Track In, the chosen instrument, default modules, strip, in one step. |
| MIDI track into an existing instrument | No | Nothing new is created. Its notes play into that instrument's channel; the strip's UI lists the track under its "tracks" line. |

Audio and instrument tracks each automatically get a channel; a MIDI track routed to an instrument
another track already drives does not get a second one — it feeds the existing channel. **Why:**
insisting on a channel per track would split a shared sampler three ways and triple-count its CPU and
its sound. Cubase draws the same line — MIDI tracks carry no audio channel of their own, instrument
tracks do.

**An instrument track is a `TrackKind::Midi` track, not a new track kind.** A `TrackKind::Instrument`
enum value would mean format, serialisation and kind-badge changes, and an instrument track is exactly
what the "MIDI track into an existing instrument" row above already describes once the user draws the
cable by hand: a Track In feeding exactly one instrument. "Add Track -> Instrument" just draws that
cable and builds the channel automatically instead of making the user do both steps. A future
`TrackKind::Instrument` would have to migrate every track this flow has already created.

### Auto-creating a channel on connect

A track's own mute and solo controls only mean anything once a channel exists for them to drive, so
the common path — add a MIDI track, wire it to a macro or a bare instrument whose audio has never
reached a channel — has to *create* the channel rather than wait for the user to run "Make channel"
separately.

When a connection makes some audio newly reach a `ChannelStrip`-less path to Audio Output, a channel
is **auto-created at the point that audio reaches the output**: one undo step, gated by a Preferences
toggle (`mixerAutoCreateChannelOnConnect`) that defaults to **ON**. Turning the toggle off restores
wire-freely behaviour, with no channel appearing until asked for. An instrument that already has a
channel on its path gets nothing new — connecting a second MIDI track just wires straight in.

**The link rule.** A track and a channel are **linked** exactly when the track is the channel's
**only** source — an audio track, an instrument track, or a MIDI track that alone drives an
instrument. Linked means:

- **Names sync both ways.** Renaming the track renames the channel (strip and macro), and the
  reverse.
- **Colour follows the track.** See [A track and its macro share a colour](#a-track-and-its-macro-share-a-colour);
  that rule is wider than the link and applies to every track whose instrument sits in a channel macro.
- **The track header's M and S drive the strip.** Not note gating — the linked channel's mute and
  solo. A redirect, not a mirror: the track's own `muted`/`soloed` stay false, so there is only one
  copy.

**A channel macro can contain child macros.** Anywhere the mixer asks "which channel is this node in"
(column and send names, a column's colour, Edit on canvas, the track-to-channel link) it resolves to
the nearest macro in the node's owner chain that directly holds a Channel Strip
(`synth::nearestChannelMacro`, `Source/Mixer/ChannelMacroLookup.h`), never the innermost child; a
node in no channel macro falls back to its innermost owner, so a flat set behaves as before. Track
presets and Make Channel treat a child macro's modules as inside the channel.

A channel fed by **more than one** track (Kick, Snare and Hats into one sampler) is **not** linked: it
keeps its own independently chosen name and colour, lists every track that feeds it, and each of
those tracks' M and S controls keep plain note-gating behaviour rather than touching the strip. The
link **breaks** the moment a second track starts feeding a previously linked channel, and **re-forms**
if the channel goes back down to exactly one source track.

**The rule is a pure query, never a cached flag.** `synth::resolveTrackChannelLink`
(`Source/Mixer/TrackChannelLink.h`) walks a track's bound node forward to the first
`ChannelStripModule` it reaches, then walks that strip's feeders back out: exactly one feeder, and it
is this track, **is** the link — so break and re-form need no bookkeeping. The backward walk is the
same `upstreamTrackSources` query stem naming asks
([`docs/mixer/stem-export.md`](stem-export.md#stem-naming)), so `channelDisplayName` answers "which
track names this" once for both.

**One interface, one collaborator.** `synth::ui::TrackChannelLinkSurface` is all a track header sees;
`TrackChannelLinkController` implements it, owned by `MainComponent`, which gains only the member and
a one-line `TrackHeaderHost::getChannelLinkSurface()` override (the `GraphCanvasHost` seam pattern).
Every "not linked" answer is false or null, so the header falls through to its existing behaviour
unchanged. Renaming the channel joins `renameMacro`'s own transaction through
`MacroGroupController::recordMacroRenameHook` rather than becoming a second `Cmd+Z`; a linked M or S
is one graph-snapshot step, and solo always goes through the engine entry below.

**Two consequences worth stating.** A channel's colour is its macro's colour and there is no colour
field on the strip, so an **unboxed** linked channel syncs neither name nor colour while its M and S
still drive the strip. And soloing a linked channel silences every other channel, a shared one
included, even when that shared channel's own track is note-gate soloed: that is a DAW mixer solo,
not a bug.

### A track and its macro share a colour

A track's macro is the **channel macro its instrument sits in**: the macro boxing the channel strip the track's
audio reaches, resolved with `synth::nearestChannelMacro` (never `MacroSet::findByMember`, which stops at a nested
child). Going through the strip rather than the track's Track In node matters for a MIDI track wired into a shared
instrument, whose Track In can sit outside the macro. The track colour, that macro's colour and
the mixer column colour always match, because a channel's colour IS its macro's colour:

- **Both ways.** Recolouring the track recolours the macro; recolouring the macro (the macro card's colour
  action) recolours the track that owns it.
- **Live, one undo step.** Both pickers (`synth::ui::ColourPickerPopup`,
  [`docs/layout/colour-overrides.md`](../layout/colour-overrides.md#colour-picker-popup)) write the other side on
  every drag frame with no undo step; a close with no net change restores both; a commit is **one** graph +
  timeline + macro step, so one `Cmd+Z` restores both. The macro half joins `MacroGroupController`'s
  `makeMacroColourMirror` / `recordMacroColourHook`, the same way a rename joins `recordMacroRenameHook`.
  Every write to a macro's colour that skips `setMacroColour` (a track-picker frame, a restore, the bulk pick) ends in
  `MacroGroupController::refreshCardColours()`, which re-syncs and repaints every card, so the canvas card wears the colour
  on that frame and not on the next edit.
- **A shared macro follows its owning track.** When several tracks play one macro (Kick, Snare and Hats into one
  sampler) the owner is the **first track in timeline order**. Only the owner's picker touches the macro; the
  other tracks keep their own colour, and the macro never follows them.
- **A macro no track plays keeps its own colour**, and recolouring it touches no track.
- **Opening a project adopts the track colour.** `TrackChannelLinkController::syncMacroColoursToTracks` runs
  from `reconcileLinkedTracks` (the funnel every project open, new track and undo/redo restore reaches) and from
  `MainComponent::reconcileTimelineBindingsOnly` (the end of every canvas structural change, so a channel built by
  a cable drag takes the colour at once). It writes the macro directly with no undo step, so a project whose macro
  colour disagreed does not open as changed. A track whose stored colour is unset resolves through the same
  palette the header paints with.
- **Unboxed instruments** have no macro, so nothing syncs and the header's own picker is used.

Macro port colours (FRO32) do not follow the track.

### Column badges

The mixer column header shows small badges to the right of the channel's name (`MixerColumnHeader`, FRO355). The link
glyph stands in the header's right [icon column](edit-on-canvas.md#icon-columns), past Edit on canvas; BUS and receives
stand left of that button:

- **Link glyph** (two interlocking links, accent colour) — this channel is **linked** to a track
  under the rule above. Tooltip: "Linked to track Bass". It replaced an earlier cryptic "+R" label.
- **BUS** — the column is a group/send bus ([`sends-and-buses.md`](sends-and-buses.md#a-bus-is-a-channel-strip));
  never together with the link glyph, since a bus has no track to link to.
- **Receives** (an arrow plus a count) — other strips send into this track channel. Tooltip:
  "Receives sends from: Drums, Keys". Receiving a send never unlinks a track or makes it a bus.

The header's tooltip and its accessible description are the same sentence, so a screen reader hears
"Linked to track Bass. Receives sends from: Drums" rather than a glyph.

### The channel chip

Every track header whose notes or audio play into a channel — linked or not — shows a small **channel
chip**: the channel's name plus a compact meter. Clicking it reveals that channel's column in the
mixer (`revealChannelForTrack`) and hands it the keys, so the strip shows its focus ring
([strip focus](strip-focus.md#one-mark-per-state)). **No extra audio track is ever created by having a chip; the chip is
a pointer, not a new signal path.** The timeline holds what you play; the mixer holds what you hear.

ONE 15 Hz `juce::Timer` on `TimelinePanelComponent` ticks every header, never one per row; it idles
while hidden, reads only `getChannelMeterPeak` (a cached strip id, not a graph walk), and each chip
repaints only past a coarse threshold ([`docs/layout/rendering.md`](../layout/rendering.md)).

## Solo is a render-time gate

Solo is a **switch applied during playback**, never something you automate, and it **must not be
implemented by fanning `setMuted()` across other strips** — `setMuted()` is a `setValueNotifyingHost`
parameter write: undoable, host-visible, and it would silently clobber whatever mute state the user
had already set on those strips.

Each `ChannelStrip` carries its own solo flag: **not** an `AudioParameter`, **not** host-visible,
**not** automatable, persisted only in the strip's trusted extra state (`ModuleBase::setExtraState`,
applied on the trusted path only, per the root `CLAUDE.md` invariant). A shared "is anything soloed?"
count, owned by the engine, is readable from the audio thread with no locks and no allocation. While
the count is nonzero, Master's Direct input outputs silence, and every strip silences the output legs
that do not contribute to the soloed path.

**Per-leg, not per-strip.** Sends make "is this strip soloed?" the wrong question, so the count
answers only "is anything soloed?" and a second, per-strip **audible-leg mask** answers "which of
this strip's legs may be written". `synth::computeSoloAudibleLegs`
(`Source/Mixer/SoloAudibleSet.{h,cpp}`) recomputes the whole map on the message thread inside
`AudioEngine::refreshSoloGate`, and each strip reads its own mask once per block. With nothing soloed
every mask is all-ones and the behaviour is byte-for-byte what it was before the mask existed. The
full rule and its fixed-point closure are in
[`docs/mixer/sends-and-buses.md`](sends-and-buses.md#solo-is-a-per-leg-audible-mask).

**Solo acts after each strip's own inserts**, so a shared reverb or a decaying tail on a non-soloed
channel is genuinely silenced rather than continuing to ring into a mix other channels can still
hear.

**Why this is better than the source-level gating the timeline already has.** Track mute and solo are
**source gating**: both `TimelineMidiSourceModule` and `TimelineAudioSourceModule` compute the
identical condition — `track->muted || (snapshot->anySoloed && !track->soloed)` — and suppress
themselves when it is true, with `TimelineSnapshot::anySoloed` computed once per snapshot and
published to the audio thread via `EpochExchange` alongside every other timeline field. That stops
notes and clips *at the source*, so anything downstream that is *shared* with other tracks, or that
has a tail, is not isolated: the signal it already emitted keeps ringing, and a shared downstream
processor still hears whatever other unsoloed tracks fed it. There is no point in the graph, without a
strip, where "just this track's contribution" is actually isolated.

**The shared count is an engine-owned atomic, recounted on the message thread** by scanning the graph
inside `publishTimeline` — so a deleted or undone soloed strip cannot leave the mix stuck — and
carried per render pass on `TransportService`, like the input-monitoring flag. A graph-replacing path
that skips `publishTimeline` calls `AudioEngine::refreshSoloGate()` itself. **Solo applies to a
bypassed strip too:** bypass is the strip's own gain and pan going dry and the gate is layered on top,
or the strip's card bypass would leak into a soloed mix.

## Mono and stereo

A strip's channel shape is fixed **at creation**, derived from the chain it terminates — never
inferred later from what gets plugged into it. This is the same rule macro ports follow
([`docs/macros/ports.md`](../macros/ports.md#a-port-shape-is-chosen-at-creation-and-then-fixed)),
applied to strips.

The strip's output is stereo on its raw channels in every shape (how many jacks show follows Dual I/O, below). A mono strip feeds both output legs from a single input jack, and its
own pan is a real pan pot (see [Pan law](#pan-law) below); a stereo strip's pan follows its
[stereo pan mode](#stereo-pan-mode): by default it is a **balance** control, or it can move the whole sound. The right leg follows the
`kRightBase` convention (`Source/Modules/CLAUDE.md`) — **never ch1**, which stays reserved for CV on
the split-block voice modules.

**Both legs carry the same voices.** A stereo strip's pan in Balance mode keeps one leg, so its Left output at pan -1
mirrors its Right output at pan +1 only while the two legs carry the same signal (in Whole mode both hard
pans play the sum of the legs, so they mirror sample for sample whatever the legs carry). A split poly Oscillator cabled into a split poly VCA
has one cable per voice on each leg (`Osc R + v` into `VCA R + v`, for all eight voices): a right leg with fewer
cables sums fewer voices, so a chord is quieter on the right and a hard-right pan sounds thin. Splitting either
module, turning Poly on after a split, and collapsing then splitting again complete the right fan voice by voice
(`GraphEditor::completeStereoPairConnections`), and a project saved with the short fan has it completed on load
(`detail::completePolyRightVoiceFan`, `AIStateMapperSavedJackEdges.cpp`). Guards: `GraphEditorPolyRightFanTests.cpp`
and `RandombientPanLegsTests.cpp`, which loads two saved projects (a hand-built one and a copy of a user's own, with its active EQ) and asserts the two hard pans mirror each other in level, in each band of the spectrum at every node from the Oscillator to the Master, and in pitch. A unison Oscillator with Width up still sends different voices to each leg (that is its stereo width), so a Balance-mode hard pan hears one leg's voices; the voice layout keeps both legs at the same mean pitch ([`oscillator-voice.md`](../modules/oscillator-voice.md)), and Width 0 makes the legs identical. The legs are still mirror images: at Unison 7 the left holds the sharpest voice and the right the flattest, so the left sounds slightly brighter, more so through an EQ that boosts just above the notes; `MeasuresWhichWayEachLegLeans` measures that lean (the power a semitone above the notes over the power a semitone below, per leg). A strip that should not lean can be switched to move the whole sound ([Stereo pan mode](#stereo-pan-mode)): `HardLeftAndHardRightSoundTheSameInWholePanMode` holds a hard left and a hard right pan on the user's project to the same lean within 1.5 dB.

**A strip's jacks follow Dual I/O.** Split (the default, and what a project saved before the toggle loads as) a
stereo strip shows `Left` and `Right` on its input and its main output; collapsed it shows one `Audio` jack on each
side, and each one owns BOTH raw legs, `0` and `kRightBase` (a jack that owns two raw channels `kRightBase` apart:
`JackTarget::rawStride`, and `PolyLink::sourceStride`/`destStride` when a cable is made). Only the visible jacks
change: no raw edge moves, so a saved project's cables to Master, buses and the next strip, and its sends, keep
every channel they had. Send jacks never collapse; with the main output collapsed they sit one jack higher
(`Audio`, `Send 1 L`, `Send 1 R`, ...) and keep their `Send N` labels. A mono-shaped strip has one `In` jack
whichever way the toggle is set, and its output collapses to one `Audio` jack the same way, so its card shows the
toggle too. A strip made by a track, "Make channel", a bus or "Add bus" follows the **Split Left/Right jacks**
preference and its per-module override (`Channel Strip` in the list), like every other new module; a strip loaded
from a project or preset keeps what it was saved with. Like Master it is internal-only for the AI (see
[AI authorability](#ai-authorability)) yet appears in the Preferences list, which is discovered from
`hasDualIOParameter()`. The guard for the jack-raw-mismatch kind is `StripWiringHealMatrix` (collapsed and split
strips on both sides) plus `ChannelStripOutputCollapseProject`, which collapses every strip of a saved multi-track
project with a bus and a send and asserts no raw edge moved across a save and reopen.

**Changing a strip's shape means replacing the strip**, one undo step, not widening a live node — the
same invariant that governs every fixed-channel-count module in this codebase. When a flow wraps a
chain that ends poly, it inserts a `VoiceMixerModule` ahead of the strip so the strip itself only ever
receives a summed signal.

## Pan law

**FRO325: a Mono-shaped strip's own `pan` parameter, and every send's `sendNPan`
([`docs/mixer/sends-and-buses.md`](sends-and-buses.md#what-is-a-parameter-and-what-is-state)), route
through one of two pan laws — a per-PROJECT setting, not a per-strip one:**

- **Balance** (`ModuleBase::panGains`) — centre leaves both legs at unity; panning only attenuates the
  leg you move away from. What every project saved before this setting existed keeps, unchanged.
- **Compensated** (`ModuleBase::panGainsCompensated`) — constant-power "-3 dB compensated": centre is
  still unity on both legs, but panning away from centre RAISES the far leg (up to +3 dB at a hard
  pan) instead of only attenuating the near one, holding perceived loudness roughly constant as a
  mono source moves across the stereo field. This is Logic's and Ableton's default pan law.

**A Stereo-shaped strip's `pan` never follows the project law**: it follows the strip's own
[stereo pan mode](#stereo-pan-mode), and the project setting never touches it. Every other `ModuleBase::panGains` caller (a
module-card's own pan knob, e.g. Oscillator/Wavetable/Filter) is likewise unaffected; this ticket
only ever changes a MONO `ChannelStripModule`'s own pan and its sends' pan.

A module card's pan is never silent at an extreme: on a Left-only patch the output stage first lends the left leg to the empty right leg in proportion to |Pan| ([`fx-modules.md`](../modules/fx-modules.md#mix-and-pan-shared-stage)), and a split-block module collapsed to one jack leaves its pan at rest.

**Persistence and the engine-side switch.** The setting is a top-level `"mixerPanLaw"` string in the
project file (`"balance"`/`"compensated"`, [`docs/architecture/project-bundle.md`](../architecture/project-bundle.md#projectbundle-agsproj)) —
absent means Balance, so an existing project's mix is never changed underfoot. The founder's
decision is "new projects use the new law", so every path that starts a fresh, unsaved document
sets Compensated: New Patch, the welcome screen's "New empty project" and "Open our default
project" buttons, and the app-startup default document a standalone launch opens when there is no
"restore last session" feature to fall back on (there isn't one — see
[`docs/architecture/project-bundle.md`](../architecture/project-bundle.md#welcome-screen)). A bare,
headless `AudioEngine` (no `MainComponent` around it, e.g. every engine-only test) keeps its own
constructor default of Balance — only `MainComponent`'s standalone-app startup sequence opts a
document into Compensated. Opening an existing `.agsproj` or autosave always keeps the file's own
value; loading a factory preset (or a plain preset) into an already-open project never touches the
project's law, the same reason that load never clears the dirty flag. `AudioEngine` owns the live
value
(`AudioEngine::setMixerPanLaw`/`getMixerPanLaw`) and republishes it once per render pass to
`TransportService::setMixerPanLawCompensatedForBlock` — the same once-per-pass carrier idiom the mixer
solo gate uses — which is what a `ChannelStripModule` actually reads off its playhead, render-safe (no
allocation, no lock).

**The mixer's Master column carries the control** (there is no separate project-settings surface
today): a small button next to Master's mute, labelled "Pan: Bal." / "Pan: Comp.", opens a two-item
menu. Picking the other law is one undo step (`AppUndoManager::recordMixerPanLawChange`) — the
project's one dirty-state funnel, so it marks the document dirty and is undoable like any other mixer
edit.

## Stereo pan mode

**A Stereo-shaped strip's `pan` has a mode, chosen per strip (`synth::StereoPanMode`, `Source/Mixer/StereoPanMode.h`):**

- **Balance** (the default) — turning away from centre only turns the other leg down, so a hard pan plays one leg's
  content, and a wide source can sound different hard left than hard right. The default of Cubase, Logic and Ableton.
- **Move the whole sound** (Whole) — the knob narrows the image as it turns: turning left moves the right input leg
  towards the left (constant power between the ends) while the left leg stays put, and turning right mirrors it. At a
  hard pan both legs play on that side at unity, so whatever the two legs carry (a wide unison stack, a chorus, a stereo
  reverb), hard left and hard right sound the same and only the side changes. Like Logic's Stereo Pan and Cubase's
  Combined Panner with its two handles linked; a hard pan is no longer wide, which is what a hard pan means.

**Centre is bit for bit the same in both modes** (`StereoPanMode.CentreIsBitIdenticalToBalance`): the matrix is the
identity there and the strip only scales each leg, so the mode is heard only at a non-zero pan. A hard pan in Whole mode sums the legs on one side: for a
wide sound that side is as loud as the centre's two sides together (`HardLeftAndHardRightSoundTheSameInWholePanMode`
prints both).

**How it renders.** `ChannelStripModule` applies its fader and pan as one 2x2 matrix (`synth::StereoPanMatrix`, one
linear smoother per term over `kSmoothingSeconds`), so a pan move or a mode change at a non-zero pan glides instead of
clicking (`AModeChangeGlidesInsteadOfJumping`). While neither cross term is in play (Balance, a Mono strip, or Whole at
centre with nothing gliding) it takes the old per-leg loop. Sends keep their own pan law: a post-fader send taps after
the matrix, so it carries the moved image; a send's own pan is unchanged.

**Persistence.** `"panMode"` (`"whole"`/`"balance"`) in the strip's trusted extra state; absent or garbled reads as
Balance. Every save writes the key, so a strip keeps the mode it was saved with. A track preset carries it like `"shape"`. A Mono strip keeps the key but ignores it.

**Where it is chosen.** The pan knob's right-click menu and the strip's channel menu (right-click the header, or
Shift+F10 on the focused strip) both show a **Stereo pan** section with "Move the whole sound" and "Balance (turn the
other side down)", ticked on the current mode, on Stereo strips only. A choice is one undo step
(`AppUndoManager::recordNodeExtraStateChange`, as a rename). The knob's tooltip names the mode ("Pan (moves the whole
sound)" / "Pan (balance)") and its screen-reader description says the same; a Mono strip's tooltip stays "Pan".
Guards: `StereoPanModeTests.cpp`, the `MixerColumnPanMode` tests in `MixerColumnMidiLearnTests.cpp`, `Tools/ui-verify/scenarios/mixer-stereo-pan-mode.yaml`.

## Bypass and mute

The strip follows the root `CLAUDE.md` two-branch bypass and mute contract like every other
signal-processing module. **The mixer exposes no bypass control on the strip itself** — bypass is not
a mixer-level idea.

A channel macro's **Bypass** fan-out skips the source node or nodes and the strip: "bypass" on a
channel means "bypass the inserts", so the chain's own effects go dry while the source keeps producing
and the strip keeps passing signal through. The macro's **Mute** fan-out, by contrast, includes the
strip — muting the macro mutes the whole channel. See
[`docs/macros/ports.md`](../macros/ports.md#bypass-and-mute).

## Inserts in a free-form graph

A mixer column lists its channel's modules **in signal order**, read off the chain between the source
and the strip. When that chain is a straight line, the column supports adding, reordering and removing
modules directly in the mixer. When it splits into parallel paths that meet again before the strip, the
column lists them as a split row (see [Parallel paths](#parallel-paths)) and stays editable. A branch that
never reaches the strip (a module wired in with no output, a cable to nowhere) is not a path: it is ignored, so
it neither makes the list read-only nor ends the walk, and add, move and remove leave its cable alone
(the edit primitives take the strip as `stripEnd` and skip any signal edge that has no route to it). Any other
branch (a merge fed from outside the chain, a shared node feeding more than one channel, paths that meet at
different places) shows the module list read-only (no "+ Insert" row), rather than presenting a branching chain as
if it were a reorderable list. Every column's header carries an "Edit on canvas" button
([Edit on canvas](edit-on-canvas.md)), the way to edit such a chain.

### Parallel paths

A chain may fan out (an oscillator into a delay and a reverb) and meet again at one node (an insert such
as a VCA, or the strip itself). `buildInsertsForColumn` parses that series-parallel shape
(`SplitChainParser` in `MixerModelInserts.cpp`): each fork becomes one **Split row** followed by its paths'
rows one level deeper, path by path, top to bottom as the paths' first cards sit on the canvas (then by node
id), so the order stays put when a module moves within a path. A path wired straight from
the fork to the merge is a **dry path**: one `MixerInsertEntry::Kind::DryPath` row ("Dry (no effects)",
one level deeper, its path index), so "2 paths" always has two path rows; a split inside a path nests one level
deeper. Key
(sidechain) cables are not signal and change nothing. Neither is the voice wiring in front of an
instrument: a cable into a Pitch or Gate jack (a Poly MIDI driving its oscillator and envelope) plays the
voice rather than carrying its sound, and a MIDI-only branch that never reaches the strip (Track In into an
ADSR that only drives a VCA's gain) is modulation, so an ordinary instrument track lists as a plain chain.
`MixerColumn::insertChainHasSplits` marks such a
column; `insertChainIsLinear` stays false, so deleting the track keeps the modules as for any branch.

In the column a split is one row: a fold arrow, the split icon (its tooltip says "Split") and "N paths",
then the row's bypass. It is **folded by default**; a click (or Right, or Return, with the row focused)
opens the paths in place, each under a coloured rail, and Left folds it again (Left on a path row steps up
to its split row). The fold animates, and the open state belongs to the split, keyed by the uuid of the
node that fans out, so it survives the column's rebuild after any edit and the docked and detached mixers
agree. Hovering the row shows every path's modules ("Split into 2 paths / Path 1: Delay 1 / Path 2: Reverb
1"; a dry path reads "dry, no effects"). The split row's bypass bypasses every module under it (or turns
them all back on when all are bypassed), as one undo step. Inside a path a module moves up or down only past
its neighbour on the same path (`moveInsertBefore`/`moveInsertAfter`), and removing one bridges its path;
the split row itself cannot be moved or removed. The dry row is dimmed italic text with no bypass, "Show on canvas"
or grab handle; Return or a click on it offers the same add as the split's "Add to path N", and its screen-reader
name is "Path N: dry, no effects".

### Not-connected modules

A module fed from the chain that never reaches the strip (an effect dragged off the chain with its output unplugged, or
one whose output goes only to a CV jack) is no part of the sound, but the column still lists it so the work done on the
canvas is not hidden. `MixerColumn::dangling` holds each one with the chain row it hangs off (`anchorRow`, -1 for the
track's source) and its depth along a not-connected branch; every module reachable from the track's source appears
exactly once, as an `inserts` row or here (`MixerModelNotConnectedTests`). Only modules reachable from the chain are
listed: a module with no cable is not, and a branch fed only by note data (an instrument's Track In feeding its ADSR) is
voice plumbing, not a loose module. The flat fallback walk, buses and Master list none.

`MixerInsertList` draws each as a dimmed italic row with a dashed rail and a "not connected" caption, in place right
under its anchor row. It has no row index: keyboard focus, Alt+Up/Down and the "+ Insert" row never land on it, the
add gap below it still adds on the chain's own cable, and a mouse drag-reorder stays between such rows (Alt+Up/Down moves past them). A double-click
shows its card on the canvas, like any module row; a screen reader says "<name>, not connected". Plugging it in or
unplugging it moves it between this list and the chain rows on the next rebuild. Its motion key is `dangling:<uuid>`
([row motion](row-motion.md)). The alternative look (a dimmed "Not connected" group under the inserts) is not built.

### Reordering inserts

A module row reorders three ways, all through `MixerInsertList::moveRowTo` and ONE undo step: drag it by its name
(the grab cursor shows there), Move Up / Move Down in its right-click menu, or, with the row focused in the
panel's row walk, **Alt+Up / Alt+Down** (`mixerMoveRowUp` / `mixerMoveRowDown`, rebindable, Mixer category; with
[several rows selected](row-selection.md) they move as one block;
Down, `mixerEnterRows`, enters a column's rows; the moved modules' cards follow on the canvas, see [row motion](row-motion.md#the-canvas-follows-a-reorder)). The drag is the shared `Layout/ReorderDrag/` helper exactly as
the send list uses it: siblings make room, Esc puts everything back, and the dropped row settles from where it was
let go (`pendingInsertSettle_`, played on the rebuilt column; see [row motion](row-motion.md)). The commit holds
the panel's rebuild (`rebuildHoldDepth_`) around the undo step and lets `onMutated()` do the one rebuild.

A row moves only within its **run**: the whole chain, or one path of a split (never across a split row, a dry
row, or into another path). The run is also trimmed to the places the graph accepts (`moveFeasible`), so the
preview at the last drag event is always what the drop commits: on a straight chain every place except the front
of a bus's own chain (no external predecessor to splice against, and `reorderInsert`'s second step has no
rollback); on a split chain's path only beside a module with one signal neighbour on that side. A lone row on a
path, a split row and a dry row have no grab handle. A keyboard move that cannot happen is swallowed. The focus
follows the moved row; the "+ Insert" row is reached by Down from the last insert.

### Adding an insert

Every editable list ends in a **"+ Insert"** row, and hovering the line between two rows that share a cable
(or above the first row, after the track source) shows a **"+"** there. Either one, a row's "Add after", or
a split row's "Add to path N" opens the effect picker: the shared searchable list (`ModMatrixPicker`) with
the library's Filters, Modulation FX, Time FX and Dynamics groups, this session's last three picks first
under "Recent". The pick is spliced into that cable (`spliceInInsert`), joins the macro of its upstream
neighbour (its downstream one right after the track source), and its card lands right after the upstream
neighbour's card on the canvas, the cards after it sliding aside as for a keyboard insert
([layout.md](../layout/layout.md#making-room-for-a-module-dropped-between-others),
`synth::insertModuleAfterNode`). Module, cables, macro and pushes are one undo step. A neighbour hidden in a
collapsed macro gets the new node one spacing to its right without moving anything. Next to a split the add goes across
all its paths at once (`spliceInInsertAcross`: every cable between the fork-side nodes and the merge-side
nodes is routed through the new module, left on ch0 and right on the module's own right leg, several cables
into one input summing). A chain whose last top-level row is a split keeps its "+ Insert": the pick lands
behind every path, before the strip. The line above a split row adds in front of all its paths (the module
or track source that feeds them now feeds the new module), and the line below one, above the module they
merge into, behind all of them; the split row's right-click menu offers "Add before all paths" and "Add after
all paths". A module hung off the fork with no output is no path and keeps its cable. Each path still takes
one through "Add to path". Keys: Return on the "+ Insert" row opens the picker like any other chain, and Shift+F10
on a focused row opens that row's right-click menu beside it (`MixerInsertList::showMenuForKeyboardRow`), so a
split row's "Add before all paths" and "Add after all paths" are reachable without the mouse; the gap lines
themselves stay mouse entries, like the line between two modules. Tests:
`InsertAddAffordanceMatrix` (`Tests/UI/Mixer/MixerInsertListAcrossTests.cpp`) walks every chain shape x entry
point, and `MixerModelSpliceAcrossTests` asserts the raw edges.

**A bus has no source to walk from.** A bus column carries no feeding track, so
`buildBusInsertsForColumn` walks its chain the other way: BACKWARD from the strip along signal
predecessors, collecting the EQ and Compressor "Add bus" builds — or whatever the user has since
rearranged — until it reaches a node with no predecessor of its own. A send into the bus lands on the
**head of the bus's own chain** (`synth::busChainHead`, `Source/Mixer/MixerSends/MixerBusHead.h`; the strip
itself when the chain is empty), so the inserts process what is sent to it, and a feeding strip **is excluded
from this walk** (a macro port that a strip's send runs through counts as part of the send, `isBusFeedSource`): it is a source, never an insert, the same rule `findStripsFeedingStrip` applies walking the
opposite direction. Removing the head works (`spliceOutInsert` bridges the sends onto the next node, or onto
the strip when it was the last insert). An emptied bus keeps its "+ Insert" row, and an add there
(`spliceInBusHead`) takes over the sends; its card then trades places with the strip's card
(`followReorderOnCanvas`, through `insertModuleAfterNode`'s `placed` step), so the chain reads left to right. A project saved before sends landed on the head is repaired once on
load (`routeAllBusFeedsThroughChains`). So an active send never marks a bus's own chain "branching" and is never mistaken
for one of its inserts. `MixerColumn::sourceNodeId` therefore stays invalid for a bus, which is also
why **`MixerInsertList` offers no move to the very front of a bus's chain** (`moveFeasible`) — there is
no external predecessor to splice against, and `reorderInsert`'s second step has no rollback of its
own.

**"+ Insert" never turns into "Edit on canvas".** The button lives in the column header and stays whatever the
chain looks like, so adding a line into a parallel module cannot swap one for the other; a read-only list simply has
no "+ Insert" row and no link row (`getPreferredHeight()` is the rows alone).

## Master inserts

**Master has an insert list like a strip's, off by default.** Its "+ Insert" row adds a Limiter, EQ,
Compressor, Gate or any other effect from the picker; move and remove work the same way,
and each gesture is one undo step. Nothing is added unless the user asks.

**Post-fader, one list.** Master's inserts sit AFTER its fader — the chain is
`strips -> Master (fader inside MasterModule) -> [inserts] -> Rec Tap (if any) -> Audio Output` — the way Pro
Tools, Cubase and Studio One put the limiter and dither, so a fader move can never push the signal past
the ceiling. The graph is flat in both host modes, so the plugin behaves exactly like the standalone app.
The known cost of post-fader: a compressor's effective threshold moves during a master fade-out, since
the level it sees falls with the fader.

**The Limiter module is a level maximiser, not a hard ceiling.** Its threshold carries automatic makeup
gain ([`docs/modules/fx-modules.md`](../modules/fx-modules.md#limiter-module)), so a Master Limiter holds the
signal under full scale but a -6 dB threshold does not hold it at -6 dBFS.

**How the chain is found.** `buildMasterInsertsForColumn` (`Source/Mixer/MixerModel/MixerModelInserts.cpp`)
walks FORWARD from Master's output along signal edges until it reaches the Rec Tap or the Audio Output
node — the terminator, recorded as `MixerColumn::chainEndNodeId` and never itself an insert. The nodes
in between are the inserts, in signal order; `MixerColumn::sourceNodeId` is Master's own node, so the
same `MixerInsertList` splice code that serves a strip runs unchanged (predecessor = the last entry or
Master, successor = the terminator). A node with more than one signal successor, or an insert with more
than one signal predecessor, makes the list read-only, exactly as for a strip (the header's "Edit on canvas" button reaches the chain). Other
feeders on the terminator itself do NOT: a hand-wired source landing on the Rec Tap or Audio Output does
not stop the user adding a Limiter in front of Master's own connection. A Master whose output never
reaches a terminator has nothing to splice against, so its list is empty and read-only, and "Edit on
canvas" selects Master itself.

**Rec Tap ordering.** The tap is spliced in front of Audio Output whenever it is first needed, and
`ensureMasterRecordTap()` re-routes whatever fed the output into it — so a Limiter added earlier ends
up ahead of the tap, and one added afterwards goes in between Master and the tap. Either way the take
records the limited signal and the list stays exactly what the user added.

**The column's meter shows the level LEAVING the chain** — see
[`docs/mixer/meters.md`](meters.md#the-master-meter-and-master-inserts).

## Make channel and shared modules

"Make channel" gathers the chain from a track's source to the output into a channel macro plus strip.
Some modules in that chain may also feed other tracks (a shared LFO, a shared reverb) — **these stay
shared**:

- Modules used **only** by this track move into the new channel's box.
- A module still feeding another track too **stays outside** and reaches in through an auto-created
  macro port — the same auto-porting mechanism a cable crossing a macro's boundary at group time uses
  ([`docs/macros/auto-ports.md`](../macros/auto-ports.md#auto-creating-ports-when-grouping)). **The
  sound does not change at the moment of conversion.**
- Where two tracks **merge** into one shared effect before that effect continues downstream, the
  effect becomes its **own bus channel** rather than being duplicated or arbitrarily assigned to one
  track.
- A **"Duplicate into this channel"** right-click action exists for the case where the user does want
  their own independent copy of a shared module.

**Entry points.** The track header's right-click **Make Channel** (acting on the track's bound node),
and **Make Channel** in the canvas right-click menu with a selection and in every module card's
right-click menu. `synth::resolveChannelSource` picks the chain the selection belongs to — a selected
track source, else the one track source upstream of it, else the one root upstream of it; no item
when ambiguous. The item is **disabled, not hidden**, once the chain has a channel.

**"Which modules does this track use" is `synth::planMakeChannel`'s reach walk**: every MIDI edge and
every audio edge not landing on a modulation (`PortRole::ModCV`) pin, never through a modulation
attenuverter, through strips and macro ports, stopping at Audio Output, Record Tap and Master. A node
this track reaches that no other track source reaches is **own** and moves in; one another track also
reaches is **shared** and never moves; a node no track reaches (an LFO) moves in only when every
consumer of it, looking through attenuverters, already does — otherwise it stays outside and the
group-time auto-port pass fronts its cable.

The new strip takes over the own region's exits to the output, plus every audio edge into the shared
region carrying that same signal — with no exit at all, every such edge, provided each side carries
one consistent signal; **otherwise the action is refused with a status message**, and a different
signal into a shared module stays a pre-strip send. Each shared merge head that still reaches the
output without a strip gets its own **bus channel** ("`<module>` Bus") holding the shared nodes
downstream of it; the track's own strip feeds the bus's original input pins, **never Master directly,
so nothing is summed twice**. **A node that would move but is already in a macro refuses the whole
action** (the flat model).

**The conversion is sample-identical.** Strip, bypassed Gate, EQ and Compressor, Master and macro ports are
all unity pass-throughs at their defaults, proven offline for the shared-LFO and merge cases. The one
intended exception is a chain ending on a poly jack, which gets a Voice Mixer ahead of the strip
(`addVoiceMixerForPolyInstrument`) and so carries every voice where a bare poly jack wired to a mono
input carried voice 0 only.

**Duplicate into Channel** is offered on a module outside every macro that feeds a channel macro —
directly, through its port, or through a modulation attenuverter — and something else too: one item
naming the channel, or a submenu when it feeds several. The copy carries parameters and extra state
(the Duplicate path), takes over every cable into that channel, inherits the original's inputs (a
modulation into it is re-created with the same amount), and joins the macro; the other consumers stay
on the original. It joins through the incremental membership passes
([`docs/macros/menu-and-membership.md`](../macros/menu-and-membership.md#incremental-port-splicing-on-a-membership-change)).

**Each action is ONE graph plus timeline plus macro undo step, followed by the reconcile pass.** Core
lives in `synth::planMakeChannel` (a pure query: own, shared and side-input regions, exits, strip
crossings, bus heads, `needsChannel`, `refusal`), `synth::buildMakeChannel` (the graph rebuild — the
shared `buildChannelChain` gained a sink so a strip can feed a merge point's input pins instead of, or
besides, Master's Mix) and `synth::resolveChannelSource`, all in `Source/Mixer/ChannelFlows/`.
`MainComponent::makeChannelForNode`/`duplicateIntoChannel` wrap each action and check the refusal or
no-op first, so neither pushes an empty undo step, then run
`reconcileTimelineAfterGraphChange()`.

## Building a channel

Every flow that creates a channel shares one chain builder rather than a parallel implementation.
The factory default chain is **Gate (bypassed) -> Parametric EQ (bypassed) -> Compressor (bypassed)
-> Channel Strip (Stereo) -> Master (Mix)**, added bypassed so a new channel costs no CPU until the
user engages it.

**Why Gate, EQ and Compressor rather than nothing, or live at neutral settings.** Live-at-neutral
means paying CPU on every channel regardless of use; empty means no baseline at all. Bypassed gives
the baseline with neither cost. FRO226 added Gate ahead of EQ as the chain's first stage — a noise
gate belongs upstream of tone-shaping and dynamics, so it sees the source signal directly.

### The factory default chain

`synth::buildDefaultAudioChannel` (`Source/Mixer/ChannelFlows/ChannelFlows.h`) splices Master
(`synth::spliceMasterNode`, reusing the existing singleton after the first channel) and wires the
strip into it. "Add Track -> Audio Track" builds the whole channel — Track Audio, Gate, EQ, Compressor,
Strip, Master — in ONE undo step (`AppUndoManager::recordGraphTimelineAndMacroChange`), and
`{Track Audio, Gate, EQ, Compressor, Strip}` are boxed into ONE collapsed macro named after the track
(`GraphEditor::addMacroForMembers`).

**Master stays OUTSIDE the macro, and the track's sound leaves the macro through ONE output port.**
Core cannot create macro ports (they are UI-level), so `buildDefaultAudioChannel` builds Strip to
Master Mix as two plain graph edges. The app then moves them behind the macro: after the macro exists,
`GraphEditor::routeChannelOutputThroughMacroPort` (`MacroGroupController::routeStripOutputThroughMacroPort`)
splices ONE outlet between the strip and Master, in the same undo step. By default it is a single
stereo jack (`StereoCollapsed`: strip L and R in, Mix L and R out); with the **Split Left/Right jacks**
preference on it is two jacks (`Stereo`). Only Master-bound edges move: a send, or a strip into a bus,
stays a plain edge. `spliceMasterNode`/`ensureMasterNode` classify a re-routed feed as Mix or Direct by
looking BACKWARD through macro ports to the real source (`synth::resolveSourceThroughPorts`), so a strip
behind an outlet still lands on Mix, which the whole-project sweep below depends on. The same step runs
for instrument and plugin-instrument tracks, for "Make channel" (the track's channel and each bus), for
track and bus presets (a preset's own captured one-sided outlet is swept first, so there is exactly one),
and for "Add bus" in the mixer. The port's right-click menu switches it between one jack and two
("Split into Left/Right Jacks" / "Join into One Stereo Jack"); see
[`docs/macros/ports.md`](../macros/ports.md#switching-a-stereo-port-between-one-jack-and-two).

`buildDefaultAudioChannel` takes a trailing `sourceRightChannel` parameter (default 1, Track Audio's
contiguous pair unchanged) so a split-block source passes its own
`ModuleBase::rightAudioLegChannel()` instead of assuming ch1 — Oscillator and Wavetable's right leg
is never ch1 (`Source/Modules/CLAUDE.md`).

### An instrument track

"Add Track -> Instrument" opens a submenu of audio-producing MIDI instruments — Oscillator, Wavetable,
Sampler, **deliberately not every `isMidiInstrumentType()` member**, since Poly MIDI, Sequencer and
Poly Sequencer generate CV or MIDI rather than audio — and builds Track In, the chosen instrument, and
the same default chain, in ONE undo step (`MainComponent::addInstrumentTrack`).
`{Track In, instrument, [Voice Mixer if poly], Gate, EQ, Compressor, Strip}` are boxed into one
collapsed macro; Master stays outside it for the same classification reason.

`synth::addVoiceMixerForPolyInstrument` sums a poly instrument's ch0 to ch7 into a Voice Mixer first,
gated on the instrument's own live `poly` parameter and **never forced on**: a factory-created
instrument defaults to poly off, so this branch is a no-op on the default path and exists for when it
is not. A poly instrument's raw ch0 to ch7 cannot feed `buildDefaultAudioChannel` directly, which
wants one stereo pair, which is why the Voice Mixer comes first. The full menu, its ids and its
headless seam are in [`docs/timeline/add-track.md`](../timeline/add-track.md).

### Envelope and VCA for a raw instrument

Oscillator and Wavetable have no envelope of their own, so a held — or even released — note drones
forever. `synth::addEnvelopeAndVCAForRawInstrument` (`Source/Mixer/ChannelFlows/ChannelFlows.h`)
inserts an ADSR and a VCA ahead of the rest of the chain:
`Track In --MIDI--> ADSR --Env--> VCA's Gain CV`, then `chainSource -> VCA Audio -> Gate`.

**Inserted AFTER any Voice Mixer stage, never before it**, and both nodes are forced non-poly
regardless of the instrument's own `poly` parameter: `ADSRModule`'s poly branch is CV-gate-only — it
never reads the MIDI note-on and note-off fallback that drives its non-poly branch — so a poly ADSR
fed only Track In's MIDI would output a permanent zero envelope. The ADSR is otherwise exactly the card the
module library creates (stock defaults, plus the new-module Dual I/O default); only `poly` is forced.
VCA's `gain` is 0.5 (-6 dB of per-voice headroom, see [gain-staging](../development/gain-staging.md)). **Sampler is untouched** — it
already has its own one-shot playback envelope.
`{Track In, instrument, [Voice Mixer if poly], ADSR, VCA, [Filter], Gate, EQ, Compressor, Strip}` join the same one
collapsed macro (the Filter only on an Oscillator or Wavetable track; see below).

**Right-leg cables follow the jacks.** The chain is wired with both legs, then
`GraphEditor::dropHiddenRightLegConnections` runs on the voice-chain modules (instrument, Voice Mixer,
ADSR, VCA, Filter, inserts), so a module built collapsed — the default preference — carries no cable on a Right
block that has no jack. Without it the Oscillator → VCA and VCA → Gate Right cables were invisible and
could not be unplugged: unplugging the visible cable left the sound playing through the hidden one.
With split jacks each leg has its own cable, and unplugging one plays only the other leg
(`ChannelFlowVcaSignalPathTests.cpp`).

### A poly instrument gets a per-voice envelope

When the instrument's `poly` parameter is on at instrument-track creation time — set
programmatically, or via the menu's "(Poly)" entries — a **Poly MIDI** node (the existing per-voice
MIDI-to-CV converter, [`docs/modules/modules.md#poly-midi-module`](../modules/modules.md#poly-midi-module))
goes between Track In and the instrument instead of raw MIDI, and both ADSR and VCA are genuinely poly
(`synth::addPolyEnvelopeAndVCAForInstrument`):

```
Track In --MIDI--> Poly MIDI --Pitch(ch0-7)--> instrument's poly Pitch CV in (ch0-7)
                    Poly MIDI --Gate(ch8-15)--> ADSR's poly Gate CV in (ch0-7)
                    Poly MIDI --Gate(ch8-15)--> instrument's poly Gate in (restarts each voice's phase)
ADSR poly Env (ch0-7) --> VCA's poly Gain CV in (ch8-15, VCAModule::kPolyCVBase)
instrument's poly Audio L (ch0-7) --> VCA's poly Audio L in (ch0-7)
```

That gives each voice its own independent envelope instead of one shared mono envelope gating the
whole poly-voice sum — releasing one voice's note leaves another held voice's envelope untouched,
which a single shared envelope could never do.

**No separate Voice Mixer is inserted for this case**: the poly VCA already sums all 8 gated voices to
a stereo pair itself (ch0 the left sum, `kRightBase` the right sum), so
`addVoiceMixerForPolyInstrument` is skipped entirely when this branch fires. It still fires for a poly
instrument this does not apply to, such as a poly Sampler. **The instrument's R-octet is wired into the
VCA's own Audio R poly block (ch16 to ch23)**, so the stack's unison spread and Pan reach the strip: the track
builds the poly Oscillator or Wavetable and its VCA with split jacks whatever the jack preference says (like its Filter),
because a collapsed poly jack carries only the left voices. The Voice Mixer path
(a poly Sampler) has no right leg and keeps a mono image.
`{Track In, instrument, Poly MIDI, ADSR, VCA, Filter, Gate, EQ, Compressor, Strip}` join the same one collapsed
macro. The menu's "Oscillator (Poly)" and "Wavetable (Poly)" entries set the new instrument's `poly`
`AudioParameterBool` via `synth::setProcessorPoly()` before this branch check runs; Sampler has no
poly parameter and therefore no poly entry.

### A Filter after the VCA

An Oscillator or Wavetable track (mono or poly) carries one **Filter, bypassed**, between the VCA and the Gate
(`synth::addBypassedFilterStage`), so the sound is unchanged until the user turns it on: with it bypassed the render
equals the chain without it. It is wired stereo (`ch0` and `FilterModule::kRightBase`, never `ch1`, which is Cutoff CV);
a poly VCA has already summed its voices, so the Filter is the non-poly one in both modes. It is a macro member and is
built by `MainComponent::buildInstrumentEnvelopeChain`, the one builder behind the menu and the AI's `addTrack` op, so
both get the same chain. An AI op whose `inserts` name a Filter gets
that Filter instead of this one ([default stages](../ai/timeline-ops.md#default-stages-and-inserts)). Either way the
Filter has split Left/Right jacks whatever the jack preference says: joined, its one jack is the left leg alone and
the track would lose its right side. Effect inserts whose joined jack owns both legs follow the preference.

Noise, Sampler and plugin tracks do not get the default Filter, and a saved project is never migrated.

### A hosted plugin as the instrument

"Add Track -> Instrument -> Plugin" lists the scanned INSTRUMENT plugins
(`juce::PluginDescription::isInstrument`; effects are filtered out and never offered here). Choosing
one builds the exact same Track In, instrument, default chain, Master flow, boxed into one collapsed
macro, as ONE undo step — except the instrument is a hosted `HostedPluginModule` rather than a factory
module, and **the load is ASYNCHRONOUS**.

The track is named after the plugin: the first Diva track is "Diva", the next "Diva 2" (the lowest free
suffix against the timeline's current track names, `uniqueNameAmong`). The Hosted Plugin card is titled
the same way: the plugin's name, with " 2", " 3" for later modules of the same plugin
(`HostedPluginModule::getDefaultTitle`, numbered by `AudioEngine::updateModuleNames`). The type key
`getName()`/"Hosted Plugin" is unchanged, and nothing extra is saved: the shown name derives from the
persisted plugin identity, so a reloaded project shows the same names. A custom rename still wins.

`MainComponent::addInstrumentPluginTrack` stages a bare Hosted Plugin module OFF the graph, starts its
load, and **only opens the undo transaction once `HostedPluginModule::onLoadCompleted` reports
success** — a completion hook that fires once per load attempt, covering all three exits (publish, an
outright backend failure, and the over-max refusal inside `publishInstance()`), none of which
`onInstancePublished`/`onInstanceChanged` alone would catch. **A failed or refused load touches
neither the graph nor the undo stack.** The staged module is owned by
`MainComponent::pendingInstrumentPluginLoads_` — **never by a `shared_ptr` looped back through its own
`onLoadCompleted`, which would keep the object alive forever** — and is torn down on the next
message-loop turn.

**No ADSR and VCA is added** — a hosted synth has its own envelope — and the shared tail gets that for
free: it keys the Oscillator, Wavetable and poly branches off the instrument NODE's own `getName()`
and `poly` parameter, and a `HostedPluginModule` is named "Hosted Plugin" and declares no `poly`
parameter, so every one of those branches falls through to the plain path automatically.

**`ModuleBase::rightAudioLegChannel()` is read only AFTER the load completes**, since the module's
real channel count is not known before then. `HostedPluginModule` overrides it from the published
instance's real output count: ch1 once there are two or more outputs, ch0 duplicated onto both legs
for a genuinely mono instance. It reads the instance's RAW output count, not the visible jack count,
so a stereo plugin whose Dual I/O is off (one "Audio" jack, FRO654) still reports ch1 and the strip's L and R
cables stay wired. The new instrument follows the "Dual I/O for new modules" preference like any other module
(`newModuleHook()` runs before the node joins the graph).

**Four rules the picker itself follows.** A click resolves against a SNAPSHOT of the options list
captured when the menu was built (`TimelinePanelComponent::instrumentPluginMenuSnapshot_`), never by
re-running the collector at click time, because a background `PluginScanService::runScan` finishing
between open and click could otherwise resolve the click against a different plugin than the menu
showed. Every entry's label always carries its format — "Massive (VST3)", "Massive (AU)" — so a VST3
and an AU build of the same product never show as two identical rows. The picker excludes this app's
own VST3 and AU build (matched against `synth::branding::kProductName`/`kCompanyName`) so it never
offers to host itself; the library sidebar is a separate collector and stays unfiltered. And **a load
still in flight when the document is replaced is dropped rather than landing in the FRESH document**:
`MainComponent::documentGeneration_` is bumped once per replacement that actually proceeds — never on
Cancel or a failed Save — `addInstrumentPluginTrack` captures it when the load starts, and
`onLoadCompleted` compares it before building a track.

### Creating channels in an existing project

**Existing projects open unchanged — no automatic migration on load.** "Create Channels" on the
"Add Track" menu (`TimelinePanelComponent::kCreateChannelsMenuId`) wraps every channel-less track's
chain into a strip, as one undo step covering all of them at once.

**Why it lives on the "Add Track" menu.** It acts on every track in the project at once, so it belongs
beside the project-wide channel-creating actions (Audio Track, Instrument Track) rather than off a
single track header or a per-column control.

`MainComponent::createChannelsForExistingTracks()` walks `TimelineDoc::getTracks()`, resolves each
track's own bound node (`bindingUuid`, a "Track Audio" or a "Track In"), and hands every one to
`GraphEditor::createChannelsForUnchanneledTracks()`, which runs the SAME private
`maybeAutoCreateChannelAfterConnect` the connect hook uses — the same
`synth::findUnchanneledOutputFeeds`/`buildChannelForFeeds` pair — once per track inside ONE
`AppUndoManager::recordGraphTimelineAndMacroChange` transaction. **A track that already reaches a
`ChannelStripModule` is silently skipped**, untouched rather than re-channeled. The menu entry is
disabled, and the action is a no-op pushing nothing to the undo stack, when no track needs a channel
(`hasTracksNeedingChannels()`, the same per-track query short-circuiting on the first hit).

**Two channel-less tracks sharing one unchanneled instrument come out as exactly one channel:** the
first track's call builds it and removes the exit edges, so the second track's call finds
`findUnchanneledOutputFeeds` already empty for that instrument and does nothing — no extra
bookkeeping, since it is the same per-node builder live connects already run.

**Reusing that builder unchanged carries over its macro-boxing rule**, and that has a visible
consequence: the new Gate, EQ, Compressor and Strip only join the source's existing macro when every exit
source is an ordinary, non-port member of the SAME macro. A genuinely legacy track's node was never a
macro member at all, so that condition fails and the sweep's new channel ships as loose cards on the
canvas rather than boxed. That is an accepted consequence of reusing the connect-triggered builder as
is rather than teaching it a second, legacy-specific boxing path. **The action is also gated
independently of `autoCreateChannelOnConnectEnabled`** — this is an explicit user action, not a live
connect, so a legacy project with that preference off still gets working channels from this entry.

**The auto-channel core, for both callers.**
`synth::findUnchanneledOutputFeeds(graph, start)` (Core, no AppUI, `GraphEditor` or `AppUndoManager`
dependency) does a forward BFS from the just-connected node over audio AND MIDI edges, **never
expanding past** a `ChannelStripModule` (already channeled: stop, no exit), a `RecordTapModule`, a
`MasterModule` or the `AudioGraphIOProcessor` named "Audio Output", and **never traversing INTO a
hidden `AttenuverterModule`** — a mod or CV leg is not an audio-reaching-the-output path. An "exit" is
an edge landing on Audio Output ch0 or ch1, Rec Tap ch0 or ch1, or Master's
`kDirectLeft`/`kDirectRight`; **`kMixLeft`/`kMixRight` are deliberately NOT exits**, since only a
`ChannelStripModule`'s own output legitimately lands there.
`synth::buildChannelForFeeds(graph, exits, layout)` **removes every exit edge FIRST**, so
`spliceMasterNode`'s own "sweep everything already feeding Audio Output or Rec Tap into Master"
behaviour — run as part of building the chain when no Master exists yet — never re-captures an edge
this call is about to own, then builds the default chain via the same internal `buildChannelChain`,
generalised to accept arbitrary left and right feed lists instead of one fixed stereo pair (multiple
feeds landing on the same side is fine, `AudioProcessorGraph` sums them).

The `GraphEditor` hook gates on the drag being MIDI and the real source node being
`ModuleType::TimelineMidiSource` (`nodeIsTimelineMidiSource`), covering both the direct-jack path and
the collapsed-macro-card "existing port jack" path — **not** the
`createMacroPortFromDroppedCable` fallback, since dropping a cable on a macro's body with no jack
under it mints a port with no interior leg yet, so there is nothing to search from. **One undo
transaction wraps macro-port auto-creation, the connection itself and the auto-channel build**, which
is what `maybeAutoCreateMacroPortsForDrag`'s `recordUndo` parameter exists for
([`docs/macros/auto-ports.md`](../macros/auto-ports.md#auto-creating-a-port-on-a-drag)).

## New Patch always has an Audio Output

`GraphEditor::newPatch()` seeds a fresh Audio Output immediately after `graph.clear()`, as part of the
same `recordStructuralChange` undo step — a brand-new empty project is never left with nothing for
`spliceMasterNode` to target. Without it, a bare Track Audio added to a fresh New Patch was silently
unheard until the user manually added an Audio Output, and a second track added after that manual fix
then auto-spliced Master and re-routed the first track's manual wire into it, which read as a
surprise.

**Scoped to `newPatch()` only.** `AIStateMapper::applyJSONToGraph`'s own `graph.clear()` (preset or
project load) is unaffected: it always replays a full node set from JSON right after clearing, so it
is self-correcting as long as the source JSON has an Audio Output, which every factory preset does.

On the very first channel, `MainComponent::addAudioTrack()` also relocates that Audio Output — or any
bare one the user dropped manually before adding a track — to sit immediately right of the
newly-spliced Master, once it knows this call is the one that splices Master (checked via
`synth::findMasterNode` before building the chain). Master already lands right of the chain by design (a further `LayoutUtil::kMacroHullSideOutset` past the Strip, so the open channel macro's right port strip does not cover it),
so the row reads `Track Audio -> Gate -> EQ -> Compressor -> Strip -> Master -> Audio Output` left to right;
without the move, Audio Output stayed at the newPatch seed's canvas origin while Master jumped to the
far side of the chain, and the output cable had to run back across the whole canvas. **Only fires the
first time Master is created** — once it exists, later tracks do not reshuffle the canvas.

## Hosted plugin

Nothing channel-specific. The graph stays flat in both host modes, so a `Master` splice sits in front
of the output in the app and the plugin alike, and the mixer panel renders inside the plugin editor the
same way `GraphEditor` already does. The existing rule that an over-wide hosted plugin is **refused,
never truncated** (`Source/Modules/CLAUDE.md`) is unaffected — a channel strip does not change how a
hosted plugin's channel count is checked.

The one difference is a strip's **Output** chip: the app can send a channel to the interface's other outputs (3/4,
5/6, ...) past Master, the plugin cannot (its bus layout is fixed), so the plugin hides the chip and never diverts a
strip ([output-pairs](output-pairs.md)).

## AI authorability

`ChannelStrip` and `Master` are internal-only and are in `kNonAuthorableModuleTypes`
(`Source/AI/AIStateMapper/AIStateMapperInternal.h`) — a model cannot author either directly, the same
rule that already governs `TimelineMidiSource`, `Rec Tap` and the macro port types. `validatePatch`
does not change; per the root `CLAUDE.md` invariant, it is never relaxed to raise an AI pass rate.

**Why a strip in particular cannot be model-authored.** A strip's meaning is the channel the app built
around it — its shape, its place at the end of a chain, the track it may be linked to — and its solo
flag rides in trusted extra state, where a model-supplied `soloed=true` would silence the whole mix
render-wide. A model-authored second `Master` would split the mix and defeat the solo gate on Direct.

If the goal becomes "the AI can build a channel", the correct shape is an app-side **tool or action**
— "create channel" — that the model invokes and the app executes against a validated node set, never a
patch key the model writes directly. This mirrors the same resolution
[`docs/macros/macros.md`](../macros/macros.md#ai-authorability) reached for "the AI can build a
macro".

## Related

- [`docs/macros/macros.md`](../macros/macros.md) — the macro container a channel is optionally boxed
  in, and the proxy-port and internal-only-node precedents this design follows.
- [`docs/timeline/tracks.md`](../timeline/tracks.md) — track headers, M and S controls, the timeline
  side of the track and channel relationship.
- [`docs/timeline/add-track.md`](../timeline/add-track.md) — the "Add Track" menu and every flow it
  starts.
- [`docs/architecture/audio-engine.md#audioengine`](../architecture/audio-engine.md#audioengine) —
  `ensureMasterRecordTap()`, `EpochExchange`.
  [`docs/architecture/module-base.md#bypassmute-contract`](../architecture/module-base.md#bypassmute-contract)
  — the bypass and mute contract.
  [`docs/architecture/plugin-layer.md#host-modes-audioenginehostmode`](../architecture/plugin-layer.md#host-modes-audioenginehostmode)
  — plugin host modes.
- [`docs/modules/modules.md#channel-strip-module-mixer-channel-hidden`](../modules/modules.md#channel-strip-module-mixer-channel-hidden)
  — `kRightBase`, the stereo-pair conventions a strip's output follows, and
  [`docs/modules/modules.md#voice-mixer-module`](../modules/modules.md#voice-mixer-module).
- [`docs/layout/colour-overrides.md#colour-picker-popup`](../layout/colour-overrides.md#colour-picker-popup)
  — `ColourPickerPopup`'s preview and commit split, the mechanism the track and channel colour link
  fans out.
- [`docs/control/shortcuts.md#locate-master`](../control/shortcuts.md#locate-master) — "Locate Master" and the mixer's own key bindings.
