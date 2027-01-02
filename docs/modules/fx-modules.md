# FX Modules Reference

Technical documentation for the Agent Synth effects suite.

## Stereo I/O (Dual I/O toggle)

Every FX module (and Voice Mixer outputs) processes a fixed **raw** stereo pair on channels 0/1.
That is always stereo DSP — Dual I/O is **not** a mono/stereo switch, and turning it off does not
sum to mono or drop a channel. JUCE freezes the bus layout at construction, so the UI cannot grow
or shrink the channel count — it only changes how many jacks you see:

| Dual I/O | Visible audio jacks | Wiring |
|---|---|---|
| **Off (default)** | One `"Audio"` in and out | Dragging onto the jack fans both raw L/R legs (`polyVoiceSpan == 2`). A mono source is duplicated onto both legs. |
| **On** | Separate `"Left"` / `"Right"` | Independent cables per leg — for mid/side tricks, dual-mono patches, or feeding only one side. |

CV jacks (Drive, Rate, …) keep their **raw** channel indices so presets and the AI schema stay stable;
in single-jack mode they simply shift one slot down in the visible column.

### Right borrows Left while unpatched (FRO324)

A silent source's cable on Right does not count as patching it ([audio-engine](../architecture/audio-engine.md#stereo-down-mix-fro326)). When Dual I/O is **On** and only Left is patched, Right borrows Left (the card's Right jack reads "(follows L)", dimmed) — render-time, sample-exact,
and **never a graph edge**: `AudioEngine::refreshNormalling()` (message thread, alongside the mixer
solo recount) sets a per-module atomic, and `ModuleBase::applyLeftRightNormalling()` copies raw ch0
onto `rightAudioLegChannel()` at the very top of `processBlock`, before the bypass/mute branches.
Patching Right stops the copy (Right then carries only its own source, never doubled); unpatching it
restores the borrow. This only applies to a module with a genuine stereo AUDIO input pair —
`ModuleBase::hasStereoAudioInputPair()`, true for the FX that read their input through
`mapStereoPairInput`/`mapStereoKeyInput` and for the split-block `Filter`/`VCA` (in-place at
ch0/`kRightBase`) — never for Voice Mixer's eight independent voice inputs, even though it carries
the same `dualIO` toggle for its own collapsing OUTPUT jack. A **collapsed** (non-Dual) jack is
untouched: it already fans one cable onto both raw legs, so there is nothing to borrow. See
[`docs/architecture/audio-engine.md#normalling-fro324`](../architecture/audio-engine.md#normalling-fro324)
for the Audio Output side of the same policy.

### The toggle is inherited, not registered

**A module never opts in.** `ModuleBase`'s constructor adds the `dualIO` parameter itself when the
module's channel shape says stereo — `ModuleBase::hasStereoOutputPairShape`: **≥ 2 inputs and exactly
2 outputs**, i.e. audio on raw ch0/ch1 with any further inputs being CV. That shape also gets the
collapsing output jack for free: `hasCollapsibleOutputPair()` drives `ModuleBase`'s default
`getOutputPortLabel` / `getVisibleOutputPortCount` / `mapOutputChannel`, so **a new stereo FX needs no
Dual I/O code whatsoever** — declare `ModuleBase("Foo", 4, 2)` and the toggle, the `"Audio"`/`Left`/
`Right` labels and the two-leg fan are all there.

Deliberately **output-side only**. Whether ch0/ch1 are an *input* pair cannot be inferred from the
shape — Voice Mixer's ch0-7 are eight voice inputs and the Ring Modulator's ch0/ch1 are Carrier and
Modulator, two unrelated mono jacks — so an input pair stays an explicit declaration through
`mapStereoPairInput` / `stereoInputLabel` / `stereoVisibleInputCount`.

The exceptions are stated in the constructor call, and there are only three kinds:

| `ModuleBase::StereoAudio` | Modules | Meaning |
|---|---|---|
| `Auto` (the default) | every FX, Voice Mixer, Ring Modulator | shape decides; toggle ships **collapsed** |
| `Declared` | Oscillator, Wavetable, Filter, VCA, Sampler, Drum Kit, Pluck, Mallet | a second audio leg the shape cannot see — its own `kRightBase` block, or a ch0/ch1 pair alongside further outputs. Toggle ships **split**; the module owns its jack maps. |
| `None` | Comparator, Rec Tap | the shape matches by accident. Comparator's ch0/ch1 are Signal + Threshold CV in and Gate + inverted Gate out (no audio output at all); Rec Tap is a hidden recording tap whose two channels are the take's capture pair, wired by the record flow and never patched. |

Why it moved: `addDualIOParameter()` was a call you could forget, and the Ring Modulator did ship a
stereo output pair without it — no header toggle, no Preferences row, and nothing red.
`StereoDeclaration.EveryFactoryModuleFollowsTheShapeRuleOrADocumentedException` now sweeps every
factory module against the rule plus those two tables, so a new module that needs an exception fails
the build's test run until it is listed with a reason (and
`…TheExceptionTablesHaveNoStaleEntries` fails if a listed module is renamed or stops matching the
shape). `StereoDeclaration.ANewModuleWithTheStereoShapeInheritsTheWholeToggle` pins the
zero-code-required claim, and `…RingModulatorGetsTheTogglePurelyByInheritance` pins the module the bug
was reported on.

`dualIO` is consequently parameter **index 1** on every module that carries it. Saved patches do not
care — parameters are keyed by `paramID` on both the `ModuleBase::getStateInformation` and the
`AIStateMapper` paths, and neither the id nor any module's default changed
(`StereoDeclaration.APatchSavedBeforeTheMoveLoadsWithTheSameLayout` loads a patch authored before the
move and checks every layout, including the Ring Modulator falling to its default because the patch
predates its toggle). Positional `getParameters()[n]` lookups did care, which is exactly why
[the guide](development-guide.md) forbids them: a shifted index resolves to the wrong
parameter *silently*.

Toggling Dual I/O **does not rewire existing cables away**. Raw ch0/ch1 stay connected; only jack
visibility changes. If only the left output was patched (common when the next node is Audio Output),
toggling Dual I/O on completes the pair (`L→L` / `R→R`) so the Right jack is not left hanging.
Splitting only one end of a cable still draws the Right jack: the far end's collapsed `"Audio"` jack
owns both raw legs, so the extra wire lands on that same jack rather than waiting for both modules
to split. The control is a header icon (`Icon::ModuleDualIO`, a Y-fork into two jacks) with an
on/off tooltip — not a labelled checkbox.

**Splitting hands the right leg over; collapsing hands it back.** The two directions are mirror
images, and both are `GraphEditor::completeStereoPairConnections`:

| Direction | What happens to the cable |
|---|---|
| **Split (off → on)** | The peer's right leg is wired to our new `Audio R`, **and the collapsed jack's duplicate of `Audio L` is removed from it**. While we were collapsed, one drawn cable fanned `L` onto both of the peer's raw legs; leaving that edge behind after the split sums `L+R` into the peer's right leg — +6 dB on one side, invisible, because both edges draw as the same cable. |
| **Collapse (on → off)** | A cable on a hidden right block is **re-pointed onto the surviving left leg** (same offset in the left block, so poly voice *v* pairs with voice *v*), not deleted — wherever the far end still exposes that channel. If it does not (the peer collapsed its own split block), the cable is dropped as before. |

The re-point is what keeps a collapse level across the stereo field. Without it, collapsing the
default patch's VCA dropped `VCA kRightBase → Distortion ch1` and every right channel downstream of
it rendered silence — the mix jumped left with nothing on screen to explain it. It re-points at
**unity**: `ModuleBase::panGains` keeps a centred module's left leg at full level, so the surviving
mono leg is exactly as loud as it was, and no gain compensation is applied (an equal-power law
would have made every collapse 3 dB quiet). The input side is deliberately **not** symmetric — our
left input is normally fed by the same upstream already, and re-pointing there too would sum `L+R`
into one mono jack — so an input-side cable only moves when the left leg has nothing at all.

Two rules a wiring call site has to respect, both enforced by `GraphEditor::rightAudioLegOf`:
ask `ModuleBase::rightAudioLegChannel()` for the channel (never assume ch1), and then require it to
be **reachable from a visible jack** (`GraphEditor::audioChannelReachableFromJack`). A collapsed
split-block module still reports `PortRole::Audio` on its hidden block, so the role alone is not
enough — wiring it would create a cable that is audible and impossible to unplug. A collapsed FX
pair still passes, because its one `Audio` jack owns raw ch1 through `voiceSpan == 2`.

### Splitting a split-block module that was wired mono

The table above covers a peer that *has* a right leg. When it does not — a collapsed split-block
neighbour, whose one `"Audio"` jack is its left leg alone — `rightAudioLegOf` returns -1, and the
split used to leave the toggled module's right jacks dangling. That is the reported Filter-mid-chain
case: `Audio L` in and out stayed wired, `Audio R` in and out came up empty. A module the user just
split has to arrive with **both legs wired**:

| Side | Peer has a right leg | Peer is mono-only |
|---|---|---|
| **Input** (`Audio R` in) | wire it: collapsed FX pair → its raw1, dual peer → its own `kRightBase` (never ch1) | **broadcast** — copy the channel that already feeds `Audio L` onto `Audio R` |
| **Output** (`Audio R` out) | wire it, and drop the left leg's stand-in copy | **sum** — a second cable into the same mono jack `Audio L` feeds; this applies to an FX source (Delay, Reverb...) feeding a collapsed Filter or VCA as much as to a split-block source |

"Mono-only" on the output side covers two shapes: a collapsed split-block peer (one `"Audio"` jack
that is its left leg alone) and a **dedicated mono audio input that is nobody's pair** — the Ring
Modulator's `Carrier` (ch0) and `Modulator` (ch1), whose roles differ so neither is ever a right-hand
input. The second shape needs no ch0 cable to qualify: the rewire follows whichever channel `Audio L`
is wired to. What it will *not* do is dump an audio-rate copy onto modulation CV, so a cable the user
aimed at `Cutoff` or `Rate` gains nothing from a split (`mapInputChannel` role `ModCV`, or the channel
appearing in `getModulationTargets`, disqualifies it).

Both input-side entries assume the left jack has exactly **one** feed; when it has two, the migration
rule below runs instead.

The two sides get there by different means, and the distinction matters:

- Feeding two of *our* legs from one source channel **copies** a signal — the source drives one more
  destination at the same level, so the mix cannot move. (It is the same mono→pair fan
  `resolvePolyLink` already performs for an adjacent pair, applied here to a non-adjacent
  `kRightBase` block.)
