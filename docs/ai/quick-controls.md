# Quick controls: knobs for a sound you already have

"Give me 4 macro knobs for this sound" puts controls the sound already has on the front of its
[macro card](../layout/macro-cards.md#a-folded-macro-with-a-face). No module, cable or value changes, so the sound
stays the same. A new sound with its own front is the [`module` request](patch-format.md#the-module-request).

## What the request sends

Every edit request on a project with modules carries `sounds` (`Source/AI/ProjectSounds.*`), so the model can name a
sound by its exact node ids:

```json
"sounds": [{"name": "Warm Keys", "nodes": [4, 5, 6], "selected": true, "header": {"icon": "none", "title": "normal", "between": "empty"}, "front": [{"node": 5, "param": "cutoff"}]}]
```

- **A sound** is each outermost macro, and each group of connected modules that is in no macro. A nested macro is listed
  only when it is selected or named. Ports, strips, note inputs, outputs and hidden modulation amounts are never listed.
- **A sound in no macro** is named by the title the user gave its source, else its type ("Oscillator sound").
- **`selected`** is set for what is selected on the canvas and for what a [pinned chip](chat-pins.md) stands for: a card,
  a control, a track or a clip. Several selected loose modules are a sound by themselves; one means all it plays with.
- **`front`** lists the controls already on the card.
- **`header`** is sent for a custom module only: [its card header](card-header.md).
- **Limits** (the server answers 400 past them): 64 sounds, 128 nodes, 96 front controls, names of 1 to 120 characters
  and unique ignoring case. A repeated name gets a number, a long one is cut, a sound with more nodes is left out, and
  with more than 64 the selected and named ones stay.

A selected or named sound is also sent [expanded](request-context.md#what-collapses). The local model gets the same list
and the rules for the key in its prompt, for a request that asks for knobs (`asksForQuickControls`).

## The answer

```json
"quickControls": {
    "sound": "Warm Keys", "members": [4, 5, 6],
    "controls": [{"node": 5, "param": "cutoff"}, {"node": 6, "param": "mix", "label": "Reverb", "asked": true}],
    "count": 4, "note": "I found no useful third one."
}
```

`members` are all the sound's nodes. `controls` holds 1 to 16; `label` renames one on the card (at most 40 characters);
`asked` marks one the user named; `count` is the number the user gave (four without one); `note` says why there are fewer.

## The gate

`Source/AI/QuickControls.*`. The app never relies on the server's checks. Any refusal refuses the whole plan, in the
preview and again on Apply, and nothing changes:

- an unknown field, a wrong type, a value past a limit, a member or a control listed twice;
- anything else in the plan that would change the project (nodes, connections, removals, timeline work, tempo, `module`),
  or a mode that is not `merge` (a [`macroHeader`](card-header.md) for the same module may come along);
- members that are not exactly the modules of the named sound as it is now, so an answer to a project edited since is
  refused;
- a control outside the sound, a parameter the module does not have or a card cannot draw, and any control of a hosted
  plug-in;
- a front `validateMacroFace` refuses.

"Which sound?" is an ordinary `answer` with up to three `suggestions`, one per sound: see [Follow-ups](chat-component.md#follow-ups).

## The card

The [edit-plan card](chat-component.md#one-answer-one-card) has one row for each knob, its name first: "**Cutoff** from Filter",
or "**Reverb** from Reverb, its Mix" when it is renamed. The summary is "Puts 4 knobs on the front of Warm Keys. The
sound stays the same.", with the note in between when there are fewer than asked. When every control is on the front
already the reply says so and has no Apply. The model is told not to write its own text, so the line above the card
is the app's (`ProjectEditResult::intro`).

## Apply

`TimelineOpsHost::applyQuickControls` (`MacroGroupController::applyQuickControls`) runs in one `recordBatch`, so grouping,
fold and front are one undo step.

- **A sound in no macro** is grouped first, one module too. Every crossing cable gets a port whatever the grouping
  preference says, because the folded card is all that is left of the sound on the canvas.
- **A macro** keeps its name, ports and cables. An open one folds.
- **A front that is there already** is never rearranged. The knobs go under it as a "Quick controls" section, and one that
  is on the front already is skipped. A later request adds to that section while it is still the last one and nobody
  has placed its controls by hand.
- **Undo on the card** is the [three-way revert](timeline-ops.md#undo-and-apply-again-on-the-card): a knob turned since keeps its value.
- **Motion.** The sound flies into its card with the [macro fold](../layout/macro-fold-motion.md). On a card already folded
  the new row grows in: [A face that gets a row](../layout/macro-fold-motion.md#a-face-that-gets-a-row).
- **Focus** stays in the chat.

The plugin and a patch-only apply have no macro cards to change (`canBuildCustomModules()`) and refuse the plan.

## Tests

`Tests/AI/QuickControlsTests.cpp` (every refusal, the fronts, the texts), `Tests/AI/ProjectSoundsTests.cpp` (the list and
its limits), `Tests/AI/AIIntegrationService/AIIntegrationServiceQuickControlsTests.cpp` (the service, then the real host:
one undo step, redo, save and reopen, the same audio),
`Tests/UI/Assistant/AIChatComponent/AIChatComponentQuickControlsTests.cpp` (the card, the chips),
`AIChatComponentPinTests.cpp` beside it (a pin names the sound) and
`Tests/Macros/MacroCardFaceGrowthTests.cpp` (the row's motion). Proof: `Tools/ui-verify/scenarios/ai-quick-controls.yaml` and
`ai-quick-controls-existing-front.yaml`.
