# The mod dot menu

The panel a knob's [mod dot](modulation.md#the-mod-dot-drag-an-amount-from-the-landing-dot) opens, where its modulation sources are added, set and removed.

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