- Feeding one *peer* channel from two of our legs would **sum** them at unity in the graph, +6 dB
  while both legs carry the same signal (the usual state right after a split). Since FRO326 the
  peer **averages** a whole stereo pair landing on one input instead
  ([stereo down-mix](../architecture/audio-engine.md#stereo-down-mix-fro326)), so the split keeps
  the level where it was — the same as dragging both legs onto that jack by hand.

**The hidden block is still off limits.** The other candidate for the mono-only output case — wiring
onto the peer's hidden `kRightBase` — remains forbidden: the cable would be audible and impossible to
unplug. The summed cable instead targets the channel `Audio L` is already wired to, which is visible
by construction.

**Expanding a destination MIGRATES the sum, it does not add to it.** A summed cable is aimed at a
jack that stops existing the moment that destination splits, so before anything else is wired, an
audio input carrying **two feeds from the same upstream node** hands the second one to the new
`Audio R` — preferring the feed that comes off the upstream's right leg, so the pair lands
`L→L` / `R→R`. Without that step the sequence "split the source, then split the destination" left
three cables on one pair: `L→L`, the stale `R→L` sum, and a fresh `R→R` on top. The same step covers
two raws of one collapsed upstream jack wired onto the same input.

Two feeds from *different* modules are a mix the user built by hand: migration leaves them alone, and
because the jack is then not single-fed, the right-leg wire and the broadcast are both skipped too —
picking one of the two to pair or copy would choose a winner by cable order and leave the legs
carrying different mixes.

**Prefer a real right leg.** A copy of `Audio L` (input) or a summed second cable (output) only ever
stands in where there is no right leg to be had; the moment the peer has one, the real pair is wired
and the stand-in copy is removed. That single rule is what reconciles this with
`TogglingDualIOKeepsBothStereoLegs`, which pins the removal, and it is pinned from the other side by
`SplittingAMidChainVoiceModulePrefersRealRightLegsOverABroadcast`. Dual→dual is untouched by any of
it: both ends have real legs, so it is a plain `L→L` / `R→R` pair.

The two stand-ins undo differently, and both round-trip exactly. The input broadcast is confined to
**split-block** toggled modules: their right leg is hidden again on collapse, so
`dropHiddenRightLegConnections` removes it for free. The output sum is also added for a
contiguous-pair FX source, but only into a **collapsed split-block peer**, and only because collapse
removes it again: an FX's raw1 stays part of its collapsed jack, so on collapse
`removeSummedRightLegIntoCollapsedPeers` drops the FX's raw1 cable into the peer's one jack when raw0
already feeds the same channel. Collapsed, a Delay wired to a VCA carries only raw0 (a drawn cable never
puts raw1 on a mono jack), so the sum is always the toggle's own. The toggle matrix is
`DualIOToggleMatrix` in `GraphEditorDualIOFxRightLegTests.cpp`.

The destination toggle is the mirror: collapsing a split peer that a Dual I/O source's Right output
feeds re-points that cable onto the peer's surviving jack as a summed second cable
(`dropHiddenRightLegConnections`, input branch; `DualIOPeerCollapseMatrix`), and one undo restores both.

Confined to the toggle handler on purpose: flipping Dual I/O is an explicit action on one module,
whereas `resolvePolyLink` governs manual cable drags and smart-connect, where a split-block pair
stays left-leg-only. Nothing here widens that. The rewire rides inside the parameter gesture's own
snapshot, so it is **one undo step** with the toggle
(`SplittingAMidChainVoiceModuleIsOneUndoableStep`).

Wavetable and Sampler used to keep permanent `Audio L` / `Audio R` jacks. Since issue #219 they are
on this toggle too, along with Oscillator, Filter and VCA — see below for what "off" means on a
module whose right leg is not the contiguous ch0/ch1 pair. The Ring Modulator joined the toggle
later, having shipped with permanent `Left`/`Right` output jacks that no preference could reach.

### Split-block modules share the toggle, not the channel layout

Every stereo-capable module has the Dual I/O toggle — the FX, Voice Mixer's output, and (since
issue #219) Oscillator, Wavetable, Filter, VCA and Sampler. What differs is where the right leg
lives, and that changes what "off" means:

| Layout | Modules | Dual I/O off |
|---|---|---|
| **Contiguous pair** (raw ch0/ch1) | FX, Voice Mixer out, Ring Modulator out, Sampler | One `"Audio"` jack **owning both raw legs** — a mono source fans onto L and R. |
| **Split block** (`kRightBase`) | Filter, VCA; Oscillator and Wavetable in poly mode | One `"Audio"` jack carrying the **left leg only**; the right block is hidden and unpatchable. |
| **Split block, two-leg output jack** (`kRightBase`, jack `voiceStride`) | Oscillator and Wavetable in mono mode (output) | One `"Audio"` jack **owning both raw legs**, `0` and `kRightBase` apart, so one cable carries Width and Pan ([width on a single cable](oscillator-voice.md#width-on-a-single-cable)). Collapsing hides nothing; a saved left-leg fan is re-pointed on load. |
| **Split block, two-leg jack** (`kRightBase`, jack `voiceStride`) | Channel Strip (input of a stereo strip, main output of every strip) | One `"Audio"` jack **owning both raw legs**, `0` and `kRightBase` apart; nothing is hidden, so no cable is re-pointed or dropped. |

Voice Mixer and Ring Modulator are **output-only**: their input jacks are not a stereo pair (eight
voice inputs; Carrier + Modulator + three CV), so only the output pair collapses. On the Ring
Modulator that also means raw ch1 must keep a non-`Audio` input role — it is the Modulator jack, and
calling it audio would make `rightAudioLegChannel()`'s ch1 look like an input right leg, so the Dual
I/O toggle would wire a neighbour's `Audio R` into the modulator input.

The split-block modules cannot collapse the FX way: a collapsed jack can only fan to *adjacent* raw
channels, and their right leg deliberately sits above the mod-CV inputs because ch1 is Waveform /
Position / Cutoff / gain CV. So on those modules the toggle picks between "one jack, left leg" and
"two jacks". Collapsed, their jack layout is exactly what it was before #219 — a Filter shows
`Audio`, `Cutoff`, `Resonance`, `Drive` again.

Two consequences worth knowing:

- Collapsing a split-block module **unhooks its right leg** (`GraphEditor::dropHiddenRightLegConnections`, reached from `completeStereoPairConnections`), because an invisible jack cannot be unplugged — re-pointing each cable onto the surviving left leg where the far end still exposes it, and dropping it where it does not (see the split/collapse table above). Collapsing an FX module unhooks nothing — its collapsed jack still owns both legs.
- Merge-mode auto-connect (and smart-connection drops onto a mono destination) wires `Audio L` only, matching what Wavetable has always done.

Anything pairing two modules' legs must ask `ModuleBase::rightAudioLegChannel()` rather than
assuming ch1 — on a voice module ch1 is CV, and wiring it as audio corrupts the patch.

**Preferences → "Split Left/Right jacks"** applies in both directions to modules already on the
canvas *and* to anything created afterwards, overriding each module's own default. Scoping it to new
modules only made it look broken — the obvious way to check a setting is to flip it and watch the
patch in front of you, which never changed. "New" includes the instrument and insert FX that
"Add Track" builds (docs/timeline/add-track.md#leftright-jacks-preference); track presets keep their saved jacks.

**Preferences → "Per-module I/O defaults..."** sits next to the toggle above (same row) and opens a
popup listing every module type from the table above (FX plus Oscillator, Wavetable, Filter, VCA,
Sampler and Voice Mixer). That list is **derived, never hand-written**:
`AIStateMapper::dualIOCapableModuleTypes()` probes the module factory once and keeps every type whose
module answers `ModuleBase::hasDualIOParameter()`, and `PreferencesSettingsTab::getDualIOModuleTypes()`
is a thin wrapper over it. It used to be a literal list, and the Ring Modulator was missing from it —
the module had a stereo output pair, the popup had no row for it, the global toggle skipped it, and
nothing in the build noticed. A module that gains the toggle now appears with no second edit — and
since the toggle itself is inherited from the channel shape (below), a new stereo FX reaches this
popup without anyone writing a line of Dual I/O code;
`PreferencesSettingsTabTest.DualIOModuleTypesIsDerivedFromTheModulesThemselves` and
`…EveryDualIOCapableTypeReachesBothThePopupAndTheNewModulePath` walk the factory and check both
consumers (the popup rows and `applyDefaultDualIOForNewModule`) for every type on it, and
`ModuleComponentTest.DualIOHeaderButtonOnEveryStereoCapableModule` checks the header control.
Each row is a 3-state choice — Follow global (the default), Always on,
Always off — that overrides the global toggle for just that type. Unlike the global toggle, this is
**new-modules-only**: it does not re-lay modules already on the canvas, and there is no per-module
counterpart to `applyDualIOToExistingModules`. Both are read from the same place,
`GraphEditor::applyDefaultDualIOForNewModule`, called once from `addModuleAtCanvasPosition` when a
module is created — an override wins when the two disagree; a type with no override falls through
to the global toggle. Persisted as one `ApplicationProperties` key,
`"dualIOPerModuleDefaults"`, holding a compact JSON object (`{"Reverb": true}`) — a type absent
from the object follows the global default. `PreferencesSettingsTab::loadDualIOPerModuleOverrides`
is the one parser, used by the tab itself and by `MainComponent` to push the map into the real
`GraphEditor` at startup, the same as it re-reads `"defaultDualIOForNewModules"` there.

It is also applied once at startup, to the patch the app opens with — `MainComponent::
applyStoredDualIOPreferenceToPatch()`. That has to run **after** `AudioEngine::initialise()`, which
is what builds the default preset: the preset loader constructs its modules knowing nothing about
preferences, so they come up on their constructor defaults, and the voice modules default to dual.
Restoring the preference without this step left a user who had chosen single jacks with a split
Oscillator and Filter on every launch.

Two paths deliberately do NOT re-lay the patch: `PreferencesSettingsTab::setGraphEditor` (called
every time the Settings window opens — otherwise it would collapse jacks the user had just split by
hand), and the plugin, whose graph holds a host-restored session where each module carries its own
saved `dualIO` value. A patch the user saved carries that value too, so reloading their own work
keeps its layout; the preference governs the factory patch.

Known rough edge: collapsing frees a jack row, so a card gets ~20px shorter (and taller again when
split). Making the toggle height-neutral means reserving the dual-layout gutter in both states,
which would add a row of blank gutter to all twelve FX — they default to collapsed — and force
another rebake of the factory preset rows. `ModuleBase::getReservedInputPortCount` /
`getReservedOutputPortCount` compute the reserved counts if a follow-up wants to make that trade.

See [`modules.md § Oscillator`](modules.md#oscillator-module) and
[`§ Filter`](modules.md#filter-module) for the channel maps.

## Output Level (shared stage)

Modules whose output is **audio** carry a `Level` parameter (`outputLevel`, linear 0.0–1.0, default 1.0) so their output can be scaled without patching a VCA into the chain. Provided by `ModuleBase` as three opt-in pieces:

| Piece | Where to call it |
|---|---|
| `addOutputLevelParameter()` | in the ctor, **after** all of the module's own `addParameter()` calls |
| `prepareOutputLevel(sampleRate)` | in `prepareToPlay` — sets up the 10 ms anti-click ramp |
| `applyOutputLevel(buffer, numAudioChannels)` | at the **end of the normal `processBlock` path** |

Adopting modules: **Distortion, Delay, Reverb, Chorus, Phaser, Flanger, Filter, Bitcrusher, Pitch Shifter, Ring Modulator, Gate**.

**This is a standing rule, not a one-off.** Every *new* module whose output carries audio must have a level control — the shared stage here, or its own `level`/`gain` parameter. `Tests/Modules/ModuleAdoptionTests.cpp` enforces it: it classifies every module the factory can build into one of three buckets (shared stage / own parameter / no level by design, with a rationale), and a new module that nobody classified fails `EveryFactoryModuleIsClassified`. A renamed or deleted module fails `ClassificationTableHasNoStaleEntries`. So the decision cannot be skipped — only made explicitly.

Rules that make this safe:

- **Opt-in, never in the `ModuleBase` ctor.** "Gain" is wrong on pitch/gate CV outputs — scaling a V/oct pitch CV transposes it, and scaling a gate drops it under the `> 0.5f` trigger threshold that ADSR uses. Sequencer, ADSR, LFO, Poly MIDI, MIDI Keyboard and External MIDI therefore do **not** adopt it. Attenuverter does not either — it already *is* a gain/polarity stage.
- **Added last in the parameter list among value params.** Appending keeps every existing index pointing at the same parameter, so Level stays the last of the module's own controls (only `muted` and the base's shared `mix` / `pan` follow it). The Dual I/O toggle is *not* in this list any more — `ModuleBase`'s constructor adds it at index 1 (see § Stereo I/O), which is what made the repo-wide rule "look parameters up by ID, never `getParameters()[n]`" concrete. Pinned by `OutputLevelTests.LevelParameterIsAddedLast` and `…AttenuverterKeepsAmountAtParameterIndexOne`.
- **Modules that already have a level/gain parameter do not get a second one** — Oscillator, LFO, Noise and Voice Mixer have `level`; VCA has `gain` (labelled Level, in percent); Limiter has `inputGain`; Compressor has `makeupGain`.
- **`numAudioChannels` excludes CV.** Only the leading audio channels are scaled; CV input channels are left for the module's own clearing logic. Filter passes `8` in poly mode and `1` in mono.
- **Bypass/mute contract is unchanged.** `applyOutputLevel` is never reached on the bypass branch (dry pass-through stays untouched, so Level cannot silence a bypassed module) nor on mute (already cleared). See [`architecture/module-base.md#bypassmute-contract`](../architecture/module-base.md#bypassmute-contract).
- **It is an output stage, not an insert.** Delay applies it after the feedback write, so lowering Level does not starve the repeats; Reverb applies it after the Mix crossfade, so Mix still sets balance and Level sets absolute loudness.

**A cable can land on Level.** A module that opts in passes a channel, `addOutputLevelParameter(1.0f, channel)`, and appends the target after its other channels, so no saved cable moves. The target is knob-only: the cable lands on the Level knob or fader and no gutter jack appears. CV is read once per block before the module renders (modules clear their CV channels) and sets the smoother's target under the [normalised convention](modulation.md#cv-in-normalised-units), so the knob's number stays where it is while the ring moves. With nothing on the channel the target is the parameter itself. Channels: Delay 5, Reverb 8, Chorus, Phaser and Flanger 7, Distortion 4, Bitcrusher 6, Pitch Shifter 8, Ring Modulator 5, Gate 9, Filter 32. Bypass still passes the dry input.

## Mix and Pan (shared stage)

Every audio-processing module can carry a `Mix` and a `Pan`, applied by `ModuleBase` after the module's own render (`Source/Modules/ModuleOutputStage.cpp`), in the same output stage as the [click-free bypass and mute transition](../architecture/module-base.md#the-transition-around-the-two-branches). Both are opt-in in the module's constructor, after `addMuteParameter()`, so existing parameter indices do not move:

| Call | Parameter | Range | Default |
|---|---|---|---|
| `addMixParameter()` | `mix` ("Mix") | 0..1 | 1 (all wet) |
| `addPanParameter()` | `pan` ("Pan") | -1..1 | 0 (centre) |

- **Mix** blends the dry input of the audio legs back in: `out = dry * (1 - mix) + wet * mix`. It is carried by **Filter, Compressor, Gate and Parametric EQ**. Every FX that already has its own `mix` (Bitcrusher, Chorus, Delay, Distortion, Flanger, Phaser, Pitch Shifter, Reverb, Ring Modulator) keeps it and takes no second one. The **Limiter** has none: its lookahead latency would delay the wet against the dry and comb-filter the blend, and the same rule keeps Mix off any module that reports latency (`getLatencySamples()`).
- **Pan** is a balance control on the left and right legs, using `ModuleBase::panGains` (centre leaves both legs at unity; moving away only attenuates the far leg). It is carried by the four modules above, every FX with its own Mix, and the Limiter. It acts only where the module has a right leg (`rightAudioLegChannel()`).
- **Dual I/O collapsed.** A contiguous-pair FX (raw ch0/ch1) still balances its two legs, which travel together on the one Audio jack: a stereo destination hears the balance, a mono input sums or averages the pair and hears none. A split-block module (Filter) collapsed to one jack has only its left leg on a jack, so a balance would just fade that leg out (silent at full right); there Pan rests and the sound is never silenced. Split the jacks to pan it.
- **Smoothed** over 10 ms, so a knob move or an automation write never zippers.
- **A Left-only patch still pans.** While the right input leg is empty and the left is not, the output stage lends the left leg to the right in proportion to |Pan| before the module renders (`ModuleOutputStage::fillRightForPan`). Centre is untouched (bit-identical), the far leg grows from zero as the knob moves, and at full right or full left all the sound lands on that side instead of vanishing. It does nothing while bypassed or muted, or once Right is patched or normalled. `ModulePanAudible.EveryPanKnobMovesTheSoundAndNeverSilencesIt` sweeps every factory module with a Pan knob across jack mode, input shape and Pan -1/0/+1.
- **At rest it costs nothing and changes nothing**: Mix 1 and Pan 0 skip the stage, and the output is bit-identical to the module's own render. `ModuleMixPanTests.AtRestTheOutputIsBitIdenticalToTheModulesOwnRender` pins it.
- **Bypass and mute win.** A bypassed module passes its dry input through untouched whatever Mix and Pan are, and a muted one stays silent at any Mix. During the bypass transition the wet signal carries Mix and Pan while it fades to the untouched dry.
- **Take a cable.** `addMixParameter(channel)` and `addPanParameter(channel)` append a knob-only target exactly as Level does. Pan: Delay 6, Reverb 9, Chorus, Phaser and Flanger 8, Distortion 5, Bitcrusher 7, Pitch Shifter 9, Ring Modulator 6, Gate 11, Filter 34, Compressor 11, Limiter 6, Parametric EQ 16. Shared Mix: Gate 10, Filter 33, Compressor 10, Parametric EQ 15. Any CV off the knob's value leaves the idle path for that block, and with nothing patched a module stays bit-identical. They stay automatable and MIDI-learnable too.
- **Gain.** Both sit in `ModuleGainAudit`: neither can raise the output above the louder of dry and wet.

On a card, every module that blends shows its Mix: Filter in an Output section (with Pan), Compressor and Gate as a footer fader (Gate above Level), the Parametric EQ as a knob beside its Output trim, and the FX with their own Mix in their main row. Pan is placed only on Filter, so elsewhere it sits in the card's "More controls" row. The Limiter has no Mix by design: its lookahead delays the wet path, so a blended dry signal would be misaligned (Ableton's and FabFilter's limiters have none either).

**One blend control (FRO1084).** Every module that mixes dry and wet has exactly one control for it: id `mix`, label "Mix", shown as a percent, CV jack "Mix". Delay, Chorus, Phaser, Flanger, Distortion, Bitcrusher, Pitch Shifter, Ring Modulator and Reverb keep it in the module (so Level can follow it); Filter, Compressor, Gate and Parametric EQ get it from this stage. No module has a second one, and no module has separate Dry and Wet faders (the Reverb lost its pair; see [Reverb](#reverb-module)).

## Distortion Module
- **Algorithm**: Three waveshaper types selectable via the Type parameter:
  - **Soft** (type 0): Rational waveshaper `f(x) = x * (1 + k) / (1 + k * |x|)` where `k = drive - 1`. Gain-neutral at `k=0`; increasingly compressed at higher drive values. This is NOT a tanh curve.
  - **Hard** (type 1): Hard clipper — scales input by drive then clips to a threshold that tightens as drive increases.
  - **Foldback** (type 2): Folds the signal back at a fixed threshold of ±0.8 after scaling by drive.
- **Oversampling**: Configurable oversampling mode (Off, 2x, 4x) using FIR equiripple half-band filters (`filterHalfBandFIREquiripple`) to reduce aliasing. A latency-compensation delay line keeps the dry signal aligned for wet/dry mixing. Default is 2x (backward-compatible).
- **Makeup Gain**: Automatic dynamic makeup gain (computed per-block from RMS ratio of dry vs. wet, clamped 0.01–1.0 linear, 50 ms smoothing). A silent block holds the last gain, and for the first 100 ms after 20 ms of silence (or after prepare, bypass or mute) the gain follows a 10 ms measure of the note with no slow ramp, so a note after a pause keeps its own envelope, no hotter and no duller (`DistortionOnset.*`). Not a user-visible parameter.
- **Parameters**: Drive (1–20), Mix (0–1), Type (Soft/Hard/Foldback), Oversampling (Off/2x/4x), Level (0–1). Level is applied after the wet/dry mix and before the scope push, so the visualiser shows the real output.
- **CV Inputs**: Drive (ch2), Mix (ch3).

## Ring Modulator Module
- **Algorithm**: Parker diode-ring (DAFx-11). Four parallel piecewise-quadratic diode approximations
  `out = d(m + c/2) + d(-m + c/2) - d(m - c/2) - d(-m - c/2)`. This is **not** a clean multiply — Math's `Mult` output already covers that. The diode dead-zone is what gives the metallic, gated, bell-like character.
- **Drive is level-neutral**: both inputs are scaled by Drive before hitting the diode curve, then the result is divided back down by the same Drive (`diodeRing(c*drive, m*drive, vb, vl) / drive`) — Drive pushes the diodes harder into their nonlinearity (more saturation/character) without changing output loudness. Before this normalisation, `diodeRing` is linear above the breakpoint `vl`, so an unnormalised Drive was an uncompensated gain of up to 8x (+18 dB) for a same-signal carrier/modulator patch; `drive = 1` is bit-identical to the pre-fix behaviour either way. Pinned by `Tests/FX/RingModulatorGainTests.cpp`.
- **Oversampling**: Same real-time-safe scheme as Distortion. `Off` / `2x` / `4x` (default `2x`); both oversamplers are pre-allocated in `prepareToPlay` and swapped via an `AudioProcessorParameter::Listener`. A latency-compensation delay line keeps the dry carrier aligned for wet/dry mixing. Oversampling is excluded from `getModulationTargets()`.
- **I/O**: Carrier (ch0), Modulator (ch1), Mix CV (ch2), Drive CV (ch3), Character CV (ch4). Stereo out is the mono ring-mod result duplicated to Left/Right. Dry is the unprocessed carrier. No internal carrier oscillator — patch an Oscillator into Carrier.
- **Bypass emits the CARRIER on both legs**, not "both raw channels untouched". This module's dry path is defined by its own `mix = 0` (ch0 duplicated onto both output legs), and ch1 is the Modulator *input* — so a plain early return left a bypassed Ring Modulator emitting whatever was patched to Modulator, hard right, with silence on the left. That reached a user as "I only hear the right side, out of a module I disabled". Bypass therefore copies ch0 onto ch1 and clears the CV block; with nothing on Carrier a bypassed Ring Modulator is silent. Pinned by `RingModulatorModuleTest.BypassEmitsTheCarrierOnBothLegsNotTheModulator` and, at graph level, `AudioRenderingTest.BypassedRingModulatorDoesNotLeakItsModulatorInputToTheRight`. The dry pass-through itself is still by design — what was wrong was *which* signal this module calls dry.
- **Dual I/O**: **output-only** (the Voice Mixer's shape, not the usual FX one — the input pair is Carrier + Modulator, two unrelated mono jacks). Off by default like every other FX: one `"Audio"` jack owning raw ch0/ch1, split into `Left`/`Right` when on. Purely a jack-layout change — both legs already carry the same wet signal, so `RingModulatorModuleTest.DualIODoesNotChangeWhatItRenders` pins the DSP as untouched. The input map is deliberately left on `ModuleBase`'s default so ch1 (Modulator) never reports `PortRole::Audio`; see § Stereo I/O for why that matters.
- **Parameters**: Drive (0.5–8, default 1), Mix (0–1, default 1), Character (0–1, default 0.5), Oversampling (Off/2x/4x), Dual I/O (layout toggle), Level (0–1). Character maps the diode forward-bias / linear-region breakpoints (`vb` / `vl`) from near-clean multiply (`vb≈0.02`, `vl≈0.05`) to hard gated (`vb≈0.5`, `vl≈1.0`). Parker's typical `vb≈0.2` / `vl≈0.4` sits at the default.
- **CV Inputs**: Mix (ch2), Drive (ch3), Character (ch4). Every continuous parameter has a CV jack; Oversampling does not.

## Delay Module
- **Type**: Stereo feedback delay.
- **Technique**: Fractional delay line with linear interpolation for smooth "time" parameter changes.
- **Parameters**: Time, Feedback, Mix, Sync (the Sync caption button), Time Div, Ping-Pong, Level (0–1). Level sits outside the feedback path — the delay line stores the pre-level signal.
- **Tempo sync** (`tempoSync`, default off; `timeDiv`, default 1/4): on, the delay time is the chosen note division of the transport tempo (120 BPM with no host tempo) instead of the Time knob, using the same division list (straight, triplet "1/8T" and dotted "1/8D" values, picked in the [note-length menu](../layout/note-length-menu.md); `legacyChoiceCount` 8 for old plugin-host blobs) and tempo source as the LFO and ADSR (`synth::envelopeNoteDivisions`). Time and its CV are ignored while synced. The result goes through the same retarget as the Time knob (below), so toggling or a tempo change crossfades rather than clicks, and is held to the Time knob's 1–1000 ms range because the delay line is 1 s long (1/1 below 240 BPM and 1/2 below 120 BPM play at 1 s). Tempo is read once per block.
- **Ping-pong** (`pingPong`, default off = the plain stereo delay): the input is summed to mono into the Left line only, and each line feeds the other, so the first echo lands on Left, the second on Right, the third on Left. Dry keeps its own stereo image; only the echoes bounce. Feedback sets the level of each hop. Neither switch has a CV jack.
- **CV Modulation**: Time (ch2), Feedback (ch3), Mix (ch4) under the [normalised convention](modulation.md#cv-in-normalised-units), read once per block into the smoothing targets (a small move of Time rides its 50 ms ramp, which keeps a modulated time from zipping; a jump crossfades, below). These three were declared as targets while the module declared only two input channels, so the jacks did not exist and nothing could be patched into them — `ModulationTargetBindingTests` now pins every target's channel against the declared inputs. CV channels are cleared on the way out, on bypass too.
- **Smoothing**: a move of Time (the knob, its CV or a tempo-synced division) smaller than 20 ms from where the read head is glides over 50 ms, so a modulated time bends the pitch a little. A larger move **crossfades** instead: the old read position fades out and the new one fades in over 25 ms (equal power, both taps read the same line), so a jump from 1 ms to 1000 ms is one short blend, not a pitch sweep or a step. A jump that arrives during a crossfade waits for it to end. The crossfade only runs while it is needed; at rest each sample reads one tap exactly as before.
- **Coming back from bypass or mute**: the line is not written while the module is bypassed or muted, so the first block after the toggle clears it (and the repeats in it). What is written into the line then fades in over 10 ms, so the first echo arrives as a ramp, not a step. The module resumes from silence, and the output stage's fade carries the level from the dry signal (or from silence) to the new wet signal, instead of playing echoes of what it heard before the toggle.

## Reverb Module
- **Type**: Algorithmic stereo reverb.
- **Implementation**: Uses standard Schroeder/Freeverb-inspired techniques for lush acoustic simulation.
- **Parameters**: Room Size, Damping, Mix, Width, Pre-Delay, Level (0–1). One **Mix** (`mix`, 0 % dry to 100 % reverb tail, default 30 %, shown as a percent) like every other blending effect; Level scales the crossfaded result. Before FRO1084 the Reverb had separate Wet and Dry faders; leading plug-ins (Ableton, Valhalla, FabFilter, Serum) use one blend control, and separate dry and wet levels only appear for parallel compression.
- **Mix law**: the `juce::Reverb` inside runs wet-only at unity tail gain (its own `wetScaleFactor = 3.0` is cancelled by feeding it `wetLevel = 1/3`), and the module crossfades `out = mix * tail + (1 - mix) * dry` with a 10 ms smoother. Mix 100 % is the bare tail bit for bit (`ReverbMix.FullMixIsTheBareTailBitForBit`), Mix 0 % the input untouched. Because nothing is scaled above unity any more, the Reverb no longer needs the `ModuleGainAudit` allow-list entries (+8.91 dB and +7.77 dB) it carried with Wet/Dry.
- **Pre-Delay** (`preDelay`, 0–250 ms, default 0): a delay line in front of the reverb's wet path only; the dry signal is never delayed. The time is smoothed over 50 ms like Delay's Time. Its CV is Pre-Delay (ch7), below.
- **CV Modulation**: Size (ch2), Damping (ch3), Mix (ch4), Width (ch6) and Pre-Delay (ch7) under the [normalised convention](modulation.md#cv-in-normalised-units), read once per block (`juce::Reverb` takes its parameters per block and ramps them itself). Raw channel 5 was the Dry jack: it stays so no saved cable moves, is `isReservedInputChannel` and draws no jack, so Width, Pre-Delay, Level and Pan sit one jack earlier than their raw channel. CV channels are cleared on the way out, on bypass too.
- **Old projects (Wet/Dry migration)**: a saved node (project, preset, snapshot or AI patch) with `wet`/`dry` and no `mix` loads through `ReverbModule::adoptLegacyParams`: with `a = 2 * dry` and `b = 3 * wet` (JUCE's own factors, which the old output was `Level * (a * in + b * tail)` through), `mix = b / (a + b)` and `Level = Level * min(1, a + b)`. A pair that sums to 1 or less sounds the same as before; a larger sum lands quieter by `1 / (a + b)`. The old defaults (0.33 / 0.4, sum 1.79) land 5.06 dB quieter, the accepted cost of dropping the makeup gain (Tal, 2026-11-13, option B, pre-v1). An old node with only `wet` takes the old Dry default 0.4 and the reverse. A plugin-host module-state blob with `wet`/`dry` attributes takes the same path (`setStateInformation`). `isLegacyParamId` lets the AI patch validator accept `wet` and `dry`, so a patch written against the old format still applies. An automation lane or MIDI Remote binding on `wet` follows the Mix (`synth::currentParamId`, `Source/Modules/LegacyParamIds.h`); one on `dry` has no counterpart and stays dangling, like any binding to a parameter a module no longer has. Pinned by `ReverbMix.*`.

## Chorus Module
- **Implementation**: `juce::dsp::Chorus<float>`.
- **CV Modulation**: Rate (ch2) and Depth (ch3) — CV is sampled per block (RMS-gated) and added to the smoothed parameter value (Rate: `cv * 5 Hz`). Centre Delay (ch4), Feedback (ch5) and Mix (ch6) follow the [normalised convention](modulation.md#cv-in-normalised-units), read once per block into the `juce::dsp::Chorus` setters. Every continuous parameter has a jack; each jack names its knob via `paramId` ("Rate" → `rate`, i.e. the "Rate" knob).
- **Parameters**: Rate (0.1–10 Hz), Depth (0–1), Centre Delay (1–30 ms), Feedback (-1–1), Mix (0–1), Level (0–1).
- **Smoothing**: Centre Delay is smoothed over 50 ms and applied per sample while it glides — `juce::dsp::Chorus` adds it straight onto the modulated read position and takes one value per call, so while the smoother runs the block is processed two samples at a time (`synth::processWithCentreGlide`, `Source/Modules/FX/ChorusCentreGlide.h`) and a jump becomes a short glide. At rest it is one plain call. Feedback and Mix are already ramped inside `juce::dsp::Chorus` (a per-channel `SmoothedValue` and a `DryWetMixer`); smoothing them again here would only add lag.
- **Feedback can exceed unity gain**: Feedback (-1 to 1) drives `juce::dsp::Chorus`'s internal comb-filter loop; near its extremes a steady tone can build up well past unity before this module's own wet/dry mix and Level stage. `ModuleGainAudit` measured a worst case of +18.90 dB (Feedback at its maximum, continuous test tone) -- allow-listed in `Tests/Engine/GainStaging/ModuleGainAuditTests.cpp` as expected feedback/resonance behaviour, not a gain-control bug.

## Phaser Module
- **Implementation**: `juce::dsp::Phaser<float>`.
- **CV Modulation**: Rate (ch2) and Depth (ch3) — CV is sampled per block (RMS-gated) and added to the smoothed parameter value (Rate: `cv * 10 Hz`). Centre Freq (ch4), Feedback (ch5) and Mix (ch6) follow the [normalised convention](modulation.md#cv-in-normalised-units), read once per block into the `juce::dsp::Phaser` setters; Centre Freq CV rides on top of the multiplicatively smoothed base, so a knob move still ramps while the CV steps.
- **Parameters**: Rate (0.1–20 Hz), Depth (0–1), Centre Freq (200–10 000 Hz, equal octaves per equal knob travel; saved values keep their hertz), Feedback (-1–1), Mix (0–1), Level (0–1).
- **Smoothing**: Centre Freq is smoothed multiplicatively over 50 ms (a block at a time) — it is the allpass bank's cutoff, so stepping it swaps every stage's coefficients at once. Feedback and Mix are already ramped inside `juce::dsp::Phaser`.
- **Feedback can exceed unity gain**: Feedback (-1 to 1) drives `juce::dsp::Phaser`'s internal allpass loop; either polarity can resonate, and near the extremes a steady tone builds up well past unity before this module's own wet/dry mix and Level stage. `ModuleGainAudit` measured its worst case of +13.56 dB at Feedback's minimum (-1), not the maximum -- allow-listed in `Tests/Engine/GainStaging/ModuleGainAuditTests.cpp` as expected feedback/resonance behaviour.

## Compressor Module
- **Implementation**: `juce::dsp::BallisticsFilter<float>` peak envelopes (one per leg) driving the same gain law `juce::dsp::Compressor<float>` uses; `CompressorModule::GainLaw` holds the law.
- **Knee** (`knee`, 0-24 dB, default 0): width of a soft knee centred on the Threshold. 0 is the hard knee — the gain law is exactly `juce::dsp::Compressor`'s, so a patch saved before Knee existed renders **bit for bit** as it did (pinned by `CompressorKnee.ZeroKneeRendersExactlyWhatJuceCompressorDid`). Above 0 the standard quadratic soft knee applies: with the level `x` dB, the threshold `T` and the width `W`, reduction is `0` below `T - W/2`, `(1/ratio - 1) * (x - T + W/2)^2 / (2W)` inside the knee and `(1/ratio - 1) * (x - T)` above `T + W/2`. So a soft knee eases in *earlier* than the hard one (it already takes about 1.1 dB at the threshold itself for a 12 dB knee at 4:1) and rejoins the hard curve at the knee's upper edge. Smoothed over 10 ms like Threshold and Ratio, since it shapes the same gain law. Knee CV is ch9 (see below).
- **Gain-reduction meter source**: the module implements `GainReductionMeterSource` (`Source/Modules/GainReductionMeterSource.h`), the dynamics counterpart of `ThresholdMeterSource`: `getGainReductionDb()` is a lock-free atomic read of the deepest reduction in dB (positive, 0 = untouched) the audio thread saw in the last block, held and decayed at 40 dB/s so a UI poll does not miss a transient (`synth::GainReductionMeter`). Bypass and mute read 0. The Compressor card shows it in the `gainReduction` view (`GainReductionMeterComponent`). Pinned by `CompressorGainReduction`.
- **Makeup Gain**: Manual, user-controlled. Range: -20 to +40 dB, default 0 dB. Applied per-sample with 5 ms smoothing after the compressor. There is no automatic gain compensation.
- **CV Modulation**: Threshold (ch2), Ratio (ch3), Attack (ch4), Release (ch5), Makeup (ch6), and Knee (ch9, appended after the Key pair so the Key channels keep ch7/ch8), all under the [normalised convention](modulation.md#cv-in-normalised-units) and read once per block (the CV offset is held for the block; it rides on the per-sample smoothed base). Threshold/Ratio CV sits on top of the smoothed base, so a knob move still ramps while the CV steps. Only the audio pair is processed — the CV block behind it is not audio; CV channels are cleared on the way out, on bypass too.
- **Parameters**: Threshold (-60–0 dB), Ratio (1–20), Attack (0.1–200 ms), Release (10–1000 ms), Makeup Gain (-20–+40 dB), Knee (0–24 dB).
- **Smoothing**: Threshold, Ratio and Knee are smoothed over 10 ms and, while any of them moves, the gain law is re-derived **every sample** (`stepMotion`; per sample rather than per small sub-block because a 4 dB gain step at a sub-block edge is itself a click); both set the gain computer, so stepping either would step the applied gain reduction. Attack and Release are smoothed too, multiplicatively over 20 ms (evenly in log terms), and the detector coefficients are recomputed per sample while they move, so a jump from 200 ms to 0.1 ms retunes the follower over a few milliseconds instead of switching it in one sample. At rest none of this runs and the loops are the plain block-constant ones.
- **Key input (sidechain)**: a stereo Key pair appended after the CV block, on raw ch7/ch8 — one collapsing "Key" jack with Dual I/O off, "Key L"/"Key R" when split. Patch a kick into a bass Compressor's Key and the bass ducks on every hit. The detector **listens to the key only while a cable reaches a Key jack**; unplug it and the Compressor detects on its own audio again through the unchanged unkeyed DSP (a never-keyed Compressor's output is bit-identical to before the Key input existed; each detector restarts from rest when the key is plugged or unplugged). Keyed, the detector is ONE envelope driven by `max(|Key L|, |Key R|)` (the same peak ballistics and gain law as `juce::dsp::Compressor`) and its gain is applied to both legs of the module's own audio, so a mono key on Key L alone still ducks the whole image. Unkeyed it keeps the original per-leg detector. Connectivity is never inferred from level (a silent kick between hits is still plugged): the engine publishes it from the message thread — see [Key inputs](#key-inputs-sidechain) below. No latency is added; graph delay compensation aligns the key path.

## Flanger Module
- **Implementation**: `juce::dsp::Chorus<float>` configured for flanger character by constraining the centre-delay range to 1–5 ms (versus Chorus's 1–30 ms). Default centre delay is 2 ms.
- **CV Modulation**: Rate (ch2) and Depth (ch3) — CV is sampled per block (RMS-gated) and added to the smoothed parameter value (Rate: `cv * 2.5 Hz`). Centre Delay (ch4), Feedback (ch5) and Mix (ch6) follow the [normalised convention](modulation.md#cv-in-normalised-units), read once per block into the `juce::dsp::Chorus` setters; Centre Delay is still floored at 1 ms after modulation.
- **Parameters**: Rate (0.05–5 Hz), Depth (0–1), Centre Delay (1–5 ms), Feedback (-1–1), Mix (0–1), Level (0–1).
- **Smoothing**: same as Chorus — Centre Delay glides over 50 ms, applied per sample while it moves; Feedback and Mix left to `juce::dsp::Chorus`'s own ramps.
- **Coming back from mute or bypass**: the delay line does not run while the module is muted or bypassed, so the first block back resets it (silent line, no feedback, Mix restarting from 0 and ramping up with `juce::dsp::Chorus`'s own 50 ms ramp so the first echoes fade in) rather than playing what it held before. Chorus does the same.

## Limiter Module
- **Implementation**: `juce::dsp::Limiter<float>`'s own algorithm, written out in the module (two `juce::dsp::Compressor` stages, a smoothed output volume, a hard clip at ±1) so the gain the stages take is visible to the meter. It renders sample for sample as `juce::dsp::Limiter` does — pinned by `LimiterCeiling.DefaultRendersExactlyWhatJuceLimiterDidEvenAboveFullScale`.
- **Ceiling** (`ceiling`, -24–0 dBFS, default 0): a brickwall stage after the limiter. One linked gain pulls the louder leg down at once to the ceiling and releases over the Release time, so the output never exceeds it. **At 0 dBFS the stage is out of the path**: the limiter's own clip already makes 0 dBFS the ceiling today, and a patch saved before Ceiling existed renders bit for bit as it did. The ceiling glides over 10 ms (exponentially, evenly in dB) and the limit follows the glide sample by sample, so a jump from 0 to -24 dBFS is a short fall of the clamp rather than one step, and the output never exceeds the ceiling as it is at that sample; a higher ceiling is given back over the release. Moving it back to 0 lets the gain drift to unity first rather than snapping. At rest (and in Master's safety limiter) the ceiling is a constant and the loop is unchanged. Ceiling CV is ch5 (appended after Input Gain).
- **Gain-reduction meter source**: implements `GainReductionMeterSource` like the Compressor (see above; the Limiter card shows it in the same `gainReduction` view). The reading is the input peak against the peak the two limiter stages left, plus the Ceiling stage's own reduction, per block, so the automatic makeup gain is not reported as negative reduction and the final clip is not counted. A -30 dBFS sine reads 0 dB; a full-scale sine at a -6 dB Threshold reads about 7.5 dB (the 4:1 stage at -10 dB). Pinned by `LimiterGainReduction`.
- **Input Gain**: Pre-limiter drive parameter. Range: -20 to +20 dB, default 0 dB. Applied per-sample with 5 ms smoothing before the limiter stage.
- **CV Modulation**: Threshold (ch2), Release (ch3), Input Gain (ch4), Ceiling (ch5), all under the [normalised convention](modulation.md#cv-in-normalised-units) and read once per block (Threshold/Release land in the stage setters; Input Gain CV is a per-block dB offset on the smoothed ramp). Only the audio pair goes through the limiter (`getSubsetChannelBlock(0, 2)`); CV channels are cleared on the way out, on bypass too.
- **Parameters**: Threshold (-20–0 dB, default -1 dB), Release (1–500 ms), Input Gain (-20–+20 dB), Ceiling (-24–0 dBFS, default 0).
- **Smoothing**: Threshold is smoothed over 10 ms (a block at a time) — it is where the gain computer starts pulling the signal down, so stepping it steps the gain reduction. Release is a detector time constant and is deliberately not smoothed.
- **Threshold bakes in automatic makeup gain**: the output volume (`juce::dsp::Limiter`'s `update()`, reproduced in the module) is `outputVolume = 10^(10*(1 - 1/ratio)/40) * dB2gain(-threshold)` with a fixed internal ratio of 4, so a LOWER Threshold (more limiting) also raises the automatic makeup gain baked into JUCE's Limiter itself -- a loudness-maximizing limiter, not a passive ceiling. `ModuleGainAudit` measured the net worst case at Threshold's minimum (-20 dB) as +7.61 dB output/input RMS with a 0.5-amplitude test tone. Allow-listed in `Tests/Engine/GainStaging/ModuleGainAuditTests.cpp`, not a LimiterModule bug. (Input Gain is a separate, already-explicit -20..+20 dB drive control and stays well under this ceiling in practice -- measured worst case +6.64 dB.)

## Gate Module

`Source/Modules/FX/GateModule.h`. A standard noise gate: attenuates the signal below
Threshold, with Attack/Hold/Release shaping how it opens and closes and Range setting the floor.

- **Implementation**: Hand-rolled (not `juce::dsp`) — a hysteresis comparator driving a linear
  gain ramp. There is no equivalent `juce::dsp` gate class.
- **Detector**: **Stereo-linked** — ONE gain computer driven by `max(|L|, |R|)`, applied
  identically to both legs, so the stereo image never shifts. There is no per-channel gating.
- **Hysteresis**: the gate opens once the linked envelope reaches Threshold and closes only once
  it falls `kGateHysteresisDb` (a named constant, **3 dB**) below Threshold — a Schmitt trigger,
  so a signal hovering right at Threshold does not chatter the gate open/closed every few
  samples. A level sitting in the hysteresis gap (below Threshold but at/above Threshold -
  hysteresis) keeps whichever state the gate was already in.
- **Hold**: once the envelope drops below the close level, the gate stays fully open for Hold ms
  before Release begins. The hold window resets every sample the envelope is still at or above
  the close level, so Hold always measures from the moment the signal actually crosses down, not
  from Threshold itself. Hold = 0 starts releasing on the very next below-close-level sample.
- **Attack/Release**: linear gain ramps, in each direction, across the full span from the Range
  floor to unity (0 dB) — so "Attack" always means "time to fully open from fully closed"
  regardless of where Range is currently set, matching what the parameter name promises.
- **Range**: the gain applied when fully closed (the floor), **-80 to 0 dB, default -80 dB**. Not
  a hard mute — e.g. -20 dB leaves 0.1 linear amplitude through. A general output trim is a
  separate concern (see below); Range only ever applies while the gate is closed.
- **Parameters**: Threshold (-80–0 dB, default -40 dB), Attack (0.1–200 ms, default 2 ms), Hold
  (0–500 ms, default 10 ms), Release (5–2000 ms, default 150 ms), Range (-80–0 dB, default -80
  dB), Level (0–1, shared output-level stage — see § Output Level; Range cannot double as this
  the way Compressor's `makeupGain` / Limiter's `inputGain` do, since it only ever applies while
  closed).
- **Smoothing**: Threshold and Range are both smoothed over 10 ms (a block at a time) — both feed
  the gain computer directly (the open/close comparison level, and the closed-state floor gain).
  Attack and Release are detector/ramp time constants and are deliberately not smoothed (same
  reasoning as Compressor's Attack/Release: stepping one changes how fast the gate moves, never
  the currently-applied gain). Hold is consulted only at the discrete "signal just dropped below
  the close level" event, the same category as a sequencer's gate length, so it is not smoothed
  either.
- **CV Modulation**: Threshold (ch2), Attack (ch3), Hold (ch4), Release (ch5), Range (ch6), all
  under the [normalised convention](modulation.md#cv-in-normalised-units) and read once per block
  (every value is already a per-block quantity: the smoothed levels advance a block at a time,
  the time constants are sampled once per block). These are **parameter** CVs; the key below is
  not a modulation target. CV and key channels are cleared on the way out, on bypass too.
- **Key input (sidechain)**: a stereo Key pair on raw ch7/ch8, laid out exactly like the
  Compressor's. While a cable reaches a Key jack the linked detector reads `max(|Key L|, |Key R|)`
  instead of the audio pair, so the gate opens on the key; hysteresis, Hold and Range are
  unchanged. Unplugged, it detects on its own audio again; unkeyed output is bit-identical to before the Key input existed.
- **Dual I/O**: inherited `StereoAudio::Auto`, same as Compressor/Limiter — ch0/ch1 stereo pair,
  then the CV block, then the Key pair.

### Key inputs (sidechain)

Compressor and Gate share one mechanism, and the Parametric EQ has eight of the same keys ([dynamic bands](#dynamic-bands)):

- **Channels are appended, never renumbered.** Key L/R sit on `ModuleBase::sidechainKeyBase(5)` =
  ch7/ch8, above every existing input, so a patch saved with 7-input modules loads with every
  cable on its old channel. `ModuleBase::mapStereoKeyInput` / `stereoKeyInputLabel` /
  `stereoKeyVisibleInputCount` give the grown jack count its own port map (no phantom poly heads,
  no duplicated wires); the output shape stays 2, so Dual I/O is still inherited.
- **`PortRole::Sidechain`.** A key carries audio but only steers a detector, so the mixer's graph
  walks (`isSignalEdge`, the track-to-channel reach walk, bus classification, Make Channel) skip
  it via `isSignalPathInputRole` — see
  [`docs/mixer/sends-and-buses.md`](../mixer/sends-and-buses.md#a-bus-is-a-channel-strip).
  Smart-connect never picks a Key jack; a manual cable onto the collapsed Key jack fans like the
  collapsed Audio jack (mono duplicates onto both legs, a stereo source pairs L/R), and a key cable
  crossing a macro boundary gets a collapsed stereo port.
- **Connectivity is published, not guessed.** JUCE's graph does not tell a processor which inputs
  are connected, so `synth::publishSidechainConnections` (message thread) scans the connection
  list and sets each module's relaxed-atomic `ModuleBase::setSidechainConnected` (read back through `ModuleBase::isSidechainConnected()`; the detector keys only while it is true, never inferred from the key's level); `processBlock`
  loads it once per block and also requires the buffer to carry ch7/ch8. `AudioEngine` runs it on
  every graph change broadcast (a plain cable drag never reaches `publishTimeline`), from
  `publishTimeline` beside the solo recount, and from the plugin's `setStateInformation`.
- **A mixer send can feed it (FRO318).** A strip's send menu lists every legal Key as
  "Key: Compressor 2 on Bass"; picking one wires the send's L/R onto this module's Key L/R, so the
  send's level, pan, mute and pre/post shape the key — see
  [`docs/mixer/sends-and-buses.md`](../mixer/sends-and-buses.md#sending-to-a-key-input).

## Multiband Compressor Module
The "OTT" kind of compressor: it splits the sound into low, mid and high, pulls every band toward one level from both sides (quiet detail comes up, loud parts go down), and sums the bands back. On a growl bass it is what makes the sound dense and bright. A plan names it as one insert (`"type": "Multiband Compressor"`), so it replaces a hand-cabled band split of four filters and three compressors.
- **Implementation**: `Source/Modules/FX/MultibandCompressorModule.h`, `Source/Modules/FX/MultibandCompressor/` (the crossover kernel `MultibandCrossover.h`, the parameters and jacks in `MultibandCompressorModule.cpp`, the render in `MultibandCompressorProcess.cpp`).
- **Band split**: two Linkwitz-Riley 24 dB/oct crossovers (topology-preserving state-variable stages, so a gliding split never clicks) at Low Split (40-1000 Hz, default 120) and High Split (1-12 kHz, default 2500). The low band also goes through the high crossover's allpass, so all three bands share one phase and their sum is a flat allpass of the input (within 0.01 dB from 20 Hz to 20 kHz at 44.1, 48 and 96 kHz).
- **Gain law** (per band, `bandGainDb`): one linked peak detector per band (the louder leg), level `L` in dB against Threshold `T` (-60-0 dB, default -24): below `T` the band is lifted by `Upward x (T - L)`, capped at +36 dB so a fading tail is never lifted without limit (and the lift follows a rising band at once, never waiting for the attack, so a note after silence does not start with the whole lift: a pop on every note start otherwise); above `T` it is pulled down by `Downward x (L - T)`. Upward and Downward are 0-100 % (100 % puts the band right on `T`; defaults 50 % and 80 %). Each band then gets its own Low/Mid/High Gain (-24..+24 dB, default 0).
- **Depth** (0-100 %, default 100 %): scales each band's whole gain (law plus band gain) in decibels. **Depth 0 is the flat band sum**, whatever the other settings: the output is the crossover's allpass of the input (the tests hold the render to that reference, computed with the same crossover kernel, below -120 dB, and its magnitude flat within 0.01 dB from 20 Hz to 20 kHz; measured within 0.00001 dB at 44.1, 48 and 96 kHz). Against the dry input it does not null: the sum keeps the crossovers' phase shift, which is why Depth 0 is not called a bypass, never a dry/wet mix, which would comb at the split points. There is no Mix knob for the same reason.
- **Time** (10-1000 %, default 100 %): scales every band's attack and release. At 100 %: low 2 ms / 60 ms, mid 0.5 ms / 30 ms, high 0.3 ms / 20 ms (attack never under 0.01 ms, release never under 0.5 ms). A band waking from rest (its detector 24 dB or more under Threshold for 100 ms) runs its attack 8 times faster for its first 8 ms, so a note after silence does not start hotter than it settles (`MultibandCompressor.TheFirstNoteAfterSilenceStartsNoHotterThanItSettles`); a band that was above that level within the last 100 ms keeps the attack time. A band that falls quiet for 100 ms inside a phrase counts as rested too, so its return is caught the same way. Shorter times make the sound buzzier. On the dubstep growl, 100 % was the setting that matched the hand-built band split (10 % and 30 % sounded rougher and scored lower as music).
- **Level and Pan**: the shared output stage (Level captioned "Output" on the card) and Pan; no Mix (see Depth).
- **Band meters**: the module implements `BandMeterSource` (`Source/Modules/BandMeterSource.h`): per band, the deepest cut and the highest lift of the last block, held and falling at 40 dB/s like the gain-reduction meter (`synth::BandMeters`). It also reports the deepest cut of any band as its `GainReductionMeterSource` reading. Bypass and mute read 0.
- **CV Modulation**: Depth (ch2), Time (ch3) and Threshold (ch4) have gutter jacks; Upward, Downward, Low Split, High Split, Low/Mid/High Gain, Level and Pan (ch5-ch13) are reached through their knobs. All follow the [normalised convention](modulation.md#cv-in-normalised-units), read once per block.
- **Smoothing**: Depth, Threshold, Upward, Downward and the band gains glide over 10 ms per sample; the split points glide over 20 ms in log terms with the crossover coefficients following every 16 samples. Time is a detector time constant and is not smoothed.
- **Real time**: no allocation (`MultibandCompressor.TheRenderNeverAllocatesWhileEverySettingMoves`), the crossover kernel is `AS_NONBLOCKING`, and filter states and detectors under 1e-20 are set to 0 each block, so silence stays exactly silent and a tail leaves no denormals.
- **Gain**: the Low/Mid/High Gain knobs are explicit gain controls and are allow-listed in `ModuleGainAudit` (measured +10.1 dB for Mid Gain at its maximum on the audit's 220 Hz tone). Low and High Gain, Depth, Threshold, Upward and Downward stay under the +6 dB alarm on the audit's signals: the lift is for quiet sound, and those signals are loud.
- Tests: `Tests/FX/MultibandCompressor/MultibandCompressorModuleTests.cpp`.

## Bitcrusher Module
- **Implementation**: Downsampling and bit-depth quantization effect with dither.
- **Quantization**: Rounds input signal to `2^depth` discrete levels with `std::round` (clamped to ±1.0) to eliminate DC quantization bias.
- **Sample Rate Reduction**: Holds sample values for `rate` sample clocks (scaled relative to 44.1 kHz for device independence).
- **CV Modulation**: Rate (ch2), Depth (ch3), Mix (ch4), Dither (ch5, FRO314 -- appended, same additive-CV convention as Mix). CV presence is detected via non-zero sample checking.
- **Parameters**: Rate (1–50), Depth (1–24 bits), Mix (0–1), Dither (0–1).

## Parametric EQ Module

Modelled on a traditional DAW channel EQ (Cubase's, specifically): fixed band slots, **all disabled by default**, with points added and shaped directly on the response curve. The engine holds **24 slots**, each with its own type and (for cuts) slope; the card, the curve, the mixer thumbnail and every other surface show all of them (see [Where the bands show](#where-the-bands-show)).

- **Slots**: 24, numbered 1-24. Slots 1-4 start as `1` Low Shelf, `2` Peak (bell), `3` Peak (bell), `4` High Shelf; slots 5-24 start as Peak. Every slot has Freq / Gain / Q, so the same gestures work on all of them. Q defaults to 1/√2 (the RBJ "S = 1" case: maximally flat, no shelf overshoot).
- **Types** (`ParametricEQModule::BandType`, `bandNType`): Low Shelf, Bell, High Shelf, Low Cut, High Cut, Notch, Band Pass, Tilt. The first three keep their numbers (0-2) forever. Gain applies to the shelves, Bell and Tilt; the cuts, Notch and Band Pass ignore it (Band Pass peaks at 0 dB at its frequency). **Tilt** is a first-order tilt, `H(s) = (A·s + 1) / (s + A)` with `A = 10^(gain/40)`: the whole low-to-high tilt equals the Gain, −Gain/2 at the bottom, +Gain/2 at the top, 0 dB at the band's frequency, and Q has no effect.
- **Cut slopes** (`bandNSlope`): 6, 12, 18, 24, 30, 36, 48, 72, 96 dB/oct, default 12. Slope applies to Low Cut and High Cut only; every other type ignores it. 12 dB/oct is one RBJ biquad with the band's Q as its resonance. Steeper cuts are **Butterworth cascades** of order N = slope / 6: N/2 biquads, stage k with Q = 1 / (2 sin((2k−1)π / 2N)), plus one first-order stage when N is odd (18, 30 dB/oct). The band's Q scales the cascade's most resonant stage by Q / 0.707, so the default Q is maximally flat (−3 dB at the corner for every slope) and a higher Q adds a corner bump as it does at 12 dB/oct. 96 dB/oct is 8 biquads, the most any band runs. Stages run lowest Q first so the resonant one comes last.
- **Off is not deleted**: `setBandSwitchedOff(band)` switches a band off and keeps it (its chip stays, dimmed; its slot is not reused by `findFreeBand`/`addBand`); `setBandEnabled(band, false)` deletes it (frees the slot). `isBandShown` and `BandSnapshot::shown` say which bands have a chip. The kept marks are the module's extra state, `{"keptOff": [band numbers]}` (only off bands; void when none, so older projects and model patches need nothing), restored on the trusted path only and undone with every graph snapshot; a model-authored node ignores it. The same state holds `"pickedKeys"`, who plugged a key when [a source was picked](../mixer/sends-and-buses.md#an-eq-bands-source). Any write that takes a band's On from on to off (automation, MIDI Learn, the host, a patch merged into an existing EQ) keeps the band too (`parameterValueChanged`); a slot that was never on stays free.
- **Disabled by default**: a freshly dropped EQ is a straight wire and the curve starts empty. A disabled band's stages are skipped entirely, whatever its Type and Slope say: moving those on a band that is off is silent by design.
- **Implementation**: RBJ cookbook biquads and bilinear first-order stages (stored as biquads with b2 = a2 = 0, so every stage keeps one coefficient layout) via `juce::dsp::IIR::Filter<float>`: 24 bands × 8 stages × 2 channels, each band running only its active stages. The maths is pure and module-free in `Source/Modules/FX/ParametricEQ/ParametricEQFilterDesign.cpp`; the shelves and Bell keep the four-band module's formulas bit for bit, so an old patch renders identically (`ParametricEQSavedModel.AFourBandPatchRendersExactlyAsTheFourBandEngine`). A stage that becomes active (a steeper slope, a band switched on) starts from silence. A band that comes on is at its frequency and Q at once and its gain rises from 0 dB over the usual 20 ms, so a slot that held something else before never slides in from its old place.
- **No audio-thread allocation**: every `Coefficients` object, every stage's filter and the solo's scratch buffer are allocated in `prepareToPlay`; each block rewrites raw coefficient values in place. The two channels share each stage's `Coefficients`; `juce::dsp::IIR` keeps filter state in the `Filter`, so sharing is safe (this is what `ProcessorDuplicator` does). `ParametricEQPerformance.ProcessBlockNeverAllocatesWithEveryBandAtItsSteepest` holds this, and `ParametricEQPerformance.RecordsTheCostOfTwentyFourSteepestBands` records the worst case (24 bands × 96 dB/oct, stereo, 48 kHz, 512-sample blocks).
- **Coefficient update rate**: once per block, from 20 ms-smoothed values. **Every band's Freq / Gain / Q is smoothed, not just the two CV-driven bells** — they all end up in `writeBiquad`, and swapping a biquad's coefficients wholesale puts a step in the output. The per-block step is small enough that a knob drag, or any automation curve with a sane slope, is inaudible while keeping the inner loop a plain biquad. It is *not* enough to absorb an instantaneous jump across the full ±24 dB gain range — that would need per-sample coefficient interpolation, and the 20 ms cannot simply be lengthened because the two bells are CV targets that have to track an LFO. `AutomationZipperTests` records that exception against `bandNGain` rather than hiding it. Output gain is applied per sample so its smoothing is genuinely continuous.
- **Analytic response**: `bandMagnitudeDb()` / `responseDb()` evaluate the analog prototypes the digital stages are bilinear transforms of (prewarped at the band's frequency), every type and every cascade stage included; `responseDb` sums only the *enabled* bands. `EQCurveComponent` draws the curve with them, so the display and the audio agree: `ParametricEQResponse.*` holds every type and slope within 0.5 dB of the measured tone up to a few kHz above a 1 kHz corner. Near Nyquist the bilinear warping makes a steep cut fall faster than the drawn curve.
- **Snapshot semantics**: `getBandSnapshots()` reads the *parameters*, not values cached during `processBlock`, so the curve tracks a dragged point even with no audio flowing. Each `BandSnapshot` carries the type and slope too. The two bell bands have their live CV-modulated frequency/gain overlaid, but only while CV is actually driving them.
- **Solo** (`setSoloBands(bands)`, one bit per band; `setSoloBand(band)` for one; `clearSolo()`, `getSoloBands()`; any thread, never saved): plays only the regions of the soloed bands, each a band-pass on the dry input at the band's frequency (the band's Q; 1/√2 for a cut, at its corner). Several bands are heard as one selection of the spectrum, not as a sum: `SoloBank` takes each band's region out of what the band before it left and plays what was taken out, so bands on one spot are heard once (two add at most about 1 dB between them, all 24 stay under 6 dB; a plain sum would reach 27 dB) and one band alone is exactly its own filter. A band that is off is left out; with none left the normal output plays. A removed band leaves the solo. Every band keeps running under a solo, so clearing it resumes exactly what an unsoloed EQ would play. The solo never switches the output in one step: turning it on or off cross-fades (`soloMix`, per-sample linear, about 15 ms) between the EQ output and the soloed regions, and a change of the soloed bands cross-fades (`soloBlend`) straight from the old regions to the new ones, so the whole EQ is never heard in between. The two sets of filters (A and B) take turns, and a band in both keeps its filter state, so it neither dips nor swells. The selected band chip holds the headphones button (`eqChipSolo`) on the card and in the pop-out, and the Mixer thumbnail draws an accent outline while any band is soloed. A channel's EQ can also be bypassed from the button beside that thumbnail ([EQ bypass](../mixer/eq-thumbnail.md#bypassing-the-eq-from-the-strip)).
- **Channels**: 93 in / 2 out (the original 17 unchanged): `0-1` stereo audio, `2` B2 Freq CV, `3` B2 Gain CV, `4` B3 Freq CV, `5` B3 Gain CV, `6` B1 Freq CV, `7` B1 Gain CV, `8` B4 Freq CV, `9` B4 Gain CV, `10` B1 Q CV, `11` B2 Q CV, `12` B3 Q CV, `13` B4 Q CV, `14` Output CV, then Mix and Pan. Slots 5-24 have knob-only CV channels 17-76 (B5 Freq, Gain, Q ... B24 Q, three per band, no gutter jacks), and channels 77-92 are the eight stereo keys of the [dynamic bands](#dynamic-bands); Type, Slope and the dynamic settings have no CV. Channels 6-14 were appended after the original 2-5 so a saved patch that modulates B2/B3 keeps working.
- **CV mapping**: the two bells' Freq/Gain (ch2-5) predate the rule and keep their bespoke curves — Freq CV is exponential over the full 20 Hz – 20 kHz range (`+1` sweeps to 20 kHz, `-1` to 20 Hz, matching FilterModule's cutoff-CV feel), Gain CV maps linearly onto the full ±24 dB range and adds to the knob value. Every jack added under the rule (ch6-14: B1/B4 Freq+Gain, every band's Q, Output) instead reads the normalised convention — `ModuleBase::blockCV` + `modulateNormalised`, base + CV in the parameter's own 0-1 range (`docs/modules/modulation.md#cv-in-normalised-units`). The base is always the **knob's** value, never the smoother's own current value: with nothing patched `modulateNormalised` returns its base, so a smoother-based base makes the target the smoother itself and freezes the band at whatever `prepareToPlay` snapped. `ParametricEQAudible.*` moves each of these knobs after prepare and measures the output, and `ModuleParamAudible.EveryContinuousParameterOfEveryModuleChangesTheSound` does the same for every continuous parameter of every module (a reasoned allow-list for the silent-by-design ones). All CV is sampled once per block; the bells' custom read is RMS-gated so an unpatched jack reads as exactly 0, the normalised jacks gate the same way via `blockCV` reading 0 when nothing is connected.
- **Parameters** (saved ids; N = 1-24): `bandNOn` (bool, default off), `bandNFreq` (20-20 000 Hz, equal octaves per equal knob travel; slot defaults 100 / 500 / 3000 / 8000 for 1-4, then slots 5-24 spread evenly on a log axis from 40 Hz to 16 kHz), `bandNGain` (±24 dB, default 0), `bandNQ` (0.1-10, default 0.707), `bandNType` (choice, default per slot above), `bandNSlope` (choice "6 dB/oct" … "96 dB/oct", default 12). Plus `outputGain` (±24 dB), and the shared Mute, Mix and Pan. Frequency and Q ranges are skewed (`setSkewForCentre`) so the knobs feel logarithmic, and carry `stringFromValue` formatters because the raw skewed values read as `2999.9` / `0.7071`.
- **Parameter order** (hosts and lanes may hold a parameter's index, so it never moves): `band1On..band4Q`, `outputGain`, Mute, Mix, Pan exactly as before, then appended: `band5On, band5Freq, band5Gain, band5Q` … `band24Q`, then `band1Type, band1Slope` … `band24Type, band24Slope`, then the eleven [dynamic](#dynamic-bands) parameters of band 1, of band 2 and so on (`band1Dyn, band1Start, band1Thresh, band1Ratio, band1Attack, band1Release, band1When, band1Listen, band1ListenRange, band1KeyFreq, band1KeyQ` … `band24KeyQ`).
- **Old patches**: a patch saved before slots 5-24, Type, Slope or the dynamic settings existed has none of their keys, so they keep their defaults: slots 1-4 keep the types they always had, every other slot stays off. It loads and sounds exactly as it did (`ParametricEQSavedModel.*`, against fixtures recorded from the four-band module).
- **Slot selection**: `findBandForNewPoint(freqHz)` returns the disabled slot among 1-4 whose home frequency is nearest on a log axis, so a click down low lands on the low shelf and one up top on the high shelf; `-1` once all four are in use. `findFreeBand()` is the lowest off slot of all 24, and `addBand(freq, type)` switches it on at that frequency and type (gain 0, default Q) and returns it, or `-1`.

### Dynamic bands

A band's gain can follow a level: it rests at **Start** and moves toward its **Gain** while a sound is above (or below) a threshold. Implementation: `ParametricEQ/ParametricEQDynamics.*` (the engine), `ParametricEQ/ParametricEQModuleDynamics.cpp` (parameters and sources). The card and the EQ window have no controls for it yet; the parameters are reachable by automation, a host and a patch.

- **Parameters** (N = 1-24, eleven per band): `bandNDyn` (off), `bandNStart` (±24 dB, 0), `bandNThresh` (-80 to 0 dB, -24), `bandNRatio` (1 to 20, 3), `bandNAttack` (0.1 to 200 ms, 5), `bandNRelease` (10 to 1000 ms, 120), `bandNWhen` (Above, Below), `bandNListen` (This sound, Key 1 to Key 8), `bandNListenRange` (Follow band, Free), `bandNKeyFreq` (20 to 20 000 Hz, 1000), `bandNKeyQ` (0.1 to 10, 0.707). None takes CV.
- **Off is the plain band.** With `bandNDyn` off the band plays its Gain through the code and the bits it always had; switching it writes no other parameter, so on again restores everything.
- **Which types**: Bell, Low Shelf, High Shelf and Tilt (`canBandBeDynamic`). On a cut, a Notch or a Band Pass the settings are kept and do nothing. A type changed while the band is acting fades through a straight wire over 5 ms each way.
- **Gain law**: `over` is the level minus the threshold (Below: the threshold minus the level). A quadratic soft knee 6 dB wide turns it into `x`, and `amount = x * (1 - 1/ratio)` dB. The gain is `Start + sign(Gain - Start) * min(|Gain - Start|, amount)`: it never passes Gain, whatever the signal, and Ratio 1 never moves. Attack is the way to Gain, Release the way back to Start, with the Compressor's meaning of a time.
- **What it hears**: the EQ's input before any band, or a key; left and right are linked (the louder counts). *Follow band* listens where the band works: a Bell through a band-pass at its live Freq and Q, a Low Shelf through a low-pass, a High Shelf and a Tilt through a high-pass. *Free* listens through a band-pass at `bandNKeyFreq` / `bandNKeyQ`. Every detector passes its centre at 0 dB, so the threshold reads as the level.
- **The level** is a peak held over at least half a cycle of the lowest frequency the detector lets through (never lower than 40 Hz), so a steady tone gives a steady gain even at a 0.1 ms attack.
- **Rate**: the follower runs per sample; the gain and the filter are worked out every 16 samples, on a grid that does not depend on the block size, and the coefficients move in a straight line in between. Only bands with Dynamic on pay for it; `ParametricEQDynamics.RecordsTheCostOfTwentyFourDynamicBands` records the cost of 24 of them.
- **Live values** (any thread, lock-free): `getBandLiveState(band)` gives the gain being played and the level on the threshold's scale; `isBandSourceMissing(band)` says a band has fallen back to its own sound.

**Keys.** Eight stereo keys sit above every older input, raw 77-92 (Key 1 L, Key 1 R, Key 2 L ...), as [key inputs](#key-inputs-sidechain). The connected keys are a mask (`ModuleBase::getSidechainKeyMask`), so each band is keyed on its own; several bands may share a key. The card shows Key 1, every wired key and the lowest free one, and grows downward when their jacks would meet the band strip (`GraphEditorKeyJacks.cpp`); a hidden key's routing still maps to its own key. **A key with no cable is never silence:** the band listens to this EQ's own sound, and `bandNListen` keeps the choice for when the cable is back. Choosing a channel instead of a jack is [an EQ band's source](../mixer/sends-and-buses.md#an-eq-bands-source).

**Hear what it listens to** (`setKeyListenBand(band)`): plays the band's source through its detector's filter. It is the solo's twin: runtime only, one band at a time, the two replace each other, it cross-fades the same way, and it is [never in a file](#trying-a-suggestion).

### Trying a suggestion

`setPreview(owner, bands, amount)` plays up to six more bands after the EQ's own, each gain scaled by `amount` (0 to 1); `clearPreview(owner)` fades them out. The window's Suggest uses it to let you hear bands before they are added. It lives outside the parameters: nothing of it is saved, undone, automated or in the extra state. One owner at a time: a second window's call is refused while the first one's preview is up.

`synth::eq::EqPreview` (`ParametricEQPreview.h`) hands the bands to the render through a `LockFreeHandoff`. A band that is already playing keeps its slot, so a change of amount only moves its gain (20 ms, linear in dB); a new shape is taken only while the slot's gain is 0. Real bands written in the same moment rise over the same 20 ms as the preview falls, so adding them does not dip or jump (`ParametricEQPreview.HandsOverToRealBandsInReusedSlotsWithoutAClickOrADip`).

**Never in a file.** A preview, a soloed band and "hear what it listens to" are for the person listening. A bounce, a stem export, a freeze, render to audio and gain staging all run inside a `BounceSession` or `StemSession`, which hold an `AuditionSuspendGuard`; the plugin passes its host's offline flag on before every block. Both end in `TransportService::areAuditionsSuspended()`, which the EQ reads through its play head only while something is being auditioned; it then drops them from the first sample, without a fade, and brings them back afterwards. The module's own `isNonRealtime()` is not used: the graph hands that flag only to the modules it holds at that moment. Tests: `ParametricEQAuditionExport.*`.

### Suggesting bands

`synth::eq::suggestBands(heard, freeSlots)` (`ParametricEQSuggest.cpp`) turns what was heard into at most six bands. It is a pure function of an `EqMeasurement`: four arrays of 60 sixth-octave levels, copied when listening ends.

| Array | Heard at | Used for |
|---|---|---|
| `balanceDb` | the EQ's own output | the balance, and so every band |
| `editedStripDb` | the edited track's channel strip, after its fader | is this track the quieter one? |
| `otherDb` | the strongest compared track's strip | the same |
| `clash` | the clash detector | how much room to make |

The mixer's fader changes only the strip levels, so it never changes the balance part of the answer.

How a band comes about:

1. The levels are read along the tops (gaps filled) and along the floor (single notes removed), then rounded off. A stretch counts only where both agree, so a held note or chord gets nothing.
2. Each band is compared with a straight line through its neighbours, not with a target curve: a sound that falls away with frequency is even.
3. A stretch must stand clear of both its sides. One so tall that it is the sound itself (a kick's thump, a vowel) is left alone, and so is a sound of two octaves or less.
4. Bands are added one at a time while one of at least 1 dB still helps. Cuts reach 6 dB, boosts 2.5 dB, both counting what the EQ already does there, so pressing Suggest again after Apply settles. Q stays between 0.5 and 1.3: narrower would follow notes.
5. Where the other track clashes and is at least as loud in the mix, up to 3 dB more is cut.

A boost needs sound within 30 dB of the loudest band; silence is never boosted.

### Parametric EQ curve keys

Over a dot the curve's hover tip is one line ("Band 3: drag to move, scroll for width"); elsewhere it is its name and three keys ("EQ curve: Left / Right pick, Alt + Left / Alt + Right move, Ctrl + Shift + arrows finely"; the first two are read from the rebindable actions in Settings, EQ, the fine move is fixed). The EQ window shows the gestures of the current selection in a hint line under the curve, and its "All keys" link lists everything below with the keys as bound. A long tip covers the plot (`ThemeSweepTooltips` fails a tip over 90 characters), so the rest is here: Left / Right pick a band and Shift extends the selection; Up / Down change its width; Alt + Up / Alt + Down its gain; `s` solos it; `t` opens its type menu; `+` adds a band; Ctrl + D duplicates it; Backspace removes it like Delete (the next band is selected); Return switches it on or off. The same keys work with a band chip focused (they act on that chip's band). Mouse: double-click to add or remove a point, drag to move, drag a box to select several, scroll for Q, right-click a point for its type and Delete band, Option-click to solo it.

### Where the bands show

Every band's Freq, Gain, Q, On, Type, Slope and dynamic setting is an ordinary parameter on every surface; there is no hiding predicate (`ModuleBase::isParameterExposed` stays for other modules).

- the card shows the selected band's Freq, Gain and Q, and its chip holds the on/off (power, MIDI-learnable as `bandNOn`) and solo buttons (see UI below); the generic card body builds no widget for any band parameter (`CardBodyPlan::isEditedElsewhere`), and the three knobs re-bind to the selected band's parameters, so MIDI Learn, automation, undo and mod dots follow the selection;
- the timeline's automation picker, MIDI Learn and the patch diff list every band;
- the Mod Matrix offers every band's Freq, Gain and Q as a **knob-only** target (no gutter jack; a cable to a band whose knobs are not shown lands as a small dot on the outline of that band's chip at its top-right corner, with a thin gap cut around it, so its number and curve glyph stay whole; picking the band moves the cable to its knob, picking another sends it back); Type and Slope take no CV;
- the AI sees every band in the module schema, catalog, choice enum and patch context, and a model-written patch may set any of them; a node's saved JSON always carries all 408 band parameters (17 per band). The model's own view of the patch (`graphToJSON(graph, forModel = true)`) leaves out a band that is off with all seventeen parameters at their defaults, so an EQ using four bands of 24 stays small; a patch that omits a band leaves it off. The system prompt tells the model bands are added, not slots to fill: turn on as many as the sound needs from the first free slot and set each one's type and, for a cut, its slope (`Tests/AI/AIStateMapper/AIStateMapperEqBandsTests.cpp`).

Everything that copies or restores a module (saved state, undo snapshots, track duplicate, preset swap) carries them unchanged; a trusted apply (undo, project load) resets a band the JSON does not name, so undoing an added band turns it off again.

- **UI**: double-width card (560 wide): the response curve set between the port-label gutters, the band strip under it (one chip per band that is on, tinted by kind and showing the band number and its type's response-curve glyph, wrapping to as many rows as the width needs), the selected chip open with its power and headphones buttons (a click on its glyph opens the type menu; a switched-off band keeps its chip, dimmed with a dashed outline; Alt-click any chip switches it), then the Main lane (the selected band's Freq / Gain / Q as three large knobs right under the strip) beside the Out lane (Mix, Pan, Output as one row of small dials). Show Spectrum and Open EQ Window are small icon toggles in a row above the curve, flush with its right edge (outside the plot) (the window button draws the shared box-with-arrow detach glyph). A double-click on the card's empty background (outside the curve's plot, so the thin margin around the plot counts as background, the chips, the knobs, the ports and the header, which renames) opens the same window, and so does E on the selected card ([card editor routes](../layout/module-card.md#card-editor-routes)). The curve, the strip and the knobs share one selection. Changing the selected band eases each knob from its old value to the new one. See [`docs/layout/visualizers.md`](../layout/visualizers.md) for `EQCurveComponent` (interactive curve) and `EQWindow` (pop-out editor).

## Pitch Shifter Module
Two engines behind one Mode switch, because they answer the same question with opposite characters: Pitch mode multiplies frequencies (harmonic), Frequency mode adds to them (inharmonic).

- **Pitch mode**: Two-tap crossfaded delay line. The read heads sweep across one window half a window apart; the phase advances at `(1 - ratio) / windowSamples` per sample, which is the condition for the read position to advance at `ratio`. Taps are summed with an equal-power window (`sin`/`|cos|` of the phase) so each tap's wrap-around lands exactly where its own gain is zero. Reads use cubic Hermite interpolation — linear interpolation audibly dulls a transposed signal.
  - **Unity dead zone**: when `|ratio - 1| < 1e-4` (about 0.0017 semitones) the two taps would sit at fixed, different delays and comb-filter the input, so the module emits the signal untransposed instead. This makes the default (Pitch 0, Mix 1) bit-transparent. Entering and leaving that state swaps between two genuinely different signals, so it is **crossfaded over 5 ms, not switched** — a slow Pitch/Fine sweep parks inside the epsilon window for tens of samples and the hard switch clicked there. The fade is time-based rather than ratio-based so a fast sweep cannot outrun it, and it is snapped at `prepareToPlay`, so a render that starts at (or away from) unity is unchanged. Regression: `AutomationZipperTests` `Pitch_Shifter_fine`.
  - **Window**: trades artifacts against latency. Short windows chop the signal at a higher rate (audible as AM sidebands at `|1 - ratio| / window` Hz); long windows smear transients. 50 ms default.
- **Frequency mode**: Single-sideband modulation. A Hilbert transform pair (two cascaded 4-section 2nd-order allpass chains, `H(z) = (a² - z⁻²)/(1 - a²z⁻²)`, using Olli Niemitalo's wideband 90° coefficients) feeds a quadrature oscillator: `out = I·cos(ωt) + Q·sin(ωt)`. Measured rejection of the unwanted sideband is ~55 dB. A negative Shift runs the oscillator backwards — no separate code path. Harmonics stop being integer multiples of the fundamental, which is what produces the "alien voice" / metallic timbre.
- **Feedback**: routes the shifted output back into the input, so each pass is shifted again — cascading octaves in Pitch mode, barber-pole / Shepard-tone illusions in Frequency mode. Soft-clipped with `tanh` so the loop stays bounded at the 0.95 maximum. **Can still exceed unity gain**: the `tanh` bounds the loop's amplitude, not its RMS energy relative to the dry input, so `ModuleGainAudit` measures a worst-case output/input RMS gain of +9.73 dB at Feedback's maximum (0.95) against a continuous test tone -- allow-listed in `Tests/Engine/GainStaging/ModuleGainAuditTests.cpp` as expected feedback/resonance behaviour, not a bug to tighten further.
- **CV Modulation**: Pitch (ch2, ±24 semitones), Shift (ch3, ±1000 Hz), Mix (ch4, ±1), Feedback (ch5, ±0.95) — CV is added per-sample to the smoothed parameter value and clamped. Fine (ch6) and Window (ch7) came later and were **appended** so saved patches keep ch2-5; both follow the [normalised convention](modulation.md#cv-in-normalised-units) and are read once per block, because each only ever sets a smoothing target (Fine folds into the Pitch target as cents; Window into the grain-length target).
- **Parameters**: Mode (Pitch/Frequency), Pitch (-24–+24 semitones), Fine (-100–+100 cents), Shift (-1000–+1000 Hz), Window (10–100 ms), Feedback (0–0.95), Mix (0–1, default 1).
