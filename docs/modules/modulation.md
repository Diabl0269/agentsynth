# Modulation System

How modulation routing is modelled, how the engine derives it from the graph, the logical-port API
that collapses per-voice wires onto one visible jack, and how the routings reach the canvas.

Per-module channel maps are in [`modules.md`](modules.md); the poly channel table is in
[`poly-channel-layout.md`](poly-channel-layout.md).

## Automation writes the base value; CV stacks on top

Timeline automation and CV modulation are **not** competing for the same slot, and neither one is
layered on top of the other by any code that knows about both — the layering is a consequence of how
modules already work.

- **Automation is a very precise knob turn.** `synth::AutomationApplier` stores the lane's value
  straight into the target parameter (`setValue`, denormalised → normalised, clamped into the
  parameter's own range) once per render pass, before the graph runs. Nothing distinguishes that
  store from the user dragging the knob: it changes the parameter's **base value**, permanently,
  until something else changes it. For one of our own modules that target is a
  `juce::RangedAudioParameter` and "the parameter's own range" is its `NormalisableRange`; for a
  hosted plugin's own parameter (below) there is no `NormalisableRange` to clamp into, so the lane's
  own `RangeSnapshot` — always `{0, 1, default}` for a hosted parameter — plays that role instead.
- **CV is added per sample, on top of whatever the base value currently is.** Every module reads
  `param->get()` fresh at the top of its own `processBlock` and then adds the CV it finds on the
  corresponding input channel (scaled by the attenuverter on the cable). CV never writes the
  parameter back; only a [snapshot ring](snapshots.md#per-block) does, and it moves the base value
  (one per voice while [notes move the ring](snapshots.md#notes-that-move-the-ring)).
- **So the two compose without either knowing about the other**: automation moves the base, CV
  wiggles around wherever the base happens to be. Automating a filter's cutoff while an envelope
  also modulates it gives "the envelope, riding the automated curve" — which is what a user drawing
  an automation lane on a modulated parameter expects.

Two consequences worth stating explicitly:

- **"Is a CV input patched?" probes scan the whole block, never the first 64 samples.** An envelope idles at exactly 0 between notes and fires mid-block, so a head-of-block probe reads it as unpatched, drops the attack and steps the note in a block later (an audible click at every note onset). Every module scans the whole block through the one shared `hasAnyNonZero` (`Source/Modules/PortRole.h`) (exits on the first live sample): VCA, Attenuverter, Oscillator, Noise, Wavetable, Envelope Follower, Sampler, Ring Modulator, Pitch Shifter and Bitcrusher. A new CV probe uses it too.
- **Automation is visible to the user as a moved knob**, because it really is one. That is why the
  applier deliberately does *not* call `setValueNotifyingHost` — pushing a listener notification per
  automated parameter per block from the audio thread is the wrong mechanism for that; UI reflection
  is a message-thread concern.
- **Automation only writes while the transport is playing.** Stopped, the knob is the user's again
  and the applier writes nothing, so a paused session never fights a mouse drag. CV, by contrast,
  keeps flowing whenever its source module is producing signal — a stopped transport does not
  silence an LFO.

The timeline shows this layering directly: every CV routing into an automated parameter's jack is a
**modulator row** under its automation lane, and the lane's "..." menu adds an LFO cabled into that
jack in one step ([timeline/modulators.md](../timeline/modulators.md#modulators)).

### Recording a knob

The reverse direction is the same idea run backwards, and it has one contract that governs every
knob in the app: **turning a knob only records automation while a real gesture is in flight.**
`synth::AutomationRecorder` listens for `beginChangeGesture` / `setValueNotifyingHost` /
`endChangeGesture` — the trio every JUCE slider attachment produces — and captures a value change
**only** while a capture span is open, which only a gesture (or, for a `Write` lane, the transport
starting to play) can open.

**Why the gesture and not the value change.** A preset load, an AI patch apply and an undo restore
all move parameters exactly like a knob drag does, and they all do it without a gesture. Keying on
the gesture is what stops any of them from silently overwriting every armed lane.

While a gesture *is* in flight, the hand wins: the parameter is "claimed", the applier skips it, and
the automation lane stops fighting the mouse for as long as the button is down. Let go and playback
resumes on the very next block — for a `Touch` lane; a `Latch` lane keeps writing until the
transport stops. Full mode table and the commit/thinning rules:
[`architecture/timeline.md`](../architecture/timeline.md#automationrecorder-record-modes-and-gesture-capture).

### Hosted plugin parameters as automation lanes

A [hosted plugin](modules.md#load-ux)'s own parameters live on the *inner*
`juce::AudioPluginInstance`, discovered at load — never on `HostedPluginModule`'s own
`getParameters()` (that carries only `muted`). Two things follow from "discovered at load": the
parameter set is not `juce::RangedAudioParameter` the way our own modules' parameters are, and it
can change **shape** between versions of the same plugin. A lane therefore has to survive an update
that reshuffles parameters without ever landing on the wrong one. The full keying/fallback/orphan
rule:

1. **Exact id match wins.** The lane's `paramId` is matched against the live instance's
   `juce::HostedAudioProcessorParameter::getParameterID()` — the interface VST3/AU/LV2 wrappers
   implement for a persistent string identity. This always resolves the lane when the id still
   exists, at whatever index it now sits at.
2. **A stored index hint is a narrow rescue, never a guess.** Every lane also carries
   `paramIndexHint` (captured once, at creation, from the parameter's index at that moment). If the
   exact id match fails, the hint is consulted **only** to check whether the plugin format has no
   stable ids at all (the parameter at that index itself has no id — see
   [`modules.md`](modules.md#load-ux)'s table). If the
   hinted index instead names a *different*, still-identified parameter — a plugin update having
   moved the parameter set under us — that is exactly the case this rule exists to catch, and the
   lane **orphans** instead of silently binding to whatever is there now.
3. **Anything else orphans too**: no live instance at all (still loading, unloaded, or the plugin
   isn't installed), or a hinted index that no longer exists. Orphaned lanes are retained and
   re-bindable, never auto-deleted or silently repointed.

Non-plugin modules are entirely unaffected: their lanes resolve by `paramID` match, and a miss is
merely unbound, never orphaned.

Every lane-resolution call site — the audio-thread binding build, `TimelineReconciler`, the AI-tool
`writeLane` path (`TimelineOps`/`TimelineValidator`), and the automation recorder's rebind — goes
through the one shared resolver, `synth::resolveLaneParameter`
(`Source/Timeline/AutomationBinding.h`), so this rule cannot drift between the audio path, the
AI-tool path and the UI path. The resolver's shape and the normalised-range note are in
[`architecture/plugin-layer.md`](../architecture/plugin-layer.md#automation-lanes-on-hosted-plugin-parameters).

The timeline's lane choices (`TimelinePanelComponent::collectAutomationLaneOptions`) offer **"Add lane…"** entries for a hosted plugin's
not-yet-automated instance parameters (there is no `ModuleComponent` knob to right-click for them —
the plugin has its own editor). Choosing one creates a lane with a `RangeSnapshot` of
`{0, 1, default}` (a hosted parameter's native domain is always 0..1) and captures `paramIndexHint`
from the parameter's current index.

**FRO292: the same picker offers one "Add lane…" entry per ACTIVE, not-yet-automated send slot** on
every `ChannelStripModule` in the graph — a send level has no `ModuleComponent` knob either (the
strip is internal-only/hidden, [`modules.md`](modules.md#channel-strip-module-mixer-channel-hidden)),
so its entry points are this picker and the mixer column's own right-click "Automate '<Param>'"
([`mixer/panel.md`](../mixer/panel.md)). An inactive slot is never offered. The entry's
label — "Send to \<target\>" / "Send N (no target)" — is the same `synth::describeSendSlotLabel`
string the send knob's own FRO301 accessible title uses
([`mixer/sends-and-buses.md`](../mixer/sends-and-buses.md#the-send-and-bus-ui)), so the picker entry
and the knob it drives always agree. Unlike a hosted parameter, `sendNLevel` is an ordinary
`RangedAudioParameter`, so the created lane's range comes from its real `NormalisableRange`
(-60..+12 dB) rather than the hosted `{0, 1}` convention.

## Routing kinds

Every CV connection in the graph resolves to one of three routing kinds, defined in `AudioEngine.h`:

```cpp
enum class RoutingKind { AttenuverterChain, DirectCV, PolyBus };
```

| Kind | What it is | How it arises |
|------|-----------|---------------|
| `AttenuverterChain` | A mono source signal passes through an `AttenuverterModule` node before reaching the destination's CV input. This is the standard user-adjustable modulation path. | Created by `AudioEngine::addModRouting()`. The engine automatically inserts an `AttenuverterModule` between source and destination. Amount is set to 1.0 at creation. |
| `DirectCV` | A source output connects directly into a destination's CV/ModCV input channel, with no intermediary attenuverter. | Any non-attenuverter connection into a mod-CV jack (e.g. env output 0 → oscillator Level ch12). |
| `PolyBus` | N per-voice `DirectCV` connections (one per voice) that share the same source module and destination visible jack. The engine collapses them into one logical bus. | Arises when the source's `mapOutputChannel()` and destination's `mapInputChannel()` both describe a poly fan (e.g. ADSR outputs 0-7 → VCA inputs 8-15 in the Poly Pad preset). Also created directly: dragging a cable between two equally-wide poly jacks, or toggling a module's `poly` parameter, creates/rebuilds all N raw connections at once. A mono modulator dropped on a per-voice `ModCV` fan collapses too, with all N edges leaving the same source channel — see [Creating poly connections](#creating-poly-connections). |

## AttenuverterModule internals

`AttenuverterModule` is the intermediary node inserted by `AudioEngine::addModRouting()`. Key
internals:

- **Constructor default Amount = 0.0.** The `amountParam` (`AudioParameterFloat`, range −1.0 to
  1.0) is initialised to `0.0f`.
- **`addModRouting` sets Amount to 1.0.** After inserting the node, `AudioEngine::addModRouting()`
  finds the amount parameter by index and calls `setValueNotifyingHost(1.0f)`, so a freshly
  connected modulation path immediately passes the full signal.
- **`addEmptyModRouting` leaves Amount at 0.0.** It adds an `AttenuverterModule` node without wiring
  it or adjusting its parameter.
- **UI visualisation atomics.** After each `processBlock`, the module writes two
  `std::atomic<float>` members for the UI to read lock-free: `lastOutputPeak` (peak absolute value
  over the processed block, driving the activity display) and `lastModValue` (the mid-block sample
  value, `audioData[numSamples / 2]`, a near-instantaneous reading for modulation rings). Both are
  exposed via `getLastOutputPeak()` and `getLastModValue()`.
- **Bypass behaviour.** When bypassed, `lastOutputPeak` and `lastModValue` are both set to `0.0f`
  and all channels are cleared — no pass-through; an attenuverter in bypass silences its output.
- **Response curve (`synth::ModCurve`).** `setCurve` / `getCurve` (message thread) give the signal a
  curve: a `LfoCustomWave` breakpoint shape over an output range, default straight. The audio thread
  maps channel 0 through a 256-step table **before** the amount and CV code, mirrored around zero
  (`sign(x) * table(min(|x|, 1))`, NaN gives 0), so the amount still scales the curved signal. A
  linear curve runs the original path untouched. The curve is extra state: `getExtraState` is void
  while linear (old projects and linear attenuverters write no `state`), otherwise `ModCurve::toVar`;
  `setExtraState` reads it back through `fromVar`, which turns anything unusable into linear. It is
  trusted-path only (no `setUntrustedExtraState`). Handoff: `setCurve` renders the table and copies
  it into a pending array under a `juce::SpinLock`, then sets an atomic non-linear flag; the audio
  thread try-locks to adopt it and keeps the previous table when the lock is busy. Anything that
  rebuilds an attenuverter chain while keeping its amount copies the curve too.

## The modulation curve

Each attenuverter carries a response curve (`synth::ModCurve`: a breakpoint shape plus an output range, default a straight line)
applied to the signal before the amount. It is saved with the module, copied by snippets, duplicate and the AI state
mapper, and an untrusted apply resolves a bad one to linear.

Every place edits that one curve through `ModCurveEditTarget` (a node id and the editor, never a processor pointer, so a
deleted node is a safe no-op and a safe close):

- **The box** (`ModCurveBox`, 244 x 296): the shared `CurveEditorComponent` in Free mode (double-click the line to add a point, double-click a point to remove it, right-click a point for its menu), a draggable
  middle bend handle, the chips Linear / Exp / Log / S-curve, two range handles on the left edge (min and max output,
  Up/Down 1 percent, Shift 10), saved presets ("Load", "Save...") and Enlarge. Enlarge opens a window titled
  "Curve: <source> to <destination>" with a big editor, the chips, the Snap icon button (the shared `SnapToggleButton`, icon and word) with the Snap mode picker right of it (Time and level, Time only, Level only, remembered; [chrome](../layout/chrome.md#snap-mode-picker); J only flips Snap and keeps the mode) and a Grid label beside its box (1/2 to 1/32 cells across the range, Snap off by default, Shift places freely), Reset and Done. The shape runs edge to edge: every curve editor insets its drawing area by `CurveEditorGeometry::kNodeInsetPx` so the first and last dots are never clipped, and the mod curve editor fixes its visible range at 1.
- **Where it opens**: the curve chip (26 x 18, a Tab stop; accent border when bent) in each mod dot row between the amount
  and the timeline button, the Curve column after Amount in the Mod Matrix (row name "Routing N curve"), and the cable
  right-click item **Edit curve...**. One box is open at a time.
- **Cables**: on a mono cable that has no attenuverter yet, Edit curve... splices one in at amount 1 as ONE undo step
  and one rebuild, so the sound is unchanged while the curve is linear. Poly bus cables get no item.
- **Undo**: one step per gesture (`beginModAmountGesture` / `commitModAmountGesture`); an open box and chip follow undo and
  redo, and close when their node goes. Every chip and glyph of the curve morphs into a new shape and follows a drag
  ([glyph-morph](../layout/glyph-morph.md)).
- **Presets**: `ModCurvePresetStore` lists the four built-ins, then the user's, kept in `mod-curve-presets.json` under the
  settings directory and read on every list so a second box sees a new preset. A corrupt file lists the built-ins only.
- **Keyboard**: the chips are the keyboard path (Tab, Return or Space); a cable has no keyboard focus on the canvas.

### Curve editor keys

The hover tip of every `CurveEditorComponent` (this box, the LFO card, the envelope cards, the shape window) is only its name, the mouse add and the two move chords ("Curve editor: double-click adds, Alt + arrows move a point (Ctrl + Shift + arrows: finely)"; Mac glyphs on the Mac); a long tip covers the curve on a recording (FRO2295, the same kind as FRO1902), and the guard `ThemeSweepTooltips` fails a tip over 90 characters. The full list lives here and in the editor's accessible description:

- **Pick**: Left / Right pick a point; Shift with them selects several; Cmd+A selects all.
- **Move**: Alt with an arrow moves the selection and stops at a neighbour; Alt+Shift with Left / Right moves one point past it; Ctrl+Shift with an arrow moves it finely; Up / Down change the level.
- **Add and remove**: Ctrl+T inserts a point after the current one; Delete removes the selection; double-click adds or removes a point.
- **Copy**: Cmd+C copies, Cmd+V pastes, Cmd+D duplicates.
- **Mouse**: drag points and bend handles; Shift-click adds a point to the selection; drag a box to select several.
- **Undo and redo** of an add or a delete (one dot more or less) keep every other dot and bend handle drawn and still while the line eases (`CurveEditorComponent::singleDotEdit`, FRO2295); any other change of the point count hides all dots while the line morphs.

## The routing snapshot

```cpp
std::vector<ModulationRouting> getModulationRoutings() const;
```

Returns a read-only snapshot of every active modulation routing derived from the
`AudioProcessorGraph`. The struct is:

```cpp
struct ModulationRouting {
    RoutingKind kind;
    NodeID sourceNodeID;
    int    sourceChannelIndex;  // raw graph channel
    int    sourceVisibleJack;   // visible jack index on source
    NodeID destNodeID;
    int    destChannelIndex;    // raw graph channel
    int    destVisibleJack;     // visible jack index on destination
    NodeID attenuverterNodeID;  // valid only for AttenuverterChain
    int    voiceCount;          // 1 for mono routings, N for PolyBus
    float  amount;              // attenuverter amount or 1.0 for direct
    bool   isBypassed;
    bool   hasSource;
    bool   hasDest;
    float  modSignalValue;      // last mid-block sample (UI display)
    float  modSignalPeak;       // peak over last block (UI display)
    PortRole role;
};
```

**This is a derived, read-only view — it is never serialised.** The graph connections and the JSON
preset remain the single source of truth. Because `getModulationRoutings()` is re-derived from the
live graph each time it is called, undo/redo and round-trip preset load/save are unaffected by this
model.

`getActiveModRoutings()` and `getModulationDisplayInfo()` are thin adapters over
`getModulationRoutings()`, retained for legacy call sites.

## Logical-port API

To map raw `AudioProcessorGraph` channel indices onto visible UI jacks, `ModuleBase` provides:

```cpp
enum class PortRole { Audio, ModCV, Pitch, Gate, Midi, Other };

struct LogicalPort {
    int  visibleJackIndex;  // which visible jack a wire anchors to (0..getVisible*PortCount()-1)
    PortRole role;
    bool isPolyGroupHead;   // true only for the lowest raw channel of a poly fan
    int  polyVoiceSpan;     // 1 = mono; N = this is the head of an N-voice fan
};

virtual LogicalPort mapInputChannel(int rawChannel) const;
virtual LogicalPort mapOutputChannel(int rawChannel) const;
```

Poly-capable modules override these to describe fans. The default base implementation clamps any
out-of-range channel to the last visible jack and marks `isPolyGroupHead` based on whether
`rawChannel < getVisible*PortCount()`.

**A module that adds visible jacks must override the mapping for every raw channel it exposes**
rather than inherit that fallback. Any raw channel below `getVisible*PortCount()` that no override
claims is reported as its own `isPolyGroupHead`, so an unclaimed channel becomes a phantom second
head on a real jack and `getJackTargets` hands out a duplicate wire for it.

### JackTarget and getJackTargets

The inverse of `mapInput/OutputChannel` — given a visible jack, returns every poly-group head
anchored to it:

```cpp
struct JackTarget {
    int rawHeadChannel;  // raw channel a wire anchored to this jack should start at
    PortRole role;
    int voiceSpan;       // 1 = mono; N = head of an N-voice fan
};

std::vector<JackTarget> getJackTargets(int visibleJackIndex, bool isInput) const;
```

Normally returns one entry. Poly MIDI's single "Poly Out" jack fronts two fans — Pitch at raw
channel 0 and Gate at raw channel 8 — so it returns both, and the caller
(`GraphEditor::resolvePolyLink`) disambiguates by role. **Never returns empty**: an unmapped jack
falls back to the raw==jack identity, so modules without a logical-port override keep the
pre-logical-port wiring behaviour.

### Port labels

`ModuleBase` also declares virtual port-label accessors:

```cpp
virtual juce::String getInputPortLabel(int channelIndex) const;   // default: "In <N>"
virtual juce::String getOutputPortLabel(int channelIndex) const;  // default: "Out <N>"
```

Modules override these to supply human-readable jack names shown in the UI (for example
`AttenuverterModule` returns `"Signal"` / `"Amount"` for its two inputs and `"Out"` for its output).
The UI reads these labels to annotate jack tooltips and connection indicators with descriptive names
rather than raw channel numbers.

### How GraphEditor uses the logical-port API

1. For every connection in the graph, GraphEditor calls `mapOutputChannel` on the source and
   `mapInputChannel` on the destination to get `LogicalPort` values.
2. The wire is anchored to `sourceVisibleJack` and `destVisibleJack` rather than the raw channel
   number. This collapses N per-voice wires onto a single visible jack. A Dual I/O split on only one
   end is the exception: the split jack is a group head, so its Right (or Left) cable still draws,
   landing on the far end's collapsed `"Audio"` jack.
3. If the engine classifies the routing as `PolyBus`, GraphEditor draws only one wire and overlays
   an "xN" voice-count badge on it (for example "x8"). The cable layer paints behind the cards, so when a card
   covers the midpoint the badge slides along the wire to the nearest spot no card covers
   (`cable_curve_chips::polyBadgeRect`) and shows whole.
4. Mono `DirectCV` wires are drawn without a badge.
5. `AttenuverterChain` wires render a draggable midpoint knob for depth control.

### Creating poly connections

`getJackTargets` and `GraphEditor::resolvePolyLink` drive connection *creation*, not just display:

1. `resolvePolyLink(source, sourceVisibleJack, dest, destVisibleJack)` calls `getJackTargets` on both
   ends and pairs one `JackTarget` from each into a
   `PolyLink { sourceRawChannel, destRawChannel, voiceCount, sourceStride, destStride }`. Pairings are scored:
   matching `PortRole` is the strongest signal (this is what lets Poly MIDI's single "Poly Out" jack
   send Pitch to an Oscillator and Gate to an Amp Env from the same jack); a `ModCV`/`Other` end is a
   wildcard, since mod inputs accept anything; equal fan widths break remaining ties.
2. `voiceCount = min(sourceSpan, destSpan)` with `sourceStride = 1` — a voice-to-voice fan only forms
   when both ends are equally wide. A poly-to-mono cable degrades to one head-to-head wire.
3. **Broadcast exception.** A mono source landing on a per-voice `ModCV` fan sets
   `voiceCount = destSpan` and `sourceStride = 0`, so one source channel feeds all N destination
   channels — a single LFO shakes every voice, as on a hardware poly synth. Deliberately limited to
   `ModCV` for poly voice fans:
   - Broadcasting `Pitch` or `Gate` would make all N voices sound the same note at the same time.
   - Broadcasting `Audio` onto an N-voice poly audio fan would build a paraphonic instrument (N
     voices filtering an identical signal through a *shared* cutoff CV, so the results are
     bit-identical for N times the DSP). That is a legitimate patch, but an explicit one — not a side
     effect of a single drag.
   - **Stereo bus exception.** A mono source into a collapsed Dual I/O `"Audio"` jack
     (`PortRole::Audio`, `voiceSpan == 2`) *does* broadcast with `sourceStride = 0`, duplicating onto
     raw L and R — the usual mono→FX insert. A poly voice fan is `voiceSpan == 8`; a stereo pair is
     exactly 2.
   - **`kRightBase` stereo is not this mechanism.** The voice modules put `Audio R` on a *dedicated*
     block above their mod-CV inputs rather than on a contiguous ch0/ch1 pair, because ch1 is already
     Position/Waveform/Cutoff CV. Each leg is therefore its own jack and its own poly-bus head
     (`isPolyGroupHead` at `kRightBase`, `polyVoiceSpan == 8` in poly), so there is no span-2 group to
     broadcast into — a mono cable reaches `Audio L` only, and a stereo path means two cables. See
     [`modules.md`](modules.md#oscillator-module).
   - **A collapsed stereo source onto a split Left jack** (span-2 `Audio` source, destination jack that is
     the Left of a labelled Left/Right pair) wires the whole pair: `voiceCount = 2`, `sourceStride = 1`,
     and `destStride` is the gap to the destination's real Right leg (1 for the FX and Master, the
     distance to `kRightBase` for the voice modules and the Channel Strip). A hand-built cable that
     reaches only `Audio L` is therefore a mono source or a mono jack, not a stereo one.
   - A poly source into a mono jack never broadcasts either; summing N envelopes onto one CV channel
     is not what the user asked for. The one exception is a poly **Audio** fan cabled to the graph's Audio
     Output: every voice sums onto the leg it lands on (`destStride 0`), like a poly synth's voice mix, and
     Right borrows Left by normalling. It draws as one cable on the head edge, and the Poly toggle turns an
     existing mono pair into that sum fan and back. CV never sums.
4. `GraphEditor::endConnectionDrag` resolves the visible jacks the user dropped a cable between
   through `resolvePolyLink` and adds `voiceCount` connections,
   `{sourceRawChannel + v * sourceStride} -> {destRawChannel + v * destStride}` for each voice. A fan is always
   wired direct — an `AttenuverterModule` is only inserted for a single mono mod wire
   (`voiceCount == 1`), because the engine collapses the N raw edges of a fan into one `PolyBus` for
   display.
5. `GraphEditor::disconnectPort` removes every raw channel a visible jack owns (via
   `getJackTargets`), so "Disconnect" on a poly jack does not leave some voices still wired. The same
   call is used by the right-click port menu and, when
   *Settings → Preferences → Double-click port to disconnect* is on (the default), by double-clicking
   a connected jack.
6. Toggling a module's `poly` parameter calls `GraphEditor::rewireForPolyChange`, which re-anchors
   every cable touching that module: mono cables fan out to N voices when both ends go poly, fans
   collapse back to one wire when poly is switched off, and an attenuverter-mediated mod wire is
   recreated (carrying its amount across) or replaced by a direct fan as appropriate. MIDI
   connections are never moved. `ModuleComponent` snapshots the module's raw→`LogicalPort` maps just
   before the toggle, because by the time the parameter listener fires the live mapping already
   reflects the new layout — only the snapshot can say which visible jack an existing raw connection
   used to be anchored to.

### The Poly toggle

(The same switch is on each instrument track's header as one note / chord icon toggle: [the Mono/Poly switch](../timeline/tracks.md#the-monopoly-switch).)

A user click on the **Poly** pill (or Space on it) of an Oscillator, Wavetable, Noise, Filter, ADSR or VCA
switches the whole **voice graph** of that module, not the one card. (A folded macro face's Poly switch is different:
it sets exactly the poly-capable members of the macro through `setNodesPoly`, as one undo step, and asks no
other-tracks question; [macro cards](../layout/macro-cards.md#a-folded-macro-with-a-face).) `PolyChainController`
(`Source/UI/Graph/PolyChain/`) does it as ONE undo step:

1. **The voice graph** (`planPolyVoiceGraph`, `Source/Mixer/ChannelFlows/PolyVoiceGraph.cpp`) is an undirected walk
   over every cable (audio, CV, MIDI) from the clicked module. It reaches but does not expand through a Channel
   Strip, Master, a track source (Track In / Track Audio), a Gate / EQ / Compressor, a Record Tap and an Audio
   Output (a different channel starts there), and never crosses a sidechain key. Macro port nodes and hidden
   attenuverters are ordinary nodes to it, so a module inside a macro and one wired into the macro are one voice
   graph. Parallel branches (two oscillators, several filters or envelopes) are in by construction.
2. **Tracks.** A node belongs to track T when it is forward-reachable from T's source node (stopping at a strip). If
   the voice graph holds modules owned only by other tracks, a question comes first: "This also changes N modules on
   Bass and Lead." with **This track only** (default, Return), **Include connected tracks** and **Cancel** (Esc,
   nothing changes). With none, there is no question.
3. **The change** (`applyPolyVoiceGraph`). Every poly-capable module in the chosen set gets the clicked pill's new
   value; each card re-anchors its own cables as it hears the parameter change (point 6 above).
   - **Turning poly on:** for each set of voices that just went poly (Oscillator, Wavetable, ADSR) one **Poly MIDI**
     node is inserted, however many MIDI sources feed them: sources that share a voice module (a Track In and a Poly
     Sequencer both into one Oscillator) merge at that one Poly MIDI's input, so one voice allocator hands out every
     note (reused when any of those sources already feeds one; `insertPolyMidi`, guard `PolyTurnOn.*`). Wired source
     MIDI -> Poly MIDI, Poly MIDI pitch ch0-7 -> each Oscillator/Wavetable pitch, Poly MIDI gate ch8-15 -> each ADSR
     gate and each Oscillator/Wavetable Gate (so every note restarts the voice's phase), and placed beside what it feeds (`placeNewModulesBesideConnections`, joining that module's macro). Inside a macro it takes the room the macro already has: its natural spot (a layer gap left of the module it feeds), nudged right and down within the member span to the first spot left of that module that covers no card, so the macro does not grow; only a macro with no such room grows. Outside a macro it sits on the fed module's row, right of its MIDI source. The raw
     MIDI cable into a poly **ADSR** is then removed: a poly ADSR takes its gates from Poly MIDI and never reads raw MIDI.
     An Oscillator's or Wavetable's raw MIDI cable stays: poly voice 0 still restarts on a raw note-on and plays a raw
     note's pitch when no pitch CV is patched, so it is not redundant. A source's cable into a mono module is never touched.
   - **Turning poly off:** the Poly MIDI -> module cables to the modules going mono are removed, each of those modules
     gets a raw MIDI cable from each source that fed the Poly MIDI (if missing; so poly on then off returns the original
     cables), and a Poly MIDI left with no outgoing cable is removed. The result is a mono patch that plays every note.
4. **Feedback.** The click glides like Cmd+Z of it does (`PolyChainController::commit` opens the same restore
   `CardGlideAnimator::Scope` and cable retract/grow `AppUndoManager::applyHistoryStep` does, [undo-glide.md](../layout/undo-glide.md)):
   the Poly MIDI card grows in or shrinks away and its cables grow out of or pull back into their jacks; Reduce Motion
   and Animations Off are handled by the shared helpers. A change that reached beyond the clicked module shows a toast, "Made 4 modules poly" / "Made 4
   modules mono", with **Undo** ([`chrome.md`](../layout/chrome.md#toast)).
5. **Only a user click propagates.** The pill does not toggle itself (`CardBody::installPolyPill`: `setClickingTogglesState(false)`; its attachment
   follows the parameter; the click goes to `GraphEditor::getPolyChain()`, and the track header's switch reads `TrackHeaderHost::getTrackPolyState`, never the graph), so no second or half undo step exists. Setting the parameter any other way (undo/redo
   restore, project load, the AI, MIDI Learn, automation) changes that one module and never reaches the controller.
6. **A new module joins.** `GraphEditor::connectPorts` (every drag, smart connection, insert-between and port-panel
   cable) asks `joinConnectedModules` first: a poly-capable module with **no cables at all** that is cabled to a
   poly-ON poly-capable module or a Poly MIDI becomes poly too, inside the cable's own undo step. A module that
   already had a cable is never flipped. A delete-heal restores wiring and does not count (`SuppressJoin`).

## isAutoPromotableModTarget

```cpp
virtual bool isAutoPromotableModTarget(int dstChannel) const;
```

The default implementation returns `true` if `dstChannel` appears in `getModulationTargets()`.
Poly-capable modules override it to return `false` when `poly == true`:

```cpp
bool isAutoPromotableModTarget(int dstChannel) const override {
    if (polyParam->get()) return false;
    return ModuleBase::isAutoPromotableModTarget(dstChannel);
}
```

**Why.** `AIStateMapper` uses `isAutoPromotableModTarget` to decide whether to auto-wrap a connection
in an `AttenuverterModule` when applying JSON patches. When a module is in poly mode, direct CV
connections into the poly shared-CV block must stay as plain `DirectCV` routings rather than being
auto-wrapped, so returning `false` prevents the auto-promotion.

## Envelope modulation in the Poly Pad preset

The Poly Pad factory preset demonstrates two distinct modulation kinds for the same Amp Env module.

**Amp Env → VCA is a `PolyBus`.** The Amp Env module runs in poly mode (8 outputs, one per voice) and
the VCA runs in poly mode (8 CV inputs at channels 8-15, one per voice). The preset connects ADSR
output ch0 → VCA input ch8 (voice 0 envelope → voice 0 gain CV), ch1 → ch9, and so on to ch7 → ch15.
`getModulationRoutings()` sees 8 `DirectCV` connections that share the same source module and
destination visible jack (the VCA CV jack, index 1) and classifies them as a single `PolyBus` with
`voiceCount = 8`. GraphEditor draws one wire with an "x8" badge. Per-voice amplitude is fully
independent: when voice 3 releases, only voice 3's envelope falls.

**Amp Env → Oscillator Level is a `DirectCV`.** The preset also connects ADSR output ch0 (voice 0's
envelope) directly to Oscillator input ch12 (the shared Level CV): a single connection from one raw
channel to one raw channel, without an attenuverter and without a poly fan. `getModulationRoutings()`
returns it as `DirectCV` with `voiceCount = 1` and GraphEditor draws a normal single wire without a
badge. All 8 oscillator voices share the same level modulation (the voice-0 envelope signal).

That combination — `PolyBus` for per-voice gate control, `DirectCV` for a shared timbre parameter —
is a common pattern when building poly patches.

## Modulation rings on knobs

`ModuleComponent` renders modulation rings on knobs for any active modulation targeting that module.
It calls `AudioEngine::getModulationRoutings()` (via the `GraphEditor`'s cached snapshot) to find
which knobs have live modulation and paints a ring overlay proportional to the routed signal value,
giving a real-time visual indication of modulation depth directly on the parameter knob.
A card fader (`CardFader`, [module-card.md](../layout/module-card.md#faders-switches-and-steppers))
shows the same routing as a bar beside its slot, from the base value to base + CV, in
`mod-ring-positive` / `mod-ring-negative`, painted from the same snapshot in the same pass
(`ModuleComponentModRings.cpp`); Alt-drag or a drag started on the bar adjusts the routing's amount.

A ring follows the editor's 30 Hz tick, not the 15 Hz card tick: while a modulation moves, `ModRingPump` steps the
rings of the cards on screen once per tick, from values refreshed in place
(`AudioEngine::refreshModulationDisplayValues`; the 30 Hz tick keeps the full rebuild for structure). Each frame
repaints only the ring's drawn box, and only when the ring would draw differently
([rendering](../layout/rendering.md#gated-timers-not-free-running-ones),
[mod-ring-fade](../layout/mod-ring-fade.md)).

**Which knob a ring belongs on is `getModRingSliderIndex()`'s call, and it returns -1 for a knob that
is not visible.** A card can page its controls (a stored layout's tab strip,
[`layout/module-card.md`](../layout/module-card.md#tab-strips)), and a knob on an unselected tab keeps the bounds it
had when its tab was last laid out — so a ring drawn straight from `sliders[i]->getBounds()` paints
an orange arc over empty card. The rule lives in that one accessor so it can be tested without a
themed LookAndFeel and a live routing.

### The depth band: how far a routing COULD move the knob

Under the live ring, `paintModulationRings` also draws a **depth band**: the arc between the
knob's reachable extremes, visible even while the source is at rest (`modSignalValue == 0`) —
answering "how far could this move", not just "where is it now". One band per routing (two
routings on one knob draw two separate bands, never summed), at `theme.metrics.modDepthBandAlpha`
(30%) over the same `modRingPositive`/`modRingNegative` tokens the live ring uses.

The range comes from `ModuleBase::isModSourceBipolar()` (default `true`) and the routing's
attenuverter `amount` (`AudioEngine::ModulationDisplayInfo::amount`, real range -1..1; `1.0` for a
DirectCV/PolyBus routing, which has no attenuverter):

- **Bipolar** source (an LFO, a Macro not locked unipolar) → `[base - |amount|, base + |amount|]`.
  A negative amount inverts phase, not the reachable range, so the band always straddles the
  knob's current value symmetrically.
- **Unipolar** source (`ADSRModule`, `EnvelopeFollowerModule` — anything only rising from rest) →
  `[base, base + amount]`, or `[base + amount, base]` when `amount` is negative (a unipolar source
  dialled to pull the knob DOWN from rest, which also switches the band to `modRingNegative`).

Both ends clamp to `[0, 1]`. The pure start/end-norm math lives in
`ModuleComponentModBand.h::modDepthBandRange` so it is unit-testable with no `ModuleComponent` or
`LookAndFeel` involved (`ModuleComponentModBandTests.cpp`); the ring and the band it sits under
share ONE angle-mapping helper (`AppLookAndFeel::modRingAngleForNorm`), so they can never drift
apart geometrically.

### Drag the ring to adjust a routing's amount, without touching the knob

A knob with a live **AttenuverterChain** routing (not DirectCV/PolyBus — those have no attenuverter
to adjust) can have that routing's `amount` dragged directly from the card: Alt-drag anywhere on
the knob, or a plain drag starting within the ring's own annulus (+/-5px of its radius). Either
claims the WHOLE gesture through `CardKnobSlider` (`Source/UI/Graph/ModuleComponent/
CardKnobSlider.h`) — the knob's own value never moves while it is active, and an ordinary
centre-of-knob drag (no Alt, not on the ring) still moves the knob exactly as before.

The drag itself goes through `GraphEditor::beginModAmountGesture()` /
`adjustModAmount(attenuverterNodeID, delta)` / `commitModAmountGesture()`
(`GraphEditorModAmount.cpp`) — the SAME path the cable's own midpoint amount knob
(`docs/layout/cables.md`) has always used, so the two gestures can never diverge: same delta/clamp
math, same undo shape (`beginGesture` on the first mouseDown, `endGesture` on
mouseUp).

### A target binds to its parameter, never to a label

The knob a ring (and a [knob drop](#drag-to-knob-modulation)) resolves to is found through the
target's **bound parameter**, `ModuleBase::parameterForModTarget()`, which `ModuleComponent::
sliderIndexForModTarget()` turns into a knob index:

1. `ModulationTarget::paramId` set → the `RangedAudioParameter` with that `paramID`.
2. Otherwise → the parameter whose display name equals the jack label `name`.
3. Neither → no knob (Oscillator's Pitch CV; Wavetable's Sync input).

The reverse also holds: a knob can have no jack. The Oscillator's Phase and Rand have none, because they are read once when a note starts; its Fixed rate takes a cable on the knob (ch28, no gutter jack).

A module sets `paramId` whenever its jack label is not the knob's name — the jack is "Rate", the
knob "Rate"; the VCA's Level knob takes its cable on its own knob-only "Level" channel (its "CV" jack is
the gate and binds no knob, [modules.md](modules.md#vca-amplifier-module)); Wavetable's "Warp" jack drives
"Warp Amt". Matching the label against the knob's `componentID` (the parameter's display name) was
the pre-`paramId` rule, and it silently found nothing on every FX module whose labels carry no
unit: no ring, and a cable released on the knob fell through to the canvas. `paramId` is a third
aggregate member, so `{"Depth", 3}` still compiles and still resolves by name — only the
mismatched jacks needed touching, and `ModulationTargetBindingTests` sweeps every factory module so
a new mismatch cannot ship (a jack that really has no knob goes in that test's `knoblessTargets()`
list, with a reason).

**Right-click any knob → "Automate '\<Param\>'"** opens that parameter's automation lane under its
track in the timeline panel (creating the lane on first use, the track folds open) — see
[`timeline/automation.md`](../timeline/automation.md#the-knob-entry-point) for the full path
(`ModuleComponent` → `GraphEditor::onAutomateParameterRequested` → `MainComponent::automateParameter`).

### Hover highlight and the chip

A knob's ring and the cable that drives it are hover-correlated in both directions
(`GraphEditor::HoveredModTarget`, `docs/layout/cables.md#hover`): hovering the `AttenuverterChain`
cable that [lands on this knob](../layout/cables.md#knob-landing) highlights the ring, and hovering
the ring/knob highlights the cable. The ring's highlight is `AppLookAndFeel::drawModulationRing`'s
`hovered` flag — the stroke widens by `Theme::Metrics::modRingHoverWidthBoost` and the colour gets
the same `brighter(0.3)` treatment a hovered cable already gets, no new colour token.

While either side of that correlation is hovered, a stack of small chips appears just under the knob's value
box, one row per modulation source on it: `"<source name> <signed percent>"` (the source name as in [names](../timeline/modulators.md#what-a-modulation-is-called)), e.g. `"LFO 1 +63%"` then
`"Sequencer · Mod -40%"`, each row with a small swatch dot (`modRingPositive` or `modRingNegative` by the amount's sign). The
percent is the attenuverter's `amount` (`ModulationDisplayInfo::amount`) rounded to the nearest
whole number; the source name is the routing's source node's `getName()` (the same identity the mod
matrix labels a source with, looking through macro ports: `synth::ui::knobModSources`, `UI/Graph/ModDot/KnobModSources.h`).
Bypassed sources and sources with no name are left out. The stack lists at most four sources and then one
`"+N more"` row; the source the dot drag adjusts (the [last-chosen source](#the-mod-dot-drag-an-amount-from-the-landing-dot))
is **bold** and always listed. Rows are formatted by `synth::ui::formatModHoverChipText` and chosen by
`synth::ui::modHoverChipRows` (`ModuleComponentModChip.h`, unit-tested in isolation the same way `modDepthBandRange` is),
drawn in the knob-value-box mono font, each row on the tooltip's own box (`synth::theme::paintTooltipBox`, the painter `drawTooltip` uses: opaque `surfaceHi`, `border`, radius 5). The stack fades in over 160 ms and out over 110 ms with the shared `ShownFade` (`synth::ui::ModChipFade`), keeping its last rows through the fade-out so it fades with its text; Reduce Motion makes it the plain 80 ms fade and Animations Off lands it at once. The stack is never clipped: it hangs under the knob
when it fits inside the card, flips above the knob when the knob is in the card's last row, and as a last resort is pushed
up (or left) just far enough to stay whole (`synth::ui::modChipRowRects`, `synth::ui::modHoverChipRects`). While the
knob's own sources panel is open the stack is not drawn: the panel lists the same sources, and the chip would peek out
from under it (`synth::ui::modHoverChipShows`). A left click on the dot (or Return on its button) opens the panel, and
the chip fades out on that click through the same fade, stays gone while the panel is open and fades back in when it
closes (Esc, a click away) with the pointer still on the knob: the dot's controller repaints the card whenever the
panel opens or closes (`ModDotController::repaintCard`), because the chip follows the card's paint. The panel's window
takes the knob's mouse-exit while it is open and no mouse-enter follows until the pointer moves, so on close
`ModDotController::popoverClosed` restores the hovered knob when the pointer rests on the dot (the popover pointer seam,
`PopoverPointer.h`). Tests:
`ModChipClickHideTests.cpp` (per-frame alpha under Full, Reduce Motion and Animations Off); scenario
`mod-chip-hides-on-dot-click`.

The same stack is the mod dot's [drag readout](#the-mod-dot-drag-an-amount-from-the-landing-dot): during a dot drag or key
step it shows under that knob even when the pointer is not on it, and the dragged source's row shows the live amount.

### The mod dot: drag an amount from the landing dot

The small dot where a modulation cable lands on a knob or fader is a handle. Press it and drag up or
down: the amount of the source chosen last changes live (up is more, down is less, one pixel is one
percent, from where the press started, clamped to -100..+100 percent) and the ring and depth band
follow. The readout is the [chip stack under the knob](#hover-highlight-and-the-chip): the dragged source's row
(bold, `"LFO 1 +42%"` with its colour swatch) shows the live amount, and it fades out when you let go. The value
stays; the whole drag is **one** undo step ("Change modulation amount", Cmd+Z). Esc during the drag
puts the starting amount back and leaves no undo step. A press that moves under 3 px is a click, which
opens the dot's panel ([below](#the-mod-dot-menu)) through `ModDotController::onModDotClicked`, and only that panel: the
card hears the knob's release as a listener, in the knob's own space, and ignores it (`ModuleComponent::mouseUp` acts only
on releases in its own space), so it can never also read it as a click on a jack and open the port panel.

* **Last-chosen source.** Session-only, never saved in the project, per (card, destination channel).
  The default is the first attenuverter routing on the knob; `ModDotController::setLastChosen` changes
  it, and a stored choice that no longer exists falls back to the default.
* **Cmd-drag re-routes.** Cmd+press on the dot keeps the old behaviour of picking the cable up to
  re-drag it. A dot with no attenuverter routing (nothing to adjust, or a direct/poly cable) also still
  starts a cable drag on a plain press.
* **Keyboard.** The dot has its own Tab stop right after its knob (`ModDotButton`, named "Cutoff
  modulation, 2 sources", tooltip "Modulation sources for Cutoff. Double-click to remove"). Up and Down change the last-chosen
  source's amount by 1 percent, Shift by 10 percent, each key press one undo step with the same tooltip
  and a screen-reader announcement ("LFO 1, +42 percent", once per whole percent); Return and Space
  open the dot's panel like a click.
* **Right-click.** A right press (or Ctrl-click) on the dot opens only the knob's own menu (Automate, MIDI learn), never the
  panel and never a cable pickup: `CardControlGestures::claimMouseDown` declines every claim on a popup-menu press.
  The guard test is `ARightPressOnTheDotOfEveryModulatedControlOpensOneMenuAndNoPanel`.
* **Where it lives.** `ModDotTooltip` holds the readout (which source, its live amount) and its fade; the card
  paints it as the chip stack (`ModuleComponentModChip.cpp`), repainting as the amount and opacity change. The gesture is a
  third claim on `CardControlGestures` (`wantsModDotGesture`/`onModDotGesture`), asked after the
  ring-amount drag and before the cable pickup, wired in `ModuleComponent::wireCardControlGestures`;
  the behaviour is `ModDotController` (`Source/UI/Graph/ModDot/`), owned by `GraphEditor`.

### The mod dot menu

(A click on a plain jack opens the sibling [port connections panel](../layout/cables.md#port-connections-panel), built from the same parts. A modulation cable listed there, from the jack it lands on or the jack it leaves, is this panel's own row with the same amount bar, typed percent, curve chip and show in timeline, laid out on one line like this panel's, and both panels wire them through one helper, `wireModSourceRow` in `ModSourceRowWiring.cpp`. Tab walks a row in reading order, set explicitly by `ModDotSourceRow`: bar, percent, curve chip, show in timeline, then remove, on both panels. A destination reads "Module · Control Name" with every word capitalised (e.g. "Drum Kit · Pad 1 Level"; the module is left out only on the panel of the card the control belongs to). A name too long for its area is shortened on one line, least important first. A source row of a knob's panel cuts the source module at its end, keeping its number ("Sequ… 1 · Mod"), and cuts the output's middle only when nothing else is left; a port panel row cuts the control name in the middle ("Pad…vel"), then the module name at its end, and never drops the module before the control. The full name is the tooltip and the screen-reader title.)

A click on a knob's mod dot (or Return/Space on its Tab stop) opens a small panel beside the dot, with an arrow on its
edge pointing at the dot; a second click on the dot closes it. While it is open the dot carries the `accent` ring. The
panel is one outlined shape (`ModDotPanelGeometry::outline`: the rounded body and the arrow are a single path, so there
is no separate callout arrow) in a window of its own, `ModDotPanelFrame`: right of the dot, or left when the screen has
no room. Near the bottom of the screen it slides up to stay fully on screen while the arrow tip stays level with the
dot's centre, and it keeps doing so frame by frame as the panel grows (`ModDotPanelGeometry::place`, pinned by
`ModDotPanelGeometryTests`). The window is not modal: a press anywhere else closes it (the edits already applied),
except while "Pick on canvas" is on, and it fades in and out like every popup (`PopupMotion`), growing out of the dot (the whole panel scales from 40% with a 3% overshoot while it fades in) and shrinking back toward it on Esc, click-away or a pick. `ModDotPopover`
(`Source/UI/Graph/ModDot/`) is the panel inside it; everything it paints uses the theme tokens itself (`ModDotPalette`).
The window owns a tooltip window of its own (`ModDotPanelFrame::installTooltipWindow`, the shared
`AppTooltipWindow` with its fade and the "Show info tooltips" preference), a child of the frame, because the main
window's tooltip covers only its own tree; tooltip texts are kept short enough to fit the panel's width. The window is
made the key window and focus is taken as soon as it can be (retried for about two seconds); if a control
that held focus goes away (a removed row, a folded list) the panel's tick moves focus to its first control, so Esc and
the arrows keep working.

**From the knob itself**, with no source yet too (`ModuleComponentModDot.cpp`): **Return** on a focused knob, fader or morph map X/Y slider (the rebindable `canvasEnterCard`: one level in, card to control, control to menu; controls that already use Return keep it); **Modulate '<Name>'**, first in the control's right-click menu, showing that key; **Shift+F10** on the knob or its dot opens that menu beside the knob with Modulate highlighted, so Return picks it. The panel opens beside the dot, or beside the knob when it has none; Esc returns the keys to the knob. A Drum Kit pad or hosted plugin knob offers it too, before it has a modulation slot: opening the panel claims nothing (no slot, no undo step), the first source added claims one, and the open panel follows the slot if an undo or a removal frees it (a kit or plugin with every slot taken offers no Modulate). For reference, Serum 2 puts mod sources in the knob's right-click menu with no documented key; Bitwig assigns by arming a modulator and dragging the target.

* **Rows** ("Cutoff · modulation"). One row per source on the knob (`synth::ui::knobModSources`, macro ports looked
  through, so a row names the LFO, not the inlet): a swatch (`modRingPositive` from 0 up, `modRingNegative` below), the
  source's name, an amount fader, the signed amount in the mono font, "Show <Source> in timeline" and "Remove <Source>".
  The fader is the Design System fader a module card shows (`ModDotAmountBar`, a horizontal `juce::Slider` painted by
  `AppLookAndFeel`, -100 to +100 percent); the row's controls are a theme spacing unit (`ModDotPalette::space`) apart,
  so the icons never touch the fader or the amount. The icons are always in colour, resting, hovered or focused
  (`modDotGlyphColour`): remove in the negative colour (with a pulse in the remove-highlight mode), show in timeline
  and the crosshair in the positive one, the list in the accent. Resting the pointer on any of them shows its tooltip.
  Dragging the fader edits live (the ring follows) as ONE undo step; typing in the amount (click it, Return applies as
  one step, Esc cancels) is one step too. Clicking a row, or focusing it, selects it (a 10 percent accent tint) and
  calls `ModDotController::setLastChosen`, so a dot drag edits that source next; the chosen source's row is selected
  when the panel opens.
* **Disconnect all** is one icon-only button (the unlink glyph, name and tooltip "Disconnect all connections") at the
  right end of the panel's title row, shown from two sources up and aligned with the rows' remove column. It removes every
  source of the knob as one undo step through `ModDotController::removeAllSources`; the source modules stay and no "Remove
  LFO" question is asked, like the port panel's Disconnect all. It is a focus stop after the Add source split button.
* With its last source gone the panel reads **Nothing moves this control yet.** above Add source; the words fade in as the last row shrinks away.
* **Add source** is a split button under the rows, after a divider (`SplitButton`, `Source/UI/Layout/SplitButton.h`, shared with the hosted plugin card's add-controls button). The left half (list icon,
  "Add source", tooltip "Add source from a list") unfolds the source list in the same panel, directly under the rows,
  which stay visible above it; a second click or Esc folds it back. The right half (crosshair icon, "Pick on canvas")
  starts the canvas pick below. Each half is its own Tab stop with the accent focus ring; Left and Right hop between
  them. A half is drawn lit while its mode is on.
* **The source list** (`ModDotAddSourcePage`, unfolded). A pill search field (focused on opening) and "Expand all" /
  "Collapse all", then collapsible groups: LFOs, Envelopes, Macros, MIDI, then the Mod Matrix's other categories
  (Sequencers, Oscillators, Filters, Effects, Other), each only when it has a source. The groups are
  `synth::ui::enumerateModSources` regrouped (`ModSourceCatalog.h`): the SAME list the Mod Matrix's source combos are
  built from, so the two always offer the same sources; macro ports and the card itself are left out. Each row shows on
  the right how many things that source already moves (`modSourceTargetCounts`: the modulation routings leaving it,
  macro ports looked through, each destination jack counted once): "1 target", "N targets", or "Not used yet". A
  source already on this knob (same module and output) is greyed and cannot be picked twice. The search is the shared
  matcher (`UI/Layout/SearchMatch.h`: every word must match, matched letters highlighted); while it has text, groups
  with a match are open and the rest hidden, clearing it puts back the folds the user had, and no hit reads "No source
  matches". Return picks the best match.
* **New module.** While the search has text, a last group "New module" offers "New <module>" rows, each with a small
  "New" tag, for the module types that match the query and can be a source: the authorable LFO, envelope, macro,
  sequencer and oscillator types (`newModuleSources`, probed from the module factory once, like the Dual I/O list; the
  new source reads the module's first modulation output). The ADSR, Amp Env and Filter Env factory keys are one
  module class, so they are ONE row, "New Env" (it creates an ADSR; "envelope", "adsr", "amp env" and "filter env" all
  find it, and every key stays loadable). Choosing one creates the module beside the knob's card and
  connects it, as ONE undo step (`GraphEditor::addModulationSourceModule`: the card, its place and any room made for it,
  the cable through the macro-port seam, its depth, and joining the card's macro when it is in one). Return prefers an
  existing match to a new module.
* **Picking a source** from the list connects it through the same programmatic routing seam as the Mod Matrix and the
  timeline's "Add modulator" (`GraphEditor::connectModulationSource`, which `connectExistingModulator` wraps), so
  macro ports are minted where a macro boundary is crossed. The new routing starts at +25 percent
  (`kModDotNewSourceDepth`); the cable, its depth and any ports are ONE undo step. The list folds and the new row grows
  in selected (and chosen for a later dot drag).
* **Pick on canvas.** The right half puts the [shared pick layer](../layout/cables.md#picking-on-the-canvas) over the
  canvas (`ModDotCanvasPicker`). A press on an output jack adds that output; a press on a module adds its only free
  output, or its only free modulation output, and a module that leaves a choice lists its outputs at the pointer. The new
  source starts at +25 percent, one undo step, its row selected, and the panel stays open. The knob's own card and
  sources already on it cannot be picked. Esc, the half again or the canvas being rebuilt
  (`ModDotController::endCanvasPick`) ends it. The Add source list is the keyboard path to the same outputs.
* **Remove** goes through the same path as the timeline's "Remove modulator" (`ModDotController::host.removeModulator`,
  set by `MainComponent` to `removeModulator`): the routing and its amount lane go in one undo step, the ports it
  crossed are swept, and removing an LFO's last destination asks first (Remove LFO, Keep module or Cancel, with a
  Remember my choice box: [asking first](../timeline/automation.md)). A double-click on the dot or on the cable takes
  this same path. With no host set (a canvas test) it falls back
  to `GraphEditor::removeModulationChain`.
  The row shrinks toward its centre (180 ms) and the rows below then close the gap (200 ms); Cmd+Z opens the gap, grows
  the row back and fades a thin accent outline around it (a plain fade under Reduce Motion, at once off screen):
  [delete and undo animation](../layout/animation.md#delete-and-undo-animation).
* **Double-click the dot to remove.** With ONE source on the knob, a double-click on its dot removes that connection
  as one undo step: the cable animates out and the attenuverter and any macro-port hop it used go with it, the source
  module stays unless it was that LFO's last destination, which asks first like Remove above (`ModDotController::
  removeChain`, then the same `host.removeModulator`, via `ModDotController::dotDoubleClicked`; without a host
  `GraphEditor::removeModulationChain`); Cmd+Z brings it all back. With SEVERAL sources it opens this panel (or keeps it open) with every remove button drawn in the negative
  colour at full strength, with one short pulse (none under reduced motion) and "Choose a source to remove"
  announced; removing one there is the normal Remove above. The same applies to a double-click on a visible CV jack
  that drives a knob's modulation (`ModuleComponent::handleModJackDoubleClick`; the panel then points at the card).
  Gated by the preference "Double-click port to disconnect" (on by default); off, a double-click is two clicks. The
  panel is not modal, so the dot receives the second press itself. The knob's own double-click-to-reset is skipped
  when the dot claimed the press.
* **Show in timeline** (`host.revealModulator` -> `MainComponent::revealModulatorInTimeline`) opens the Timeline tab and
  shows the lane of the knob's parameter, where its modulator rows sit. A parameter with no lane gets one the way
  "Automate" makes it (`automateParameter`, one undo step); the view scrolls to the lane row, not to the single
  modulator row under it. A MIDI clip open in the timeline (piano roll) is closed first, so the lanes are showing.
* **Closing and keys.** A press outside closes it, the edits already applied. Esc steps back: it closes a
  row's curve box, then the pick's choice list, stops a canvas pick, clears the search, folds the list, then closes;
  focus moves into the panel on open and back to the dot's button on close. Up and Down walk the rows, the split button and (with the list open) the group headers and source
  rows; Left and Right on an amount bar step 1 percent (Shift 10), each key press one undo step; on a group header Left
  folds, Right unfolds, Return toggles.
* **Accessibility.** Every control has a keyboard stop with the accent focus ring, a name and a tooltip: the bar is a
  slider ("<Source> amount", the value in percent, tooltip "Drag to change <Source> amount", description "How strongly <Source> moves <Param>"), the halves
  read "Add source" / "Add source, list open" and "Pick on canvas" / "Pick on canvas, on", the group headers read
  "LFOs, expanded" / "collapsed", a source row reads "<Source>, 2 targets" (", added" when it is on the knob) and a new
  module row "New ADSR, new module". The `ModDotPopover` surface is audited in
  `Tests/UI/Accessibility/AccessibilityCoverageTests.cpp`.
* **Where it lives.** The panel and its parts are `ModDotPopover` (+ `ModDotPanelFrame`, `ModDotPanelGeometry`),
  `ModDotSourcesPage` (+ `ModDotSourceRow`, `ModDotAmountBar`; the shared `SplitButton`), `ModDotAddSourcePage` (+
  `ModDotAddSourceParts`) and `ModDotPopoverPick`, which runs the canvas pick (`ModDotCanvasPicker` with the shared
  `CanvasPick/` pointer label, choice list and veil); `ModDotController` opens it (`popoverLauncher` is the seam a
  headless test uses instead of a real window) and follows the graph with it open on the editor's tick. Motion:
  [animation.md](../layout/animation.md#what-moves-and-how).

## Drag-to-knob modulation

A cable released **on a knob** connects the source to that parameter's CV jack. This is the primary
way to patch modulation, and for a knob-bound jack (FRO312, below) it is the ONLY way — the gutter
jack it used to also be reachable from is gone.

### FRO312: a knob-bound gutter jack is hidden

A visible input jack is **knob-bound** when it is a `ModulationTarget` whose knob resolves on this
card right now (`ModuleComponent::isInputJackKnobBound`, `sliderIndexForModTarget(target) >= 0`) —
recomputed live on every call (never cached across a layout), so a poly toggle or Dual I/O change
that changes which knob is visible changes which jacks are hidden on the very next repaint. A knob in a
layout's tab section never binds its jack, selected or not, so a tab switch never moves a jack
([module-card.md](../layout/module-card.md#tab-strips)). A knob-bound jack:

- draws no gutter dot or label at all (`ModuleComponent::paint`'s input loop iterates
  `drawnInputJackIndices()`, not every visible index);
- a target flagged `ModulationTarget::knobOnly` (the Filter's Custom CV, the LFO's Morph X/Y, the shared Level, Mix and Pan, the Voice Mixer's Level, the Level of Drum Kit, Pluck and Mallet, Pluck's Body, Mallet's Tremolo and the Oscillator's Fixed rate) is left out of that list even
  while its knob is hidden, so a mode that hides the knob never brings its jack back into the gutter;
- is never hit-tested by `getPortForPoint` (same list), so a mouse-down there falls through to the
  knob's own gesture handling instead of starting a jack drag;
- still fully participates in the routing model — an existing or saved connection into that raw
  channel is never torn down, unlike the macro bank's hidden-jack precedent
  (`GraphEditorLayoutTests.ShrinkingTheMacroBankDropsRoutingsOnTheJacksItHides`). Its cable simply
  lands on the knob instead of the (now absent) jack — see [knob
  landing](../layout/cables.md#knob-landing) for how every cable kind resolves this through
  `ModuleComponent::getPortCenter` itself.

The remaining jacks — audio, pitch, gate, MIDI, and any CV jack with no bound knob (Oscillator's
Pitch CV, still a bare jack) — draw packed with no gaps, so a card whose knob-bound jacks were the
only inputs it had gets an empty left column and reserves no dead space for them
(`ModuleComponent::getContentTopY` clears the last DRAWN jack, not the last visible one).
`ModuleComponent::drawnInputJackIndices()` is the one list every caller (paint, hit-testing,
`getInputPortColumns`) reads, so they can never disagree about which jacks are actually on screen.

Dropping a cable directly on the knob still works exactly as described below
(`getModTargetPortForPoint`); picking up or disconnecting an existing knob-landed cable now goes
through the same near-the-landing-dot click the ring-amount-drag gesture already claims clicks
near — see [the landing dot](../layout/cables.md#knob-landing).

- `ModuleComponent::getModTargetPortForPoint()` walks `getModulationTargets()`, resolves each target
  to its knob through the [bound parameter](#a-target-binds-to-its-parameter-never-to-a-label)
  (`sliderIndexForModTarget`, which also says -1 for a knob on a hidden tab page), and reports the
  first visible rotary containing the point as the input `Port` its CV jack would be.
- `GraphEditor::endConnectionDrag()` consults it **only as a fallback**, so an actual jack under the
  cursor still wins, and **only for a cable dragged from an output** — a mod source drives a
  destination, and honouring the reverse would wire it backwards. The `Port` it gets back names
  the jack by **raw channel** (the target's `channelIndex`); the drop path speaks in visible jack
  indices, so it maps through `mapInputChannel().visibleJackIndex` first. On a collapsed stereo
  pair the two differ by one, and before the mapping a Distortion's Drive knob (raw ch2) wired
  visible jack 2 — the Mix jack.
- From there it rejoins the normal drop path, so the connection still goes through
  `AudioEngine::addModRouting()` and still gets an attenuverter auto-promoted onto it. Nothing about
  the routing model changes; this is purely a second way to name the destination.
- `GraphEditor::dragConnection()` arms the knob under the cursor via `setModDropTargetChannel()`,
  which rings it while the cable is in flight, and `endConnectionDrag()` clears every card's
  highlight. Without the ring the drop is a guess.
- It is deliberately **not** folded into `getPortForPoint()`: that method also decides what a
  mouse-down starts, and a knob has to keep starting a value drag there rather than a cable.

Guarded by `GraphEditorTest.DroppingACableOnAKnobCreatesAModRouting` (full LFO output → Position knob
→ routing, including the highlight arming and clearing),
`DroppingACableOnAUnitLabelledKnobCreatesAModRouting` (the Flanger's "Rate" knob, reached only
through `paramId`) and `KnobDropIsIgnoredForACableDraggedFromAnInput`; the card-level resolution by
`ModuleComponentModTargetTests`.

The first time a cable drag starts from a modulation source's output at all (before the user has
even found a knob to aim at), `GraphEditor::beginConnectionDrag()` shows a one-time status-bar hint
pointing this out — see [`layout/chrome.md`](../layout/chrome.md#the-mod-drop-hint) for the
mechanism.

## Every continuous parameter is a target

Hosted plugin parameters and Drum Kit pad knobs take cables through modulation slots claimed on demand (`synth::ModSlotHost`):
[`plugin-card-layout.md#modulating-plugin-parameters`](../control/plugin-card-layout.md#modulating-plugin-parameters).

The rule for a module's CV jacks: **every continuous (`AudioParameterFloat`/`Int`) parameter that
shapes the sound gets a CV jack and a `ModulationTarget`.** Choice and toggle parameters do not
(there is no meaningful "half a waveform"). The shared output stage's Level, Mix and Pan take a
cable on the knob, with no gutter jack ([`fx-modules.md`](fx-modules.md#output-level-shared-stage)). A user who can turn a knob
expects to be able to drop a cable on it — a knob with no jack reads as a bug, not a design choice.

New jacks are **appended** after the module's existing channels, never inserted: connections
persist by raw channel index, so a saved patch that modulates Pitch Shifter Pitch on ch2 must keep
modulating Pitch after Fine and Window arrive on ch6/ch7. The Compressor, Gate and Limiter went from
no CV inputs to a full set the same way (audio pair on ch0/ch1, jacks from ch2). Delay and Reverb
had listed their targets for a long time — on channels 2-6 of modules that declared two inputs, so
the jacks never existed and the AI schema advertised ports nothing could connect to;
`ModulationTargetBindingTests` now checks every target's channel against the declared input count.

Also covered, appended after each module's existing channels so saved patches keep theirs: the
LFO (Rate ch0, Level ch1, Glide ch2, Phase ch3, Fade In ch4; Rate CV applies in Hz mode only), the
ADSR (Attack ch9, Hold ch10, Decay ch11, Sustain ch12, Release ch13, Velocity ch14, after Threshold
ch8; a tempo-synced stage ignores its time CV), the Oscillator's Pulse Width ch16 and Glide ch17
(after Unison/Detune), every remaining Parametric EQ parameter (B1/B4 Freq+Gain, each band's Q, Output on
ch6-14; slots 5-24 add knob-only Freq, Gain and Q channels 17-76 with no gutter jack; band Type/Slope take no cable), the Filter's Key Track ch27 (after its Pitch block, ch19-26) and the Reverb's Pre-Delay ch7 (the
Delay's tempo sync and ping-pong are switches and have no jack) — see [`lfo.md`](lfo.md),
[`modules.md#adsr-envelope-module`](modules.md#adsr-envelope-module) and
[`fx-modules.md#parametric-eq-module`](fx-modules.md#parametric-eq-module). A knob that takes no cable is listed with its reason in `ModCableExemptions.h`: wiring switches (Dual I/O, Poly),
choices, the Macros' `macroCount`, the MIDI Keyboard octave, the Sequencers' per-step pattern data and the Drum Kit pads.
Everything else that can be modulated takes a knob-only cable on a channel above every existing input
(`ModTargetList`, below), so saved cables keep their channel:

| Module | Knob (channel) | Read |
|---|---|---|
| Wavetable | Unison (31) | at note start, rounded to a whole voice count; applied when the voices restart (gain glides, no click); a cable change mid-note waits for the next note |
| Oscillator | Phase (29), Rand Phase (30) | at note start, for each restarted voice |
| Sequencer, Poly Sequencer | BPM (0), Transpose (1), Gate (2), Velocity (3), Chance (4) | BPM every block; the other four at each step, on the step's own sample; the knob is never written |
| Channel Strip | Gain (5), Pan (6), Send 1-4 Level (7-10), Send 1-4 Pan (11-14) | live, every block |
| Master | Gain (4) | live, every block |
| Macros | Macro 1-16 (0-15) | live, every block; moves the knob inside its own range |

The cable moves the knob in its normalised range, never the stored value.

The dynamics and Sampler controls follow the same rule: Compressor Knee on ch9 (after the Key pair
on ch7/ch8, which keep their channels, so the Knee jack is the last visible one), Limiter Ceiling
on ch5 (after Input Gain) and Sampler End on ch8 and Fine on ch9 (after Root Note). Compressor
Knee and Limiter Ceiling follow the [normalised convention](#cv-in-normalised-units) and are read
once per block. The Sampler's two follow its own per-sample convention (End: the parameter's 0-1
span; Fine: 100 cents per unit; ch16-18: [`sampler-granular.md`](sampler-granular.md#motion-controls)). Its Reverse and Chords switches have no jack — see
[`fx-modules.md`](fx-modules.md#compressor-module),
[`fx-modules.md`](fx-modules.md#limiter-module) and
[`modules.md#sampler-module`](modules.md#sampler-module).

**FRO314** closed a gap this rule had let through silently: Oscillator's targets had no
`paramId` (falling back to fragile jack-label/knob-name string matching — harmless only because
every label happened to already match its knob's name) and its Unison/Detune knobs had **no CV
jack at all**, so a dropped cable was refused outright. It deliberately did **not** give the
ADSR's three Curve amounts (`attackCurve`/`decayCurve`/`releaseCurve`) a CV jack: they have no
generic rotary knob (edited only via the envelope graph's bend handles, FRO112), and this rule is
about every knob getting a jack, not every *parameter* — a jack for a parameter with no knob to
land on is just a bare gutter row (this ticket added, then reverted, exactly that: three visible
truncated jacks — "Attack Cu", "Decay Cur", "Release C" — with nothing for a dropped cable to
ring). A bend-handle drop anchor for these three would need its own UI work (tracked as a
follow-up, not folded into this rule).

`Tests/UI/Graph/ModuleComponent/ModuleComponentKnobCoverageTests.cpp` is the regression guard for
this rule: it iterates every module the factory can create (both voice modes, where applicable)
and asserts every declared target resolves to a bound knob AND every continuous-parameter knob has
a target pointing at it, so a NEW module (or a new knob on an old one) with the same gap fails the
build instead of shipping. Its explicit, commented exclusion list documents which module types are
legitimately out of scope (paged tab cards, port widgets, per-step pattern data, mixer gain
stages, hosted-plugin parameters) rather than absorbing them silently — the ADSR Curve amounts need
no entry there at all, since they are never declared targets in the first place.

## One list per module

An instrument whose knobs take cables with no gutter jack declares them once, as a `synth::ModTargetList`
(`Source/Modules/PortRole.h`): a `constexpr std::array<synth::ModTargetSpec, N>` of
`{paramId, read}` pairs, where entry k owns raw input channel k. Everything else comes from the list:

- the input channel count passed to `ModuleBase` (`kModTargets.size()`);
- `getModulationTargets()` (one knob-only target per entry, named with the parameter's display name);
- `getInputPortLabel()` (the same name);
- the value the module uses: `valueAt(buffer, param, sample)`, the knob moved by its cable in the
  knob's [normalised range](#cv-in-normalised-units).

`read` says when the module reads the cable, matching when it reads the knob:

| `ModRead` | Read at | Used for |
|---|---|---|
| `Live` | every block (`blockCV`) | Level, Body, Tremolo |
| `NoteOn` | the note-on's own sample | Tune, Decay, Brightness, Hardness, ... |
| `NoteOff` | the note-off's own sample | Release |

A `NoteOn` cable changes each new note and never a note already ringing, which is how note-time settings
behave in other synths. The read is on the note's sample, not the block's first one, so a ramp feeding
the cable gives a note mid-block the ramp's value there (bug kind edge-reads-a-ramp). The render writes
the output channels as it goes, so a module reads a note's cables before rendering past that note.

New entries are appended, never inserted: a saved cable keeps its channel. Pluck, Mallet and the Drum Kit use the
list; see [`pluck-mallet.md`](pluck-mallet.md#mod-cables) and [`drum-kit.md`](drum-kit.md#mod-cables). The Drum
Kit's list is its Level (live) and its group knobs (read when a pad of the group is struck); the channels after the
list are reserved for pad cables.

## CV in normalised units

Every jack added under the rule above reads its CV the same way, through two `ModuleBase` helpers:

```cpp
static float blockCV(const juce::AudioBuffer<float>& buffer, int channel);            // first sample, 0 if absent
static float modulateNormalised(const juce::RangedAudioParameter&, float base, float cv);
```

`modulateNormalised` moves `base` by `cv` **in the parameter's own normalised range** and clamps:
+1.0 sweeps the knob from wherever it sits to its maximum, -1.0 to its minimum, and a skewed range
(an LFO rate) moves in the knob's skewed units rather than linearly. This is exactly what the
[modulation ring](#modulation-rings-on-knobs) draws — `baseNorm + modSignalValue` — so a jack
modulated this way rings exactly as far as it moves, and a bipolar LFO through a full-depth
attenuverter swings the knob across its whole travel. `base` is the module's current base value:
the smoothed value for a parameter the module ramps (Compressor Threshold, Chorus Centre Delay),
`*param` for one it does not. Some knobs sweep by a law of their own: [CV laws](modulation-cv-laws.md).

The read is **once per block** (`blockCV` takes the block's first sample) for these jacks because
every one of them lands in a per-block quantity — a `juce::dsp` setter, a smoothing target, a
detector time constant — so a per-sample read would buy nothing and cost a branch per sample.
Flanger Rate and Pitch Shifter Pitch and Shift used to add their own scaling (`cv * 2.5 Hz`,
`cv * 24 semitones`, `cv * 1000 Hz`); they follow the rule now, so a saved patch that cables an LFO
to one of them sweeps further or less far than before and rings exactly as far as it sounds. The
Sampler's Pitch jack follows it too (it used to add `cv * 24 semitones`), in Sample, Granular and
Instrument modes alike. So does the VCA's Level knob (it used to multiply: Level 0 times any envelope was silence),
read per sample because it is the amplitude itself; its CV jack stays a multiplying gate, a separate input
([modules.md](modules.md#vca-amplifier-module)).

## Smart cables, poly-bus wires and the mod matrix

The surfaces that expose a routing's depth, and what each one does:

- **The timeline's amount lane.** Under an automation lane, a modulator row's band sets the same
  attenuverter `amount` (a vertical drag or Up/Down while it has no lane) or draws how it changes over the
  song as an ordinary automation lane on that `amount` ([amount lane](../timeline/modulators.md#amount-lane)).
- **Smart cables.** Every mono CV cable (an `AttenuverterChain` routing) renders a circular knob at
  the midpoint of its bezier curve. Drag up/down to sweep depth from -100% to +100%; double-click to
  delete the connection.
- **Poly-bus wires.** When N per-voice `DirectCV` connections share the same source module and
  destination visible jack, GraphEditor collapses them into a single wire with an "xN" badge. These
  wires have **no** midpoint knob, because there is no attenuverter in the path. Dragging a cable
  between two equally-wide poly jacks creates all N per-voice connections directly, so no preset JSON
  has to hand-author each voice.
- **Mod matrix panel.** Lists every active CV connection as a labelled row with a bipolar slider. The
  sliders and the smart-cable knobs are **bidirectionally synced in real time**: both are bound to the
  attenuverter's own amount parameter, so neither polls. The panel's 10 Hz timer
  (`startTimerHz(10)`) only keeps the row list, the combo contents and the selections in step with the
  graph. Source and destination labels follow the **card title**: a module the user renamed on the
  canvas reads under that name here too (`synth::moduleTitle`), and a rename refreshes the labels on the
  next tick. Its source list offers the output jacks the card draws, one entry per jack (an LFO's
  two silent pass-through channels are not sources). The panel's own geometry, striping and row widgets are in
  [`layout/chrome.md`](../layout/chrome.md#mod-matrix-panel); the toolbar toggle that shows and hides
  it is in the same doc.

## Visual signal flow

`GraphEditor` draws animated signal-flow visualisation on top of all connections:

- **Animated dots on wires.** Three evenly-spaced dots travel along every wire's bezier curve, riding
  the exact same cubic path as the drawn wire. The dot colour always matches its wire's resolved
  colour.
- **Wire colour by routing kind.** In the default *By signal type* mode each routing maps to one
  colour token: `AttenuverterChain` and mono `DirectCV` → `modWire`; `PolyBus` → `polyBusWire`; port
  role `Pitch` → `pitchWire`; role `Gate` → `gateWire`. Role wins over kind, so a poly *pitch* fan is
  pitch-coloured, not poly-bus-coloured. Plain audio edges use `audioWire` and MIDI edges `midiWire`.
  A bypassed modulation cable is drawn at 30% alpha. All of this is resolved in one place — see
  [`layout/cables.md`](../layout/cables.md#colour-resolution), which also covers the *By source
  module* mode and user colour overrides.
- **Pulsing modulation lines.** Modulation wires pulse in brightness based on the live
  `modSignalPeak` from `ModulationRouting`, giving a visual sense of signal activity.
- **Activity glow on modules.** `ModuleComponent` drives an activity glow (painted at 15 Hz) that
  brightens when the module's RMS output changes meaningfully or when it has active incoming
  modulation.
- **Data source and cache rate.** `GraphEditor::timerCallback()` fires at **30 Hz**
  (`startTimerHz(30)`). Each tick it calls `AudioEngine::getModulationRoutings()` and
  `AudioEngine::getModulationDisplayInfo()` and stores the results in `cachedModRoutings` and
  `cachedModDisplayInfo`. The paint pass reads these cached values, so animated dots and pulsing
  wires are driven by up-to-date signal state without hitting the audio engine on every paint frame.
