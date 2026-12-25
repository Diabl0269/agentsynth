# An edit made while Synthy thinks

The project stays editable while a request is out. `AIChatComponent::EditWatch` (`AIChatComponentEditWatch.h/.cpp`) keeps
the project the request saw (`capturePlanSnapshot()` in `dispatchRequest`) and compares it when the answer lands
(`landed`) and again at every Apply (`mayApply`, the one gate `applyEditPlan` goes through). The comparison is
`planedits::editsThatMatter` (`AI/PlanRevert/PlanEditCheck.h`): module settings, cables, modulation, tracks, clips, lane
points, sections, tempo and key, and of those only what the plan names or needs. Moving a card, selection, zoom, the
transport and a value a lane drives are not in it, and a change that was put back is no change.

- **While waiting.** The first edit to the sound or the tracks puts a quiet note under the thinking line: "You can keep
  working. If you change something this answer uses, I may need to recalculate." It is looked for on the wait's 500 ms
  tick, and only when `undoEditSerial()` moved. Only a request for a project edit has one: a question or a song plan does
  not read the edit back.
- **The answer can no longer be used.** The plan is previewed once more against the project as the request saw it
  (`previewProjectEdit(plan, placement, asOf)`). Fitted then and refused now means the edit is why (and so does a module
  the plan changes by id that is gone: the engine would read the unknown id as a new module): the card shows what it
  would have changed, in bars, and, above its buttons, "You deleted Filter while I was working. Recalculate without it?" with Apply off. A plan
  that did not fit then either is an ordinary refusal and keeps the automatic retry; the two never both happen.
- **The answer still fits.** The same note without the warning border, and Apply reads **Apply anyway**.
- **Changed after the answer.** Apply looks again and, for an edit the plan uses, shows the offer ("... after this
  answer. ...") instead of applying. Undoing the edit takes the offer away. What a card of the chat did to the project
  (Apply, Undo, Apply again: `EditWatch::changedByCard`) counts the same but is not put on the user: "Drums changed after
  this answer. Recalculate with the change?" When both changed something the plan uses, the user's edits are named.
- **Where a new part goes** ([plan-placement.md](plan-placement.md)). What runs is the plan as placed, so that is what is
  checked: an edited Drums counts for Replace and Merge and not for a second track beside it. Another choice of place
  judges the plan again (`EditWatch::placeChanged`) and keeps the project its request saw, so the note stays while its
  reason does. An answer that cannot be used can still be moved. A track the choice wrote to that is gone by Apply is
  asked about too, because the plan would quietly make a new one.
- **Plans that apply by themselves** wait whenever there is an offer.
- **Recalculate** (`EditWatch::recalculate`) sends the message's own words again, with the word replies, selection and
  card reply it carried, on the same turn and against the project as it is now. What it carried is looked up by id again,
  so a deleted thing is not named and a renamed one goes by its new name. The card stays, in view, with "Recalculating
  with your change..." until an answer whose plan can be applied takes its place with a cross-fade: where the card stood,
  also with later messages under it, and in that order in the history. An answer with no such plan (a question, a refusal)
  goes under the card, which gets its offer back, as it does after Cancel, a timeout and a failure. **Try again** on that
  failure recalculates the same card, at the price the card shows (`EditWatch::tryAgain`); when the edit was put back
  meanwhile it sends nothing and shows the card. A place the person picked is kept for the new answer when that still meets music; the starting place is
  read from the message's own words, whatever was asked since.
- **The price** is beside the button before it is pressed. A signed-in account pays nothing to replace an answer that
  could not be used, up to `FreeRetryCount::kFreeADay` (5) a UTC day: the request carries `refusedRetry: true`, as the
  automatic retry's does. The service does not say how many are left, so the app counts what it sent (per account, in the
  user settings) and shows **Free**, then **Uses 1**. Signed out, and for an answer that still fits, it is always **Uses
  1** and the mark is never sent. A local model shows no price. Pressing looks at the project once more, and only redraws
  the note when its reason or price is no longer what was shown.
- **Motion:** the notes fade in over 160 ms while they slide up 8 px and leave the same way; under Reduce Motion they only
  fade (`RecalculateNote`, `FadeVisibility`). **Keyboard:** the caret stays in the message field; Tab meets Recalculate
  before the card's other buttons and Enter presses it. Each note is announced to a screen reader.
- **Another project** (Open, New, a preset) takes away every offer, a failed request's notice with its Try again, and the
  ids the last message went with (`EditWatch::dropSnapshots`): they name things the open project does not have.
