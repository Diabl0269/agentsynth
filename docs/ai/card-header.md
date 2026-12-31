# The card header of a custom module, from the chat

"Give Wobble Bass a large title and show its live wave between the ports" sets the
[header](../macros/custom-module-design.md#the-header) of a custom module's card, the same three settings the Header
panel has. No module, cable or value changes, so the sound stays the same.

## What the request sends

An edit request carries `macroHeader: true`: a server offers the key only to an app that says so, because an older app
could not apply it. Every custom module in [`sounds`](quick-controls.md#what-the-request-sends) says what its header is
now, all three words:

```json
{"name": "Wobble Bass", "nodes": [4, 5, 6], "header": {"icon": "none", "title": "normal", "between": "empty"}}
```

The local model gets the same list, and the rules and schema for the key for a request that asks about a header
(`asksForMacroHeader`).

## The answer

```json
"macroHeader": {"sound": "Wobble Bass", "title": "large", "between": "wave"}
```

`sound` is the module's name; `icon`, `title` and `between` take the panel's words. A setting that is left out, or a
word the app does not know, keeps what the card has. The same plan may carry [`quickControls`](quick-controls.md) for
the same module.

## The gate

`Source/AI/MacroHeaderEdit.*`. Any refusal refuses the whole plan, in the preview and again on Apply:

- the plan also changes modules, cables, values or the timeline, or its mode is not `merge`;
- `sound` is not a custom module of the project (and no `quickControls` in the plan makes it one);
- `between` is `knobs` and the card has no knob of the module's own, or `wave` and the module has no audio output.
  The reply gives the Header panel's own words for it ("My knobs: add a knob of your own first", "Live wave: needs an
  audio output").

## The card and Apply

The [edit-plan card](chat-component.md#one-answer-one-card) has one row for each setting that changes. A header that is
there already is a reply in words with no Apply.

`TimelineOpsHost::applyMacroHeader` writes the face (`MacroGroupController::setMacroFace`) and runs in one `recordBatch`, so it is one
undo step. A folded card glides as after a pick in the panel; an open module keeps its fold state and shows the header
when it is folded. A card with no front yet takes the suggested front with the header, as the panel does.
