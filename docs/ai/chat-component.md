# Chat Component

`AIChatComponent` (`Source/UI/Assistant/AIChatComponent/`) is the chat UI for AI-assisted patching.
It wires user prompts to `AIIntegrationService` and displays the conversation, where an answer that
changes the project carries one edit-plan card.

The class is split by concern across that directory:

| Unit | Concern |
|------|---------|
| `AIChatComponent.cpp` | Construction and destruction, the cancel/timeout watchdog, painting |
| `AIChatComponentMessageList.cpp` | Message bubbles, the `resized()` layout loop |
| `SelectableChatText.h` | The selectable, copyable text of a bubble |
| `AIChatComponentEditPlanCard.h/.cpp` | The edit-plan card and what its Apply does |
| `AIChatComponentInputRow.cpp` | The request field's wrap and the input row's height following its text |
| `AIChatComponentSending.cpp` | Routing a request, reading its answer, previewing the plan once |
| `AIChatComponentProvider.cpp` | Model and provider selection |
| `AIChatComponentHistory.cpp` | Local and cloud conversation history, the upsell and downgrade strips |
| `AIChatTitleBar.h/.cpp`, `AIChatComponentTitleBar.cpp` | The title bar (mark, name, usage widget, New chat, History, Knowledge, Export chat) and the panel's wiring of it |
| `AIChatNotice.h/.cpp`, `AIChatComponentNotices.cpp`, `ChatCrossFade.h`, `GlyphTextButton.h` | The [notices](#notices): their panel, wording, actions, the signed-out gate and the cross-fade into a reply |
| `UsageWidget.h/.cpp`, `UsageCard.h/.cpp`, `AIChatComponentUsage.cpp` | The usage widget in the title bar (sign-in pill, pie, full red pie at the limit), its details card and the panel's wiring of both |
| `AIChatComponentCardReply.h/.cpp`, `CardReplyContext.h`, `CardReplyViews.h/.cpp`, `ReplyQuoteStrip.h/.cpp` | [Reply on a card](#reply-on-a-card): the quote strip, the anchor, the context block, the corner button and the "On top of" link |
| `AIChatComponentWordReply.h/.cpp`, `WordReplyContext.h`, `WordReplyBox.h/.cpp`, `WordReplyViews.h/.cpp` | [Reply on words](#reply-on-words): the box, chips, marks, sent quotes and the block of quotes |
| `ChatChipRow.h/.cpp`, `ChatChipFlow.h/.cpp`, `ChatChipGroups.h/.cpp`, `ChatChipList.h/.cpp`, `ChipRemoveKeys.h` | The chips above the request field (word replies and the selection), how they wrap, and the Backspace/Delete key they all share |
| `AskSynthyMenu.h/.cpp`, `AskSynthyControl.h` | The shared "Ask Synthy about this" menu item and the lookups that name a focused control |
| `AIChatComponentSelection.h/.cpp`, `AIChatComponentSelectionGroups.cpp`, `ChatPins.h/.cpp`, `SelectionContext.h`, `SelectionSentLine.h/.cpp`, `Source/MainComponent/MainComponentAISelection.h/.cpp` | [Selection as context](#selection-as-context): reading the project's selection, its chips, the pins, the block and the sent line |
| `AIChatComponentSelection.cpp`, `AddContextButton.h/.cpp` | [Context from anywhere](#context-from-anywhere): the + menu's seven items, its submenus and what each pick adds |
| `ChatFieldDrop.h/.cpp`, `AiCardDragSource.h/.cpp`, `Source/UI/Layout/DragChipImage.h` | Drops on the request field (audio files, browser sounds, an earlier AI card) and the accent outline; the panel is the drop target and forwards to a `ChatFieldDrop` (its header stays out of `AIChatComponent.h`: header-reach guard), wired with the @ list in `AIChatComponentSelection.cpp` |
| `ChatAtNames.h/.cpp` | The @ list above the request field |
| `AIChatComponentExport.cpp` | Export chat: the per-turn record and the JSON file it writes |

## The request field

The request field (`inputField`) is a multi-line editor with word wrap. Enter sends (`onReturnKey`); Shift+Enter inserts
a new line (`InputKeys`, the key listener on the field, since the editor's own Return handling only knows plain Enter).
The tooltip says so. Up and Down step to the next control while the text is one line, and move the caret between lines
once it spans more.

The input row follows the text, from 1 to 5 lines (`kInputRowMaxLines`). One line is the resting 40 px; each further
line adds one line of the field's font (`inputRowHeightForText()`, from `TextEditor::getTextHeight()`), and the text keeps
the same padding above and below at every count (`applyInputIndents()`). Past five lines the row stops growing and the
field scrolls vertically with the caret in view. `resized()` lays the row out at `inputRowHeight_`, so the message list
above gives up exactly the height the row takes; Send, Cancel and the thinking dot keep their size and sit at the bottom of
the row. The field's accent outline is the editor's own, drawn on its bounds, so it follows the grown box on all four sides.

The height eases on the panel's `AnimationDriver` (`inputGrowAnim_`, 140 ms ease-out; 80 ms linear under Reduce Motion;
at once under Animations Off or when the panel is not on screen): each frame sets `inputRowHeight_` and re-runs
`resized()`. A send clears the field and the row eases back to one line. A change of width that changes the line count
lands without an ease. Any surface that hosts `AIChatComponent` gets all of this; nothing is forked.

Tests: `Tests/UI/Assistant/AIChatComponent/AIChatComponentInputRowTests.cpp`.

## One answer, one card

There is one input and no mode selector. `sendButtonClicked()` routes by what the message asks for:

- With a timeline wired in (`AIIntegrationService::hasTimelineContext()`), an edit request goes
  through `sendProjectMessage()`: hosted `project.generate`, or the local model with the combined
  schema (`getPatchSchemaWithTimelineOps()`). An edit request is what `shouldUseStructuredOutput()`
  classifies as one (a module name, or an edit or arrangement word such as add, track, automate,
  modulate, notes) and, on a hosted provider, every message, since the hosted service has no
  free-text chat.
- **A question** (`chatquestion::isQuestion`, `ChatQuestion.h`: it opens like a question or "tell me about", "explain",
  and no clause asks for a change, so "can you add reverb?" and "why is it muddy? fix it" are requests) never goes to a
  song route, whatever song or style it names. The hosted service answers it through the same `project.generate`; a
  local model gets it through `sendQuestion()`: the patch, the arrangement and the song key, and no schema, so the
  answer is words. While a song plan waits to be built, a question neither changes nor replaces the plan; the plan's
  facts and sections go to the model in a "[Song plan waiting to be built: ...]" block.
- Any other local message that asks for no edit goes through `sendMessage(text, cb, false)` and gets text back.
- With no timeline (tests, a host without one) the request is the patch request it always was:
  `sendMessage(text, cb, useStructuredOutput)`.

While a project is opening (`ProjectLoadPipeline::onBusyChanged`, wired in `MainComponent` to
`AIChatComponent::setProjectLoading`) Send is disabled with the tooltip "Available once the project has finished
loading", and Enter in the input does not send either (the typed text stays). It comes back, with its normal tooltip,
once the project has fully loaded; a finished load never re-enables Send behind a request still in flight.

Every route shares the waiting state: the spinner, Cancel, the "AI is thinking..." line and the
timeout watchdog start before the request goes out. A hosted plan takes 20 to 30 seconds (27 s
measured on gpt-oss-20b), well inside the 4-minute default.

The answer is read once (`handleResponse()` -> `extractEditPlan()`): a fenced ```json block, or the
whole response when the request was structured. A JSON object is a plan only when it carries a patch
key (`nodes`, `connections`, `remove`, `modulations`, `removeModulations`) or `timelineOps`; anything
else, including JSON that is not a plan, is shown as text. `presentPlan()` (`AIChatComponentAnswer.cpp`) then takes the
optional `answer` string out: beside a real plan it is the text above the card. A plan whose preview changes nothing
(`ProjectEditResult::changesNothing`, the saved patch before and after alike, no timeline op, no custom module) is a
plain text turn for the chat, its history, its export and the retry: no card, the `answer` as its words, or "There is
nothing to change in the project for this." with what the plan had left out. An empty `replace` empties the project, so
it keeps its card. A reopened chat judges the envelope alone, since an applied plan also previews as no change. A plan is kept as `MessageData::planJson`
and previewed ONCE by `attachPlanPreview()` through `previewProjectEdit()`, which caches the card's
lines (`ProjectEditResult::previewLines`: the patch phase, then the timeline ops) and the per-change
details. History restore reads saved turns the same way, so an old patch-only answer comes back as
the same card (the engine treats it as a plan with no ops).

`EditPlanCard` (`AIChatComponentEditPlanCard.h/.cpp`), from the top:

- the title **Edit plan** (`accent2`; `warning` when refused), followed by " - took 21.1s" (`EditPlanCard::headerText`,
  from `MessageData::responseMs`) when the answer's time is known; the card's group name stays "Edit plan" and its
  description says "Took 21.1s";
- the changes as rows (below); a card without rows shows the preview sentences, measured with
  `computeWrappedTextHeight()` so they never clip;
- the preview, header and repair notes are `SelectableChatText` (see "Selecting and copying message text"), so any
  part of the card's text can be drag-selected and copied; they are not Tab stops;
- on a card with no rows the repair notes name every adjusted item when there are up to three
  (`EditPlanCard::buildNotesLine`); above three, the first two and a count, and **Show details** lists them all;
- one action row, by the rule every AI card follows (below): **Show details** as a text link at the far left, **Save as
  preset** outlined, **Apply** filled with the accent in the right corner. Apply calls
  `applyEditPlan()` -> `applyProjectEdit()` once: the whole plan as one undo step. A failure is
  reported as an assistant bubble, never swallowed, Apply stays enabled, and there is no retry loop
  (the plan was checked against the live project when it arrived). A refused plan's bubble reads "I couldn't make changes
  that fit this project." and its card "This plan was not applied: <reason>. Nothing changed.", with Apply and Save as
  preset off. The reason is one of a fixed set of plain sentences (`planrejection::plainReason`,
  `AI/PlanRejectionReasons.h`): it is chosen by the engine's message and never quotes it, so no module number, field name
  or file position reaches the chat, and an unknown message reads "the changes did not fit this project". Every other
  line that reports a failed Apply, Undo or song (`planrejection::couldNot`) goes the same way. The engine's own words
  stay in `PlanEdits::rejection`: for the retry, the exported chat (the turn's `error`) and a project saved for review;
- **A refused hosted plan is retried once** (`AIChatComponent::PlanRetry`): the refused answer stays in the chat, and the same
  request goes out again at once on the same turn (no new request bubble, no second count in the usage statistics, the same
  card, word and selection context), with the engine's own reason added after the text for the model. While it waits the
  chat shows its usual spinner and Cancel and the status line reads "Trying again with the reason...". A second refusal ends
  the turn as before. A plan refused because of the user's own edit is not retried: its card offers Recalculate instead
  ([edit-while-thinking.md](edit-while-thinking.md)). The retry's `project.generate` body carries `refusedRetry: true` so the server does not count it as a use (free up to its daily allowance); the first request never does. Never retried: a local model, a song, an answer with no plan, a replayed chat, a failed request. The
  model's history holds both attempts; the saved chat and the export show one request and both answers;
- **Save as preset** (left of Apply in the same row, on every plan that has an Apply; enabled only when the patch part validates as a patch of its own, otherwise disabled, the reason told by the button's tooltip alone and never as text on the card): asks for a name, writes
  the patch as a preset file and never applies it. See [plan-preset.md](plan-preset.md);
- **Rows** (`PlanGroupsView`, `PlanRowView`; built by `AIIntegrationServiceProjectEditRows.cpp`): one per change of
  the patch, custom module and timeline, in **Added**, **Removed** and **Updated** blocks (empty ones left out), each
  counting its rows in a `+`/`-`/`~` mark. A row has its kind icon (played on Apply into a check), part, setting and
  "before -> after", places in bars; a part with a twin is numbered as its card is ("Filter 1"). A removed module's
  cables fold into its row, a replacing patch has "Current patch, N modules" under Removed, past 24 changes it is one
  row per kind. The old sentences stay on the preview label's description and in the chat export;
- **The fold**: past 6 rows each block shows its first two (removals all) and "Show all N changes" / "Show less" (id
  `planFold`, one arrow-key step before Show details). A screen reader hears a block as a group, "Added, 3", then its rows;
- **Notes**: the reason is the muted second line of the row it affects; a module the app switched on is an "Off -> On"
  row. A dropped automation curve is the one **Not done** line under the blocks. **Show details** names every note,
  each starting with a capital. A card with no rows keeps the notes under its sentences;
- **After Apply**: the card says **Applied** (a quiet status left of the button, or at the left of the rating row when a
  narrow chat leaves it too little room there) and the button is **Undo**
  (outlined, id `planUndo`, tooltip "Take this change back. It is one step: Cmd+Z brings it back"). Undo is ONE new
  step on the shared undo stack, worked out as a three-way revert of the plan's change against the project as it is
  now (`AI/PlanRevert`, `AIChatComponentCardUndo.cpp`), so later hand edits survive and Cmd+Z / Shift+Cmd+Z round-trip.
  When a setting the plan changed was moved by hand since, Undo first opens the question (`planConflict`): "Undo this
  change? You moved <Part> <setting> after this change. Undo the rest and keep yours, or put everything back?" with
  Cancel, "Undo, keep mine" and "Undo all" (the part and setting named as the row names them). The keys move to
  Cancel when it opens, Tab goes Cancel, keep mine, Undo all, and Escape is Cancel (the keys go back to Undo). Through
  every swap of Undo and Apply again, by click, Return or Cmd+Z, the keys stay on the card's button. After Undo the status reads **Undone** and the button is **Apply again**
  (id `planApplyAgain`), which puts the plan's values back over a hand edit of the same setting, with no request. The
  card follows Cmd+Z and Shift+Cmd+Z (an undo-settled hook on the app's undo manager). The snapshots live on the
  message for the session and go when a project is opened; a card without them (a chat from History, or after a
  project load) offers Apply again alone, which adds the plan on top with the new tracks renamed when their names are
  taken (`PlanTrackRename`). A host with no way to take the plan back keeps the old disabled **Applied**. The state is
  `MessageData::planApplied`, next to `planJson`, so `updateChatDisplay()` rebuilding the bubbles
  keeps it. It is saved in the history: `reconstructMessageContent()` writes
  `kPlanAppliedMarker` (an HTML comment line) after the plan's fenced block and
  `replayMessagesFrom()` strips it, so a restored chat does not offer Apply again for a plan that
  was applied. (The service's in-memory history that seeds a new chat at construction has no marker,
  as it never leaves the session);
- the thumbs rating, with the comment row once a rating is picked (recorded with the plan's JSON in
  `PatchFeedbackStore`, as the patch card's was);
- the details panel when open: the per-change list (`computeDiff` grouped for a merge,
  `summarizePatch` for a replace), filled when it first opens and capped at 20,000 characters. It is as tall as its
  lines need (56 px at least, 240 px at most, then it scrolls) so a three-line plan is not a 240 px box. Its look is one
  shared helper, `detailspanel::style` (`DetailsPanelStyle.h`), which the built song card's details panel matches (the song card draws rows, see "Details rows" below, not a text editor): 12 px text in
  `textPrimary`, `bg0` at 60% as the inset fill, a hairline `border`, 10 px by 8 px padding and 1.25 line spacing, all
  from theme tokens and re-applied on a theme switch. The
  plan's JSON is not shown (a full song's is megabytes and froze the UI thread when laid out); it is
  only kept in `MessageData::planJson` for Apply and the feedback record.

A plan whose new part meets music that is there shows the **Place** row (New track, Replace, Merge), and a setting lets
plans with nothing in the way apply by themselves: [plan-placement.md](plan-placement.md).

The card has no entrance animation, like the patch and timeline cards it replaces:
`updateChatDisplay()` rebuilds every bubble on each redraw, so a tween would replay on every
rating or apply.

Tests: `Tests/UI/Assistant/AIChatComponent/AIChatComponentEditPlanTests.cpp`.

## Song cards

A whole-song request on a hosted provider shows a plan card and then a live build card instead of one edit-plan card;
the flow, the routing rule (`shouldPlanSong`) and the 404 fallback are in [song steps](song-steps.md). The state of both
cards is `MessageData::song` (a `SongSession`), because the bubbles are rebuilt on every redraw. While a build runs the
chat is waiting (Cancel, Escape) but shows the build card instead of the thinking line and the one-answer
timeout does not apply; the message field stays open when the build can be [changed](song-change.md) and is
read-only when it cannot; `songBuildIndex` names the message. Both cards are laid out by `SongCardBase::layoutFor`, the one
geometry the bubble measures and places from.

## The song card

A finished song is one card (`BuildStepsCard`, the bubble holds the card alone: no role band and no `Built "<name>".` line, and replies run the full list width). Top to bottom: a round Play button (`SongPlayButton`, id `songPlay`; a click or Space plays the song from the start), the name once with a green `ok` LED before it, `Genre · m:ss` (the genre is left out when the plan has none), a pills row (`SongCardSummary`: BPM, key, track count), a strip of the sections sized by bars and filled by energy, a dot per track, the folded Steps row ("N of N done") and the thumbs. Height comes from `SongCardBase::layoutFor`, as for the other cards.

**Section blocks and track dots.** The strip is `SongSectionStrip`, the same component the plan card draws tall with
names (`Look::Blocks`, ids `songSection:<name>`); here it is a thin bar (`Look::Bar`, ids `songSummarySection<i>`).
Each block's tooltip is `songsteps::sectionTipText`: name and length, how full it is planned, what plays. The dots are
`SongTrackDots` (ids `songSummaryDot<i>`): each tooltip is the track's name, plus the instrument when both fit in 40
characters; the lead (role `lead`, or the plan's `melodyTrack`) always names its kind (instrument, else sound, trimmed with an ellipsis to fit 40 characters). A dot's colour is the timeline's: the track is found by name (names are unique in a song) and resolved with
`resolveTrackColour` by its row in the timeline document, read at paint time. A dot whose track is no longer in the
project (deleted or renamed) is muted grey. The strip (on both cards) and the dot row are one Tab stop each; Left and Right move the
focus ring and stop at the ends, and the screen reader gets the ringed item's tip as the row's description and as an
announcement. The summary itself passes clicks through; only the blocks and
dots take the mouse. `SongCardTipsTests` holds every block and dot on both cards to having a tooltip. When the keyboard is on either row, the ringed mark's tooltip shows beside the row (`synth::ui::KeyboardTip`): it
follows Left and Right, goes with Escape or the focus, never shows for a mouse click, and obeys Show info tooltips.

**Section details.** A click on a section block, or Return on the ringed one, opens that section's details under the
strip on either card; another block switches them, the same block or Escape closes them, Left and Right take them
along, and Space is left to the transport. The lines, in order, are Bars, Feel (`EnergyWords`, no number), Key (the
section's own, else the song's), Chords, Plays and What; a line without data is left out. In a plan where no section has
chords, key, note or tracks (an old saved chat) a click only moves the ring and the tip stays. `SongSectionStrip` owns which section is open,
`SongSectionDetails` (one component for both cards, ids `songPlanSectionDetails` and `songSummaryDetails`) draws
it, and `SongSession::openSection` keeps it through a chat redraw; Build song closes it. The open block is outlined and
has no tooltip; the outline and the hover wash ease (`FadeAmount`). The area grows down from the strip and folds back in 160 ms, the card's height following; a switch
cross-fades the lines while the height glides. Under Reduce Motion only the fade moves. A new Length or Detail that
removes the open section closes it. Tests: `SongSectionDetailsTests.cpp`.

**Details rows.** The built card's Details fold shows `SongDetailsRows` (id `songDetailsRows`), not a text box: on the same inset as the edit-plan card's panel, a `You asked` row (muted label, the request cut at 400 characters), a melody row when the plan says the server built around a given melody, one row per built track, then the sections and automation as muted lines. The melody row has the Note glyph on the theme accent and reads `Your melody "<name>" plays on <track>`, the track in its colour behind a dot, with a `Show clip` pill (id `songCardShowMelodyClip`, title "Show your melody clip") under it. A part row is a dot in the track's colour, the track's name in that colour and the modules and note count muted; the melody track's row also carries the Note glyph. Colours are read from the timeline at paint time through the card's `trackColour` lookup (palette order when the card has no project), a track that is gone is muted grey, and the name is pushed toward black or white until it reads on the panel (`readableOn`, 4.5:1) so a pale track colour holds on Daylight. The rows are one Tab stop with the focus ring; Cmd+C (or a right click, "Copy details") copies `SongDetails::plainText`, which is also the accessible description. The edit-plan card keeps its text panel: its lines are free-form changes, not per-track parts.

**Show clip and the missing clip.** The chat stores the melody clip's id in `SongSession::sentMelodyClip` when the plan request is sent (`GivenMelody::clipId`). Whether the clip is still there is asked at each opening of Details and each press (`AIChatComponent::songMelodyClip`, against the open `TimelineDoc`); a session restored from a saved chat also needs the clip to carry the melody's name, because the id may belong to another project. A melody whose clip is gone reads `Your melody "<name>" is not in this project` and has no Show clip. Show clip calls `AIChatComponent::onShowMelodyClip(ClipId)`; `MainComponent` brings the Timeline up if it is hidden and calls `TimelinePanelComponent::revealClip`, which is the clip keyboard's own reveal (`TimelineClipLaneArea::setKeyboardClip`: select the clip, scroll it into view in time and its track row into view). Tests: `SongDetailsRows` in `SongDetailsRowsTests.cpp`.

## Studio glow

`StudioGlow.h` is the light the pane adds, and only light: a 2 px accent to accent-2 line under the title bar, the song and result cards (border mixed 45% toward the accent, a soft band at the edge and an inner top highlight), the song-name glow, the LED and the Play button's halo. `strength(theme)` is the Depth factor (Flat 0, Soft 1, Rich 1.6) times a per-theme gain (Neon loudest, Warm and Daylight softer) and is 0 under reduced motion, so every painter draws the plain card then. At Rich the cards also draw a band 22 px deep instead of 18 and a border mixed 65% toward the accent, so Rich reads louder than Soft; the band's peak alpha and the 1 px border width stay Soft's, so the glow never washes over the card (`StudioGlowCard.RichGlowsAboveSoftButNotLoudInEveryTheme` holds Rich between 1.4 and 2.2 times Soft). `GlowPulse` is the 1.6 s breathing loop the running step (its row and its block) uses; it does not start at strength 0. While Synthy thinks, `ThinkingDots` shows three LED dots in accent that pulse 200 ms apart on a 1.2 s cycle; under reduced motion they hold lit. A pending state never shows as static text: the plan card's "Updating the plan" line keeps its pulsing dot.

## The new-chat greeting

`ChatEmptyState` fills the message area while the chat has no message and no request waits (`AIChatComponent::updateEmptyState`, fading with `FadeVisibility`): the Synthy mark at 128 px in an accent halo (shrunk when the panel is short), "Hey, I'm Synthy", one line of what to ask and three starters with step icons. The greeting fades in as it rises 8 px (`ChatEmptyState::playEntrance`, 240 ms; none under reduced motion or Off). While the box holds one line, Down from it goes to the first starter, on through the three and then to Send; Up goes back the same way. A starter puts its text in the chat box through `prefillInput` and sends nothing; Tab reaches the starters and Return presses one; Space stays play/stop.

## Busy states

Nothing in the pane waits as static text. The one busy indicator is `SpinnerDot` (`SpinnerDot.h`, a small accent dot
that pulses; held steady under Animations Off): it sits beside the thinking line and in the input row while a request
waits, on the plan card's status line while the plan updates, on the plan card's sounds line while the pack list is
checked, a pack installs or a download has no percent yet, and in the usage pill while a sign-in runs. Each dot fades
in and out with its line (`FadeVisibility`) and pulses from the first frame of the fade-in to the end of the fade-out. A
new pending state in the pane gets a dot and a case in the `AIPaneBusySweep` suite in `AIChatComponentWaitingTests.cpp`. The same file holds the tooltip sweep:
every tooltip under the pane starts with a capital and has no em dash or double space.

## Notices

A failed song build says so in its own build card, not in a notice ([Build again](song-steps.md#build-again)). Every other request that cannot go through leaves one notice where the reply would be (`AIChatNotice.h/.cpp`; what picks it and
what its buttons do is `AIChatComponentNotices.cpp`). The words are plain, with no blame and no em dash.

| Notice | When | Buttons |
|---|---|---|
| Sign in to create | a song request typed while signed out; on a plan card, its Build button reads this with "Uses N" beside it | Sign in |
| Sign in to continue | a question typed while signed out (held, not sent; no price and nothing about creating), or the hosted service answers `Auth` or `TrialExhausted` (the small line then says the free trial is used up); takes the keyboard | Sign in |
| This month's 30 uses | `Quota` on a Free account (theme `error`) | Upgrade to Pro; Send again, off until the account has uses again |
| All 500 Pro uses | `Quota` on a Pro account (theme `error`) | Leave feedback (Settings, Feedback tab); Email us. "Extra usage, Coming soon" is text only |
| That request did not go through | every other failure: a standard line for a hosted `Network`, `Server`, `RateLimit` or capacity, and the provider's own words (without "Error:") for the rest and for a local provider (theme `warning`) | Try again, which takes the keyboard |
| No answer, try again | any provider: the [request timeout](#request-timeout) ran out, the provider reported `Timeout` or dropped the request itself (replaced mid request), or the reply was empty (theme `warning`) | Try again, which takes the keyboard |

- Songs, builds and questions are not sent while signed out. A sign-in sends only what was asked for while signed out (a card whose Build was
  pressed, or the kept request), once, after the line "Signed in. Picking up where you left off."
- A sign-in or sign-out removes the limit and failure notices and a plan card's error line; the two sign-in notices wait
  for the sign-in.
- Try again keeps its notice up, button off, until the answer replaces it; a reply cross-fades from it
  (`ChatCrossFade.h`, through `FadeVisibility`).
- Notices are session-only: never saved to History, exported or replayed, and a new chat drops what was waiting.
- `noticeFor` names every `AIErrorKind` with no default, so a new kind does not compile until it has a next step. A new kind is
  also added to `AIChatNoAnswerTest.EveryErrorKindLeavesANextStepButton`.
- A resend (Try again, or the send after sign-in) adds no second user bubble, sends one request, and keeps the reply target,
  quoted words and selection.
- Cancel puts the typed words, with their reply and word chips, back into the request field if it is still empty.

## Follow-ups

A "Suggested follow-ups" header and a row of suggestion chips sit under the latest reply, 16 px below it, outside any
card (`FollowUpRow.h/.cpp`; when it shows and what a press does is `AIChatComponentFollowUps.cpp`).

- **Layout.** The header line is 24 px: the label (11 px, muted) at the left and the hide x (24 px box) pinned at the
  right end, so the x has one fixed place whatever the chips do. The chips flow below it, 2 px under the header, 4 px
  apart, wrapping when the list is narrow. Once hidden, the header goes with the chips and one line remains.

- **Look.** A chip is filled with the theme's `surfaceHi` with a 1 px border of at least 3:1 against the chat's
  background in every theme (the theme's `border` moved toward black or white), 12 px
  text with 12 px each side; a pressed chip is the accent. The outlined card buttons are unchanged.
- **Which replies have one.** A reply whose JSON carries a `suggestions` string list (`AIChatComponent::takeFollowUps`
  keeps at most three, drops empty, repeated and over-40-character ones and any `shouldPlanSong` would read as a new
  song, and removes the key before the plan is previewed or saved), and a built song, which falls back to
  `SongFollowUps.h`. Any other reply has no row: none is made up. Session-only, never saved or replayed.
- **A sound's name is not a song word.** `AIChatComponent::wantsNewSong` is the one test for a typed message, a pressed
  chip and a suggestion. A question is never a new song; in "4 knobs for Bass song" only the words before "knobs for" are
  read; and the project's sound names are taken out first (a one-word name only on a chip, which the app knows is about a
  sound). So the chips of a "Which sound?" answer ([quick controls](quick-controls.md)) reach the edit path.
- **A press** sends the chip's text as the user's message and costs what any message costs. The chip stays lit while
  the row fades out (120 ms); the new reply brings its own.
- **Hiding.** The x (or Escape with the keyboard on the row) swaps the chips for "Suggestions hidden for this chat."
  and **Never show them**. The chat stays hidden (its id is kept in the settings key `aiFollowUpsHiddenChats`); a new
  chat shows rows again. Never show them turns off Preferences, AI, "Show follow-up suggestions"
  (`showFollowUpSuggestions`, on by default), which the open chat follows.
- **Keys.** Left and Right move across the chips and the x, Return presses, Up and Down step on through the panel.
  Escape elsewhere keeps cancelling a request, and no key on the row stops a build (there is no row while one runs).
- The row is one component the message list keeps across redraws, after every bubble, so it can fade; it fades in and
  out with `FadeVisibility` and the list closes up as it leaves.

## Reply on a card

Any result card (an edit plan with changes, a waiting or built song) can be asked on top of. While the card is hovered
or holds the keys, a small Reply button (the reply arrow glyph) shows in its top-right corner (`CardReplyCorner`): it is
always laid out and a Tab stop, clear and click-through at rest, fading in over 160 ms. It comes after the card's own
controls in the Tab order (the feedback thumbs, then Reply; Up and Down in the panel step onto it too), and shows when it holds the keys; the card keeps 28 px free
right of its title, so the button never covers it.

- **The quote.** Pressing Reply puts one chip "Replying to <card title>" with an x inside its right end (`ReplyQuoteStrip`, the follow-up chip's
  style via `synth::theme::applyChipStyle`) directly above the request field and the keys in the field. The input row
  layout reserves the strip's slot, which follows the fade (160 ms in and out; the chip also slides 8 px, never under
  Reduce Motion). The quoted card keeps an accent edge drawn by its bubble (not `studioglow::strength()`, so it shows in
  Flat depth and under Reduce Motion). The x, or Escape, drops the quote: the Escape is consumed, so it neither cancels a
  request in flight nor leaves the panel. Reply on another card replaces the quote; a new or restored chat drops it.
- **A card's title** is what it already calls itself: the song's name, or "Edit plan" with " . N changes" (the card's
  rows) when it has rows.
- **What is sent.** `sendRequest` routes on the user's own words only (`shouldUseStructuredOutput`, `shouldPlanSong`,
  the sign-in gate, the song plan index). Only the text that goes to the model, in `dispatchRequest` and
  `startSongPlan`, gets the fixed block from `CardReplyContext.h`:
  `[Reply to earlier card: <title>]`, a line of what the card changed (its rows) or is (a song), "Build on that change,
  not on the newest card.", `[End reply context]`, then the user's text. It is one request, no new field and no server
  route. A reply on a song plan that is still waiting changes THAT plan (its index replaces the newest pick).
- **The anchor is a message id** (`MessageData::id`, assigned when a message is created), never an index: a notice
  erased between two messages shifts every index. `lastRequestText_` and `ChatNotice::resendReplyId` keep the id
  with the text, so Try again rebuilds the same context. The song plan reply looks its previous plan up by identity.
- **In the chat.** The user's bubble shows a dim first line "reply glyph + card title" above the typed words
  (`MessageData::replyTitle`); the answer, whatever it is, shows "On top of: <title>" with the title as a link
  (Tab stop, "Show the card this builds on"): hovering it lights the quoted card, pressing it scrolls the chat so the
  card's head is 12 px under the top of the view (`CardReply::showCard`). The chat glides there (240 ms; a scroll of
  the user's own wins, and Reduce Motion or Off jumps) and the card stays lit for 2 s after it lands, pointer or
  not. The accent edge fades in and out.
- **History.** The Pro server stores what it was sent, so the replay (`replayMessagesFrom`) reads the block with
  `cardreply::parse` and turns it back into the quote line and the user's own words; a local save writes the block's
  header (title only) for the same reason. An answer replayed has no anchor, so it shows no "On top of" link.

## Reply on words

Any words in any message (Synthy's answers and the user's own) can be replied to. Dragging over words in a message text
(`SelectableChatText`), a double click, Return with words selected, or the text's right-click item "Reply to these words"
calls the bubble's `onReplyToWords`, which opens a small box beside the words through `launchPopover` (`WordReplyBox`,
pointing at `getTextBounds(range)` in screen coordinates, anchored on the chat). The box shows the quoted words on one
line in double quotes, a one-line field ("Reply to this...") and two icon buttons. Return, or Send now, sends that reply
alone at once (one message, one request; the chips stay and no card quote goes with it). Add to message turns it into a
chip. Escape closes only the box (the popover path; `AIChatComponent::keyPressed` and the field's Escape also close an
open box first, so the card quote and a request in flight are untouched). Cmd+C with nothing selected in the field
copies the quoted words.

- **Chips.** Each added reply is a chip above the request field, flowing after the card quote strip with the selection
  chips (`WordReplies::placeRow`, `ChatChipFlow`): each chip is as wide as its own words, never wider than the panel, and
  they wrap over at most two rows. When they do not fit, the longest give way, down to `ChatChipRow::kMinLabelWidth` (72
  px) of words; past that the last ones are counted by one "+n". A point chip (`ChatChipRow::Entry::always`) is never
  counted there, since its number is drawn on the project: the line grows by as many rows as the points need (nine take
  five rows in a 300 px panel) and another chip gives way first. A chip that has to be cut shows its content, not its
  type prefix: `ChatChipRow::Entry::shortText` ("Filter, Reverb" for "Selected: Filter, Reverb", from
  `selectionctx::chipShortText`; the card quote chip shows the card title for "Replying to <title>") replaces the whole
  words only when they do not fit, while the width a chip asks for is still measured on the whole words. The tooltip
  holds the whole words (the card quote's: "Replying to <title>: your next message builds on this card"). `slotHeight(width)` eases the rows past the first in and out
  (160 ms, 80 ms under Reduce Motion), so the message list never jumps. `ChatChipRow`: the follow-up chip style (`synth::theme::applyChipStyle`),
  24 px, a note glyph and the reply cut with an ellipsis, an x inside the right end (one button for every chip family,
  `makeWordReplyButton(Remove)` at `chipRemoveBounds`: muted at rest, bright while its chip is hovered or keyed onto, a
  round wash when the pointer or keys are on the x), tooltip with quote and reply, name
  "Reply on <quote>". The chips slide 8 px and fade in over 160 ms (the fade alone under Reduce Motion). Hovering or
  keying onto a chip lights its quoted words; pressing it reopens the box with its reply to edit.
- **Marks.** Quoted words stay marked until sent: `WordMarkOverlay`, a click-through child above the bubble's text view,
  asks the chat for its marks at every paint (`WordReplyHooks::marks`) and draws an accent wash and underline (stronger
  while lit) from `getTextBounds`. A mark in the folded part of a long message is clipped with the text.
- **Anchors are ids and ranges.** A chip and a mark are `{MessageData::id, character range}` (`wordreply::Item`), never
  an index: notices are erased from `messages`, and bubbles are rebuilt on every `updateChatDisplay`.
- **What is sent.** Send with chips (the field may be empty) is ONE message and ONE request. `sendRequest` routes on the
  user's own words only (`wordreply::ownWords`: the replies, then the field), never on a quote: a quote that says "make a
  song" starts no song. The block from `WordReplyContext.h` is added only where the text goes to the model
  (`WordReplies::modelText`, called from `dispatchRequest` and `startSongPlan`; a card quote's block comes first):

  ```
  [Replies to quoted words]
  Quote: "<words, newlines as spaces>"
  Reply: <reply, newlines as spaces>
  [End quoted replies]
  <the request field's text>
  ```

  Quotes are model output, so every control character is a space; the block is read line by line from its top, so no
  quote or reply can end it or start a line of its own. The bubble holds only the typed words; its replies show above
  them (`WordReplySentList`, quote in the muted colour, hovering one lights the words in the source message by id and
  range, or by searching earlier messages for the quote after a reload). Chips and marks clear on send.
- **Try again.** `ChatNotice::resendWords` keeps what the request carried, like `resendReplyId`; `resendNotice` arms it
  again before `sendRequest`.
- **History and export.** `reconstructMessageContent` writes the block (the card block outside it), `replayMessagesFrom`
  reads it back with `wordreply::parse`, and the export request is the block plus the words. A new or restored chat
  clears the chips, marks and box.
- **Keyboard.** A message text is a Tab stop; Shift with an arrow, Home or End selects in it (a read-only editor takes no
  other keys, so `SelectableChatText` extends the selection itself); Return with words selected opens the box with the
  keys in its field. Chips are Tab stops with the focus ring.

Tests: `Tests/UI/Assistant/AIChatComponent/AIChatComponentWordReplyTests.cpp`; scenario `ai-word-reply.yaml`.

## Selection as context

What is selected in the project shows as chips above the request field and goes with the next typed message, so what
the assistant reads is visible; what the user adds by name stays [pinned](chat-pins.md). One selection chip per kind, flowing after the card quote and the word-reply chips over at most
two rows, more for [points](#point) (see [Chips](#reply-on-words)):

| Kind | Read from | Chip |
|------|-----------|------|
| Cards | `GraphEditor::getSelectedNodes`, each by the title its card shows (`moduleTitle`); two of one title are numbered "Bass 1", "Bass 2" by `partnames::numbered` (`Source/AI/PartNames.h`, shared with the edit-plan rows) | "Selected: Filter, Reverb" |
| Clips | `TimelinePanelComponent::getClipSelection`: name (its track's when it has none) and bar span | "Clip: Bass, bars 17-32" |
| Bars | the Range tool's `getRangeSpan`, with its tracks in the tooltip | "Bars 9-16" |
| Tracks | `selectedTracks()` (the mixer strips share it), only when no clip or range is selected: those already name their tracks | "Track: Bass" |
| Notes | the open piano roll's selected notes | "4 notes in Bass"; one alone by its pitch, "C3 note in Bass" |
| Automation points | the selected points of each lane whose curve shows | "3 points in Cutoff on Filter, bars 5-6" |
| Sections | the section strip's selected blocks | "Section: Chorus, bars 9-16" |
| Marker, Control | what was [touched last](#selection-as-context) | "Marker: Drop, bar 9", "Selected: Cutoff on Filter" |

A selection chip is dashed and reads "Selected: <what>" ("Selected: bars 9-16", "Selected: marker Drop, bar 9"); the
table's words are what the block, the sent line and a pinned chip say.

- **Feed.** `MainComponentSetup` gives the panel a provider (`setSelectionProvider`, `readAISelection` in
  `MainComponentAISelection.cpp`; no `GraphEditor` member). The panel reads it on a 5 Hz timer only while it is visible
  (`SelectionChips::syncTimer` from `visibilityChanged`) and rebuilds nothing unless the snapshot changed; the same kinds
  with other names change the chips' words in place, so a chip never blinks empty and one holding the keys keeps them:
  the chip glides to its new width while the words cross-fade (`ChipWordsButton`, see Motion).
- **Touched last.** `MainComponentTouchedControl` hears every press and focus change of the app's windows and keeps one
  control or timeline marker: the last one pressed, or a control the keys reached. `asksynthy::controlAt` finds it: each
  card, macro face, mixer strip and mod dot menu answers its own `controlAt`, and a popover or window goes on to what opened it
  (`setOpenedFrom`, `UI/Layout/OpenedFrom.h`; a new one that shows a card's controls calls it). The chip follows: the
  next control replaces it; pressing anything else leaves it; a click on the empty canvas, its card's deletion and a
  project load (`startFreshUndoHistory`) clear it. It holds the node and parameter, so a rebuilt card keeps it, a rename
  shows the new name, and a chip hidden by Send or x stays hidden until another control is touched (`Part::isStill`).
  A control that is also pinned shows once, as the pinned chip.
- **Lifecycle.** The selection chips mirror the live selection. Send (Return or the button) takes what they show and hides
  each kind at its sent value; an x (or Backspace) hides that kind. A hidden kind comes back when its selection changes; an empty
  selection shows no chip. Esc never drops a selection chip (it closes the word box, then the card quote). A new or restored
  chat shows everything again and drops every pin. The Ask About Selection key and the + menu's Selection item are one toggle
  (`SelectionChips::toggle`, `toggleSelection`): when every selected part already has its chip they take them all off,
  and they stay off through the 5 Hz read until the selection changes; otherwise they put them back. A press that had to
  open the panel, or that comes before the read has shown a new selection, always adds. Only a typed send carries it: a follow-up suggestion, a starter or a word reply sent alone
  do not. The send rule is unchanged: an empty field with no word chips sends nothing.
- **What is sent.** Routing reads the typed words only (a card named "Make a song" starts no song). The block from
  `SelectionContext.h` joins the text only where it goes to the model, inside the quotes block (`WordReplies::modelText`,
  so both `dispatchRequest` and `startSongPlan` get it): card block, then quotes, then

  ```
  [Selected in the project]
  Cards: Filter, Reverb
  Bars: 9-16 on Bass, Lead
  [End selection]
  <the request field's text>
  ```

  Every name is one line (`selectionctx::oneLine`), and the block is read line by line from its top, so no name can end
  it. No request field or server route is added. Try again keeps it (`ChatNotice::resendSelection`, like `resendWords`).
- **In the chat.** The sent bubble shows a dim line under any quote line, a dashed square and "With: " then the parts
  joined by a middle dot ("With: Filter, Reverb · Bars 9-16", `SelectionSentLine`), with either value of the setting.
  `reconstructMessageContent` saves the block (inside the quotes block) and `replayMessagesFrom` peels card, quotes,
  then selection, so a reopened chat shows the line, never the block.
- **Keys.** Each chip and its x are Tab stops with the shared focus ring, and Left and Right walk a row's chips; a chip is named "Selected: <what>" or
  "Pinned: <what>", the x "Remove this from the message", and the tooltip names everything it holds. Backspace or
  Delete on any chip of the line (pin, selection, word reply or the card quote's x) removes it and puts the keys on the
  next chip, else the field (`ChipRemoveKeys`, consumed at the chip so the app never deletes what it names). Opt+Cmd+A
  (`aiAskAboutSelection`, [shortcuts](../control/shortcuts-ai-panel.md)) opens the panel, shows every kind again and
  puts the caret in the field, or takes the selection chips off again (taking off leaves the keys where they are). It
  never removes a pin, except the control pin it added itself.

- **Add context (+).** The + at the left end of the request field (`AddContextButton`, id `aiAddContext`, "Add context", a
  Tab stop before the field) opens a menu of seven items: Selection, Point at something, Track or clip, Preset, Sound or
  sample, Earlier AI card and Whole project; see [Context from anywhere](#context-from-anywhere). Selection and Point show
  their live keys, so a rebound key shows at once; the tooltip names the Point key.
- **Points.** A point is a numbered chip (`Kind::point`, block head `Point N: `, N 1 to 9) in the selection group, after
  the other chips; unlike the other kinds a message holds up to nine, kept in number order. The block, `chipText`,
  `fullText` and the sent line ("1 Filter, Reverb, cable") know it; `parse` reads it back so a reopened chat keeps the line.
- **Motion.** Each group is a `ChatChipRow`: it fades in over 160 ms and its chips slide 8 px into place, up on the
  selection and pin row, down on the card quote and word rows (the fade alone under Reduce Motion). A removed chip fades
  out and the rest glide to close the gap. A selection chip that becomes a pin fills in place. A chip whose words change
  glides to the new width over 160 ms while `ChipWordsButton` fades the old words out and the new ones in; what both
  begin with stays at full strength. Reduce Motion fades the chip over in place (80 ms); Animations Off is instant.
- **Test mode.** `aiSelectionChips` reports `chips`, `chipTexts`, `live`, `hidden`, `dismissed`, `polling`, `asks`,
  `fieldHasKeys`, `lastRequest` (the exact model text), `added` and `pins`; the chips are `aiSelectionChip` / `aiSelectionChipRemove`, the
  sent line `aiSelectionSentLine`.

Tests: `Tests/UI/Assistant/AIChatComponent/AIChatComponentSelectionChipTests.cpp`, `AIChatComponentPinTests.cpp`, `AIChatComponentPointChipTests.cpp`,
`SelectionContextPointTests.cpp`, `AddContextButtonTests.cpp`, `Tests/UI/Assistant/AskSynthy*Tests.cpp`; scenarios
`ai-selection-chips.yaml` (and `-light`, `-neon`), `ai-touched-control.yaml`, `ai-touched-note.yaml`.

## Names in replies

A run of Synthy's answer that is exactly the name of a part of the open project is a link to that part. It is underlined
in the accent; the user's own messages and notices have none. Matching is on this side only (`UI/Assistant/AIChatComponent/ChatNameLinks.h`,
`synth::namelinks::find`); nothing about it is in a request or a response.

- **What links.** A card (named as the selection chips name it: `cardNamesOf` in `MainComponentAISelection.cpp`, so two
  cards that read alike are "Filter 1" and "Filter 2"), a track or a clip. The run must be the whole name, case-sensitive,
  with no letter or digit right before or after it ("filter sweep" does not link "Filter"; "Bass 10" does not link "Bass 1").
  The longest name wins and links never overlap. A name under two characters links nothing. When a card, a track and a
  clip share a name the card wins, then the track. Two different parts of one kind with the same name ("Clip 1" twice)
  link nothing: the link would be a guess.
- **Hover** lights the part in the app: a soft accent wash and outline (`PartLitWash`) fades in over the card, the track
  row or the clip, and out again when the pointer leaves. A part that is off screen is not lit and the view never moves
  for a hover. The pointer is the pointing hand over a link.
- **Click** selects the part; the view moves only when the part is off screen (a card is flown to, a track row or a clip
  is scrolled into view), and a closed bottom dock or a hidden canvas is shown first. **Double click** selects it alone,
  then centres and zooms to it (a card is zoomed to at least 100% and flown to; a clip is centred and zoomed to fill about
  two thirds of the lanes). **Cmd-click** adds it to the selection (it never takes a selected part out). A click or double
  click on a link is never a reply to words; a drag that starts on a link still selects the text. The work runs a turn
  later, as the "On top of" link does, because the click can rebuild the list the link is in.
- **Keys.** With the message focused and no words highlighted, Left and Right step through its links (Right from none goes
  to the first, Left to the last; the ends hold), Return selects the link, Cmd+Return adds it, Option+Return shows it
  (centre and zoom) and Escape lets it go. The link holding the keys is lit like a hovered one, wears the focus ring and is
  announced ("Reverb, card. Return selects it, Option-Return shows it."). Return with words highlighted still replies to
  the words, and a message with no links keeps its arrow keys as they were.
- **Plan rows.** The part in an edit plan card's row (`PlanRowView`) is a link the same way when it is exactly one part of
  the project: only that text takes the mouse and the rest of the row stays click-through; it is mouse only (the card's
  Tab order is its buttons). The pointer anywhere on the row (the setting, the values) lights the part too, heard through
  a mouse listener on the row's parent, so the row never takes the mouse for it.
- **Numbers of points.** While the outlines of [Point](#point) are up, a lone digit 1 to 9 that names one of them is a link
  of `PartKind::point` (`ChatPointLinks.cpp`, not `find`, which drops names under two characters), as are "Point 2" and
  "box 3" whole. The digit must have no letter, digit, hyphen, slash, colon or percent sign right next to it and no dot
  with a digit beyond it ("bars 1-48", "1/4", "1.5", "1%" never link; "1." at a sentence end and "(1)" do), and one right
  after a part's name ("Filter 1") belongs to that name. Hover lights the point's outline with the wash, a click selects
  what it covers (the first part plain, the rest added), the keys work as for names, and the names in the same text keep
  linking. An outline the pointer is in lights its numbers in every visible reply (`namelinks::setAppLit`, a listener the
  overlays repaint on).
- **Wiring.** `MainComponent` installs the one set of hooks (`namelinks::setHooks`, `MainComponentNameLinks.cpp`); with none
  (the plugin, a test with no app) nothing links. The test-mode probe `aiNameLinks` reports `links`, `litPart`,
  `selectedCards`, `viewZoom` and `focusedLink` (`scenarios/ai-name-links.yaml`).

Tests: `Tests/UI/Assistant/AIChatComponent/ChatNameLinksTests.cpp`, `ChatPointLinksTests.cpp`; scenarios `ai-name-links.yaml`
(and `-light`), `ai-plan-row-hover.yaml`.

## Point

Point is how the user shows the assistant a place in the project instead of selecting it: Opt+Cmd+P (`aiPoint`, rebindable,
a global AI panel key like Ask About Selection: [shortcuts](../control/shortcuts-ai-panel.md)) or "Point at something" in
the [+ menu](#selection-as-context) starts it, and the key again or Esc leaves. Everything is on this side: the point
travels as a `Point N:` line of the selection block, no request field, route or backend change.

- **The mode.** A 2 px accent frame around the work area (the window without the AI panel) and a hint tab at the top
  centre ("Point: drag a box over anything, Esc leaves") fade in and out with the shared `FadeVisibility`; the project keeps
  playing and the AI panel stays usable (the overlay never covers it). `PointOverlay` (`UI/Assistant/PointOverlay.h`) is
  the surface; it decides nothing about the project, the app answers through callbacks. A drag in the work area draws a
  dashed 1.5 px accent box (6 px corners, 8% fill); a click (under 4 px) picks the innermost thing under the pointer.
  The wheel still scrolls and zooms the view beneath.
- **What a box means** (`MainComponentPoint::resolveBox`). Every card, track and clip of `MainComponentNameLinks::parts()`
  whose `areaOf()` meets the box, plus "cable" (or "2 cables") when a cable runs between two cards in it, worded as the
  chip words it: "Filter, Reverb, cable", "Bass, bars 33-48". A click on a knob or a mixer control is that control alone
  ("Cutoff on Filter", `asksynthy::controlLabelAt`). Nothing there: the hint says "Nothing there to
  point at" for 1.5 s (no beep, no dialog). A tenth point is refused ("Up to nine per message"), replacing nothing.
  All nine chips stay on show, each with its x and Tab stop (see [Chips](#reply-on-words)).
- **Outlines.** Each point draws a numbered outline: the dashed box around the union of its parts' current areas (it
  follows scroll and zoom on a 10 Hz timer that runs only while an outline exists and repaints only when an area changed;
  a control keeps the box it was pointed at) and a 20 px accent badge with its number on the top-right corner. An outline
  fades in with the shared fade while its badge grows from 80% to 100% over 160 ms (the fade alone under Reduce Motion or
  Off), and fades out when removed. Outlines take no clicks outside the mode.
- **Lifecycle.** The chip is the point: its x or Backspace removes the point and its outline. Send moves the points to
  "sent": the chips leave, the outlines stay for the answer. The next message that carries no points, or the first new point
  of a new message, clears the sent ones (numbering restarts at 1); a new or restored chat clears everything.
- **Lighting.** Hovering a point's chip, a number in a reply, or its outline lights the outline with `PartLitWash`; the
  outline also lights its numbers in the replies. The outline hover is heard by a mouse listener on the host, not by a
  component taking clicks.
- **Keys.** While the mode is on the overlay holds the keys: Tab, Shift+Tab, Right and Left step a candidate through the
  on-screen parts (the control that had the keys first, then cards, tracks and clips in `parts()` order), lit with the
  wash; Return points at it, Esc leaves, and all four are used up there (they never reach the app's shortcuts or the
  canvas). Leaving gives the keys back to where they were. A screen reader hears "Point mode. Drag a box over anything, or
  Tab to a part and press Return. Escape leaves." and each candidate as "<name>, <kind>".
- **Wiring.** `MainComponentNameLinks` owns `MainComponentPoint` (created in `wireNameLinks`, wired to the chat by
  `connect`); the chat exposes the chips' events as `SelectionChips::points`.
- **Test mode.** Probe `aiPoint`: `active`, `points` ("1:Filter, Reverb, cable|2:Bass, bars 33-48"), `outlines`,
  `sentOutlines`, `candidate`, `litNumber`, `hint`, `badgeScale`; the overlay is `aiPointOverlay`, its frame `aiPointFrame`,
  an outline `aiPointOutline:<n>`, the + button `aiAddContext` (`menuItems`, `menuOpen`). `aiNameLinks` `links` lists a
  reply's point links ("1", "Point 2").

Tests: `Tests/UI/Assistant/PointOverlayTests.cpp`, `MainComponentPointTests.cpp`, `AIChatComponent/AddContextButtonTests.cpp`,
`AIChatComponentPointChipTests.cpp`, `SelectionContextPointTests.cpp`, `ChatPointLinksTests.cpp`; scenarios `ai-point.yaml`,
`ai-point-key.yaml`, `ai-point-light.yaml`.

## Context from anywhere

Anything the assistant can be asked about can be added from where it is, not only from the selection. Three ways in, one
result: a chip above the request field and a line in the block that goes with the next message.

**The + menu** (`AIChatComponentSelection.cpp`, items built in `installContextMenu`, shown by `AddContextButton`):

| Item | Does |
|------|------|
| Selection | the same toggle as the Ask About Selection key (shows its key); ticked while the selection goes with the message, greyed as "Selection (nothing selected)" when there is none |
| Point at something | starts [Point](#point) (shows its key) |
| Track or clip | submenu of the project's tracks, then clips (a separator between), at most 30 of each; a pick pins it ("Track: Bass"); "No tracks or clips yet" when empty |
| Preset | submenu of categories, each a submenu of its presets (a preset's category, "Other" when none); a pick adds a preset chip; "No presets" when empty |
| Sound or sample | the favourite sounds (at most 12), a separator, then "Browse sounds..." (opens the sound browser; greyed where the app gives no browser); "No favourite sounds yet" when none |
| Earlier AI card | the chat's cards, newest first, at most 12; a pick starts the [card quote](#reply-on-a-card); "No AI cards in this chat yet" when none |
| Whole project | adds the whole-project chip |

An empty submenu shows one greyed line saying why, never a missing item. Where a source is not wired (no preset list), the
submenu reads as empty.

**New kinds** (`SelectionContext.h`, `Kind::preset`, `sample`, `project`; pinned like any added thing, so shown after the points in the
order added). Block lines, split at the first " -- " (so a name never holds one: `nameOnly` turns it into " - "):

```
Preset: Night Bass -- modules: Oscillator, Filter, Reverb
Sample: kick_09.wav -- one-shot, 0.4 s, kick, punchy
Project: the whole project
```

`parse` reads them back for a reopened chat's sent line. Chips read "Preset: Night Bass", "Sample: kick_09.wav", "Whole
project". A message that carries the whole project routes as an edit request (`carriesProject`) unless it is a question.

**Chip lifecycle.** Added chips (`SelectionChips::addPart`) join the selection group after the points. The same kind and
name is never added twice; at most 8 are held (`kMaxAdded`), the ninth is refused. An x or Backspace/Delete removes one
(`ChipRemoveKeys`, as for the other chips). Send takes them and clears them; Try again resends them
(`resendSelection`). Adding one puts the keys back in the field.

**Drop on the field** (`ChatFieldDrop`, which `AIChatComponent` derives from; wired in `AIChatComponentSelection.cpp`).
It takes a drag only while the pointer is over the + and the field (`hooks.fieldArea`); elsewhere the drop goes on to
what lies beneath.
- Audio files from Finder (wav, aif, aiff, flac, mp3, ogg; others are ignored) become sample chips named by the file;
  a file the sound browser knows carries its kind, length and tags.
- A sound dragged from the sound browser arrives through `SoundDropAdapter`, as at the other sound targets.
- An earlier AI card dragged by its card (`AiCardDragSource`, description `aiCard:<message id>`) is the same as its Reply
  button: the card quote shows. Dropped anywhere else the drag does nothing (`DragChipImage.h` is the drag's picture,
  shared with the sound rows).
- While a drag it takes is over the field, `ChatDropOutline` (`aiContextDropOutline`) draws a 2 px accent outline in the
  field's corner radius, fading in and out over 160 ms; it takes no mouse.

**@ names** (`ChatAtNames`, id `aiAtNames`). Typing `@` at the start of a word (field start or after a space) and a
letter opens a list above the field, its left edge under the `@`; the word may hold spaces ("Reverb Hall") for as long as
something matches, up to 40 characters. It closes on a newline, a caret before the `@`, no match, lost focus or a field
that is read-only. Rows: every card, track, clip and preset whose name contains the word, plus up to 5 matching sounds,
prefix matches first, each group in that order; at most 8 rows, each "Reverb · card" (kinds card, track, clip, preset,
sample). The field keeps the keys: Up and Down move the lit row (wrapping, spoken), Return or Tab pick, a click picks.
A pick takes the `@word` out and adds the chip (a card, track or clip becomes an "About:" pin). Esc closes the list
first; with it closed Esc goes on as before (word box, then card quote). The list fades and slides in 160 ms, 8 px.

**Test mode.** `aiSelectionChips` adds `added` (the added chips' texts joined by `|`); `aiAddContext` reports `menuOpen`
and `menuItems`; `aiContextDropOutline` reports `dropHighlight` and `lastDrop` ("files: a.wav|b.wav", "card: 12");
`aiAtNames` reports `open`, `query`, `rows` and `lit`.

Tests: `AIChatComponentWordReplyTests.cpp` (the + menu), `AIChatComponentCardReplyTests.cpp` (field drops, @ names) and
`SelectionContextAddedTests.cpp` in `Tests/UI/Assistant/AIChatComponent/`. Scenarios: `ai-add-context-menu.yaml`,
`ai-add-context-drop.yaml`, `ai-add-context-at-names.yaml`.

## Edit a sent message, with versions

Any message you sent can be edited and sent again. Everything is on this side: the answer is an ordinary request, the
server only logs it. The code is `AIChatComponentEditVersions.{h,cpp}` (the model, `AIChatComponent::EditVersions`) and
`EditVersionViews.{h,cpp}` (the views); the bubble only hosts them.

- **The pencil.** A pencil icon button sits in the top-right corner of a user bubble, in the role band (so it never
  covers text). Like the card Reply button it is always laid out and a Tab stop, clear and click-through at rest, and
  fades in (160 ms, out 110 ms; 80 ms under Reduce Motion) while the bubble is hovered or has the keys. Title "Edit
  message", tooltip "Edit this message (Up in an empty field edits your last one)". It is off (with the reason in its
  tooltip) while an answer is awaited, a song builds or a project loads.
- **The editor.** The pencil, or Up in an empty request field (`aiEditLastMessage`, rebindable, panel scope; with text
  in the field Up steps focus as before), turns the bubble's text into an editor holding the old words, caret at the
  end. Return sends again, Shift+Return is a new line, Esc cancels. Esc closes the editor first, before the word-reply
  box, the quote and a request in flight. The draft is kept in the model, so a redraw of the list does not lose it.
- **Work after.** At send each user message keeps, for this session only, the project (`capturePlanSnapshot`), the undo
  edit serial and a copy of the model's history from before it. "Work came after" means the project now differs from
  that copy (the serial stands in when the host has no timeline). With none, Return resends at once: the old wording and
  everything after it become version 1, the new wording goes in the same bubble as version 2, one request, the project
  untouched.
- **The question.** With work after, an inline card under the message asks "You did more after this message", one row per
  applied edit-plan card or built song ("Synthy · 2 changes · Filter Cutoff"; a card the user already took back is not
  listed) and "You · changes by hand" when the project differs from what the last card left (or, with no cards, from
  before the message). **Ask below** (primary, first focus; Return) changes nothing: the original keeps its wording and the
  new wording goes out as a new message at the bottom with a quote line (the reply quote line, carrying the old wording in
  curly quotes). **Go back and redo** captures the project as version 1's end state, restores the message's copy with
  `restorePlanSnapshot` (one undo step), moves the old wording and every message after it into version 1, sets the model's
  history to the turns before the message and sends the new wording as version 2. Esc goes back to editing. It fades in
  and out like the card Undo question.
- **Versions.** A message with versions shows "‹ 2 / 3 ›" at the top right of its bubble (arrow buttons are Tab stops,
  Left and Right step too; titles "Previous version" / "Next version"). Stepping stores the shown version (words, the
  messages after it, the project as it stands, the history), swaps in the other one, restores that version's project as one
  undo step, sets the model's history to the shown transcript and cross-fades the swapped part of the list (a plain
  fade under Reduce Motion). No request is sent. Anything done in a version stays with it; sending a message while on a
  version appends to it. Versions are held per message id (`EditVersions` is a map id -> versions), so an earlier message
  can be edited again and nests its own.
- **Undo follows.** After Cmd+Z or Shift+Cmd+Z settles, when the project equals exactly where another version ended (and
  not where the shown one began) that version is shown, with no new step: undoing the "go back" restore flips the switcher
  back to version 1, redo flips it forward.
- **After a reopen.** The project copies are session-only (`dropCardSnapshots`, a project opening, and a chat opened from
  History have none). The question then offers Ask below only (Go back is off, tooltip "The project copy from before this
  message is gone after reopening"), and the arrows switch the words only, with a dim line "Project unchanged: this
  version's project copy is from an earlier session" under the switcher.
- **Saved.** The local chat record (`LocalConversationMessage::versions`, each `{text, messages}` as saved messages, nested
  versions too, plus `versionShown`) and the header flag `hasVersions` next to `hasSong` (before `messages`, so the list's
  fast head read finds it). `mergeSongChats` treats it like `hasSong`, so a Pro chat with versions opens from this
  computer's record, and Clear history removes those records too. The cloud copy is untouched. Restoring a chat rebuilds the
  versions (text only).
- **Test mode.** The probe `aiEditVersions` reports `editing`, `asking`, `draft`, `rows` ("Synthy 2 changes ...|You changes
  by hand") and `versions` ("2 / 2"); ids `aiEditPencil`, `aiEditField`, `aiEditQuestion`, `aiEditGoBack`,
  `aiEditAskBelow`, `aiVersionPrev`, `aiVersionNext`, `aiVersionLabel`, `aiVersionNote`
  (`scenarios/ai-edit-versions.yaml`, `ai-edit-versions-keyboard.yaml`).

Tests: `Tests/UI/Assistant/AIChatComponent/AIChatComponentEditVersionsTests.cpp`, `Tests/UI/Layout/PanelStepKeysTests.cpp`.

## Requests from an agent

An outside agent connected to the local agent server can send a chat message with `ask_agent_synth`, behind the
person's second switch ([mcp-server](mcp-server.md#asking-agent-synths-ai)). `AIChatComponent::AgentAsks`
(`AIChatComponentAgentAsk.cpp`, the chat's `mcp::AgentAskTarget`, reached through `agentAskTarget()`) sends it with the
same `sendRequest` as Send, so the request, its routing and its cost are those of the same words typed; the person's
selection chips and word replies do not ride along, as nothing armed them. It refuses before sending while a project
opens, while the chat is busy or a song plan waits for Build, while signed out on the hosted service, and with no uses
left.

- **The bubble says who sent it.** A user message sent for an agent has `MessageData::fromAgent` and shows the shared
  **From your agent** badge (`BadgeKind::FromAgent`, `UI/Chrome/Badge`) in its role band after "YOU"; its accessible
  description ends with "From your agent." The model text is the request alone. Session-only, like the selection it
  carried: a reopened chat shows the words without the badge.
- **The job presses the buttons.** When the answer lands (`handleResponse`), an edit plan the preview accepted is
  applied with `applyEditPlan(index)`, exactly the card's Apply (one undo step; the redrawn card reads Applied with
  Undo); a refused plan that `PlanRetry` asks for again keeps the job working; anything else ends it. A song plan
  (`handleSongPlan`) is built with `buildSongAt(index)` when the known uses left cover its price; the build's ending
  (`AIChatComponent::Steer::settle`) ends the job. As after a typed request, the reply takes keyboard focus back to the field.
- **What ends a job early:** the person's Cancel (`handleUserCancel`, `cancelSongBuild`), a timeout (`timerCallback`),
  a new chat, a restored chat, a project opening (`startNewChat`, `restoreConversation`, `setProjectLoading`) or the document replaced at once by New or a preset (`documentReplacing`, from `MainComponent::guardUnsavedChanges`). After
  those, a late answer is shown as before but never applied for the agent.

- **The person's own edit got in the way.** An answer whose card offers Recalculate is never applied for the agent: the
  job ends as failed and says what was changed. The offer stays in the chat for the person.

## Response timing marker

Assistant bubbles that end an in-flight wait — a successful reply, a provider error, a cancel, or
the request timeout — show a compact elapsed-time label right-aligned on the same role row as
`"AI"` (`340ms`, `1.2s`, `1m 5s`). The value is wall-clock milliseconds from send until the wait
ends, stored on `MessageData::responseMs`; a plan card repeats it in its header. The time is saved with the
conversation: `reconstructMessageContent` appends `<!-- took-ms:N -->` to an assistant answer's content (local and
cloud history alike, no schema change), `replayMessagesFrom` reads it back and `restoreConversation` strips it before
the turns go back to the model, so a reopened chat shows the same time. The chat export carries it as `durationMs` on
the turn. Patch-retry or apply-failure bubbles and answers saved before this leave `responseMs` at `-1` and omit the
marker. Format helper:
`AIChatComponent::formatResponseTime`.

A song turn that built into a project already saved on disk also carries `bundle`, the absolute path of that project
(asked from the host through `AIChatComponent::currentProjectFile`); an unsaved project leaves the field out, so a
reader can open the project only when the file names one.

A song turn that built into a project already saved on disk also carries `bundle`, the absolute path of that project
(asked from the host through `AIChatComponent::currentProjectFile`); an unsaved project leaves the field out, so a
reader can open the project only when the file names one.

While a request is in flight, the `"AI is thinking..."` status line shows the same formatted elapsed
time and refreshes on a 500 ms `juce::Timer` tick — label text only, not a full chat redraw. That
timer also enforces the request timeout.

The line sits in the chat itself with a pulsing dot to its left (`waitingSpinner`, the same `SpinnerDot` as
the input row's, id `chatThinkingDot`; the line is `chatThinkingLabel`), so the chat never looks stuck while the toolbar button and the input row pulse.
The first time a wait starts the dot and the line fade in (`FadeVisibility`); a list rebuild during the same wait keeps
them showing, and the reply's bubble replaces the row when the wait ends. The dot holds steady under Animations Off
(`SpinnerDot::startPulse`).

## Request timeout

The default request timeout is **4 minutes** (240000 ms), user-configurable via Settings → AI →
Request Timeout, with presets of 2, 4 (default), 6 and 10 minutes. The persisted key is
`aiRequestTimeoutMs` in milliseconds (`juce::ApplicationProperties`).

**ONE value drives both halves of the timeout**: `AIChatComponent`'s in-flight-request watchdog (the
500 ms timer above, comparing elapsed time against `AIChatComponent::requestTimeoutMs`) and the
active provider's own HTTP connection timeout (`AIProvider::setRequestTimeoutMs()`).
`AIIntegrationService` holds the last-configured value and re-applies it to any newly installed
provider inside `setProvider()` — the same "must survive a provider swap" contract as
`refreshModels()` below — so switching providers can never silently reset the timeout to that
provider's own hardcoded default.

**Why one value.** Two independent constants drift: a UI watchdog shorter than the provider timeout
cancels every request before a local model on modest hardware can legitimately finish, and always
reports it as a timeout, which is misleading about where the limit came from.

When it runs out, the thinking row is replaced by the "No answer, try again" [notice](#notices), whose small line says
how long was waited. A song build is the exception: its card waits on the build stream and reports for itself.

## Bubble sizing and wrapped-height measurement

Each `MessageBubble` caps at `kBubbleWidthFraction` (0.8) of the message list width, with the
remaining gutter left on the side opposite the sender: user bubbles hug the right edge, assistant
bubbles the left (`MessageBubble::isUserRole()`, read by the layout loop). Bubble fill, border, role
and timestamp colours resolve through theme tokens (`accent`, `surfaceHi`, `border`, `textMuted`)
via `dynamic_cast<AppLookAndFeel*>(&getLookAndFeel())`, never raw `juce::Colours`.

`AIChatComponent::computeWrappedTextHeight(font, text, width)` is the **required pattern** for any
chat-panel element whose text length varies at runtime. It measures the actual wrapped height via
`juce::GlyphArrangement` rather than estimating from a fixed line count or a fixed single-line
height, which is what lets a long wrapped line — a refused plan's reason, a long
`hostedModeNotice` or `downgradeStripLabel` — get clipped.
`EditPlanCard::getRequiredHeight(width)` takes the render width as a parameter for the same reason:
the height calculation and the actual render width must always agree.

## Long messages fold

Nothing in the chat is cut off with an ellipsis. A bubble shows at most six lines of text; a longer
message (an assistant answer, or an error such as an unreachable provider) shows its first six lines
and a "Show more" link (`TextLinkButton`), which unfolds the whole text and then reads "Show less". The
text view inside the bubble always holds the whole message at its full measured height (no border, so
the wrap matches the measurement) and a clipping parent shows only the first six lines while folded,
so the view itself never truncates. A message of six lines or fewer has no link and no extra space.

The fold state is `MessageData::textUnfolded`, so `updateChatDisplay()` rebuilds keep it; it is not
saved with the history, so a restored chat starts folded. The link is a Tab stop with the accent focus
ring, titled and tipped "Show the whole message" / "Show less of this message"; the bubble's screen-reader
title is the whole text whether folded or not. The height change animates over 160 ms ease-out: the
bubble holds a `fold fraction` driven by an `AnimationDriver`, and each frame re-runs the list layout,
which asks the bubble for its interpolated height (the same list relayout the card's Show details uses,
now animated). A bubble that is not on screen snaps.

## Where an AI card's buttons go

Every AI card (the edit-plan card, the song plan card, the build steps card) places its actions by one rule: **one row,
quiet to loud**. A quiet option (Show details) is a Secondary pill (`TextLinkButton`, [theming](../layout/theming.md)) at the far left; a stop action (Cancel
on the song plan and on a running build) is an outlined `StopButton` in the same far-left place; a second action is an
outlined button left of the primary; the primary action is filled with the accent in the right corner. Buttons are
24 px tall in a 28 px row, 4 px apart, sized to their text: `cardactions::fitWidth` asks the button's look and feel
for its font, so the measured text is the drawn text (the `AIChatButtonTextFit` tests in `AIChatCardActionRowTests.cpp` sweep the panel's text buttons). The row never wraps: at the narrowest chat the link loses its
side padding first. Tab follows reading order, left to right. So the edit-plan card reads Show details ... Save as
preset, Apply; the song plan card Cancel ... Build song; a running build Cancel alone at the left. The shared layout is
`CardActionRow`; `AIChatCardActionRowTests` sweeps every AI card for it, including that Cancel is the same `StopButton`
on every card, 24 px tall, a Tab stop, and readable (4.5:1) in all four themes.

**Cancel is a button, not a link (changes the FRO2256 rule).** FRO2256 made every quiet option a text link, Cancel
included; a text-link Cancel was easy to miss. `StopButton` is transparent with a 1 px outline, a small stop square
before the word, all in the theme's `error` red nudged to read on the card panel (`StopButton::toneFor`, the same red as
Delete in `applyDestructiveLook`; FRO2434 changed it from `warning`): outlined so it never outshouts the filled primary,
red because cancelling a build discards the song in progress. Research: Apple HIG and Material both keep red for data loss and use a plain or outlined button to
cancel an operation; ChatGPT and Claude mark stop with a stop-square glyph. Scenario `ai-build-cancel-stop-button.yaml`.

## Selecting and copying message text

The text of every bubble is a `SelectableChatText` (`SelectableChatText.h`): a read-only, transparent `juce::TextEditor`
with no border or indent (so it wraps exactly as `computeWrappedTextHeight()` measures) and no scroll bars. It selects
and copies like any text field:

- A drag selects, a double click selects a word, a triple click a line; Cmd+C copies the selection, Cmd+A selects the
  whole message, and a right click offers Copy and Select all. A message is never edited (Paste does nothing).
- It is a Tab stop in the message list (tooltip "Drag to select, Cmd+C to copy"); with nothing selected, Cmd+C copies
  the whole message, so the keyboard alone copies a message. Focus reached by the keyboard shows as one accent ring
  around the bubble (`paintFocusRingAlways` from the bubble's `paintOverChildren`); focus from a click or a drag shows
  only the selection, no ring. The editor itself is bare (`kBareTextEditorProperty`): it never draws the text-field
  outline, so the ring is never painted twice.
- The clip that folds the text lets mouse events through to the view, so selecting works on a folded message too, and
  the fold link, the plan card and the Upgrade button keep their own clicks. The selection belongs to one message; it
  does not run across bubbles. The edit plan's details panel is a read-only editor and selects the same way.
- The text colour is `textPrimary`, re-applied when the theme changes.
- The edit-plan card sets its colours (header, preview text, row icons, Apply, thumbs) as values, so it re-applies them on `lookAndFeelChanged()` as well as when it is parented: a live theme switch re-colours a card already on screen. Its header colour is nudged to the readable bar on the panel surfaces and Apply's text falls back to white or black where `textPrimary` does not read on the accent fill (`ReadableText.h`); `AIChatComponentFoldTests.cpp` (the plan-card theme tests) holds every built-in theme to that bar.

Test mode reports a text editor's `selectedText`, which the scenario `chat-select-copy-daylight.yaml` reads.

## Debug logger registration

In **Debug builds only**, `AIChatComponent` registers itself as the global `juce::Logger` by calling
`juce::Logger::setCurrentLogger(this)` inside the `#else` branch of an `#ifdef NDEBUG` guard in the
constructor. The debug console (`TextEditor`) and the "Debug" toggle button are created and wired
there too. The destructor unregisters under `#ifndef NDEBUG`:

```cpp
// Constructor
#ifdef NDEBUG
    juce::Logger::writeToLog("AIChatComponent initialized (Release)");
#else
    // debug console setup + addChildComponent(debugConsole) ...
    juce::Logger::setCurrentLogger(this);
#endif

// Destructor
#ifndef NDEBUG
    juce::Logger::setCurrentLogger(nullptr);
#endif
```

So `juce::Logger::writeToLog(...)` output is piped into the in-UI `TextEditor` debug console **only
in Debug builds**. In Release builds no logger registration occurs.

## Logging rules

Appends to the debug console are coalesced and the console is length-bounded. However:

> **Do NOT add high-frequency `writeToLog` calls** — per-parameter, per-sample, per-frame,
> per-connection. They run on the UI thread. A per-parameter log on preset load causes a
> multi-second UI freeze; this is guarded by `AIStateMapperTest.PresetLoadDoesNotSpamLogger`. Keep
> logging to errors and rare events only.

## Knowledge button and song switch

The title bar carries a **Knowledge** icon button right after History (the Pin glyph, the closest existing one; Return or a click opens the card, no rebindable key), and a strip under the bar carries the per-song "Use Knowledge" pill switch, right-aligned (`AIChatComponentKnowledge.cpp`). Both are Tab stops; the button opens the Knowledge card in place. The same master switch and the delete rows are also in Settings > Preferences > Knowledge. Notes may have several lines (Cmd+Enter saves, Enter is a new line). See [knowledge](knowledge.md).

## Screen reader

The message list is a `ChatMessageViewport` (a `juce::Viewport`): a Tab stop with the accent focus
ring that scrolls with the arrow, Page and Home/End keys, exposed as a **list** titled "Chat messages".
With focus on something inside the list, Up and Down step between its controls instead (a `juce::Viewport` would take
them to scroll, stranding a keyboard user on a card button): they scroll only while the focused item is cut off in that
direction, such as a long message, and a control stepped onto out of view is scrolled into view.
Each `MessageBubble` is a **list item** whose title is the whole message, "You: ..." or "Assistant: ..."
with a note when it carries an edit plan that can be applied (`ChatMessageAccessibilityText.h`);
the text view inside it is a read-only text field titled "Message text" (so a screen-reader user can select and
copy), while a bubble's card and buttons stay separate controls. The edit-plan card is a **group** titled "Edit plan"; its
preview text carries the text as its description. Tab goes Show details, Save as preset (when enabled; a disabled
one is skipped), Apply, in reading order. Apply is a Tab stop with the accent
focus ring, named "Apply edit plan" with the tooltip "Apply this answer to your project. One Undo
takes it back."; Save as preset is named "Save patch as preset" ("Preset saved" once
saved) with the tooltip "Save this plan's patch as a preset without applying it to the project"; Show details, the
thumbs and the comment field are named and tipped too.

The offer to change a song is a **group** titled "Change to this song" whose description is everything it says; it is
announced once, when it lands.

Tab order is the input, Send (or Cancel, in the same slot), the message list, then the cards inside
it in message order (`setExplicitFocusOrder` 1 to 4 on the input row and the list; the rest of the
chrome follows by position). The input box, Send, Cancel, New Chat, History, Export chat and the model picker all
carry a screen-reader name and a tooltip, checked by the `AIChat` surface of the accessibility
coverage test ([`docs/development/accessibility.md`](../development/accessibility.md)).

## The title bar

`AIChatTitleBar` is 38 px tall and sits at the top of the panel, with `kChromeGap` (8 px) between it and the message list
(a layout test keeps the list's top at least that far below the bar). Left: the Synthy mark (32 px, the transparent logo
copies in `assets/brand/`, picked by pixel scale) and the name in semibold 13.5 px. Right: four icon-only `IconButton`s
(28 px, 14 px glyphs: Plus, Clock, Pin, Export): New chat, History, Knowledge and Export chat, each named, Tab-reachable (Left and Right
step between them, going round at the ends; History takes Return but not Space, which stays play/stop), with the accent focus ring and a tooltip of its name and key. Between the name and the icons is the usage slot (`usageSlotBounds()`) holding the usage widget, right-aligned next to New chat; Tab
runs widget, New chat, History, Knowledge, Export chat (explicit focus order, since the traverser sorts by top edge).

**The usage widget** is the one place the pane shows how many uses are left (bug kind same-number-two-sources: the plan card, the
message list and the pane bottom show none). Signed out: a "Sign in" pill with a dashed ring in every panel state (tooltip "You
are signed out. Sign in to use Synthy; a free account has 30 uses a month."). Signed in: a 16 px pie, used part in the accent,
tooltip "7 of 30 uses used this month, 23 left"; at the limit a full pie in the theme `error` colour (Neon and Warm `error` were
moved off the accent hue for this). A click or Return opens `UsageCard` (uses left, plan, refill date, cost note, and on Free
a Get Pro link); Space stays the transport, so the widget takes Return and click only. Hidden while the entitlement is
unknown. Motion: 200 ms pill to pie cross-fade and an eased slice through `synth::ui::motionMs`, 80 ms under Reduce Motion, nothing
when animation is off. Everything reads `UsageSummary` (`Source/AI/UsageSummary.h`); see [accounts.md](accounts.md).

The keys are rebindable `ShortcutManager` actions (`aiNewChat`, `aiHistory`, `aiExportChat`, and `aiAskAboutSelection`
with no button, see
[shortcuts.md](../control/shortcuts-ai-panel.md)) handled by the panel while it has focus. History opens its list as a
popover under the History button, never over it; the button stays lit while the list is open and the list grows out of
the button and shrinks back into it on every close (Esc, a click outside, picking a chat, a click on the button).

## Exporting a chat

See [chat-export.md](chat-export.md).

## Panel visibility persistence

The AI panel's visibility persists via the `ApplicationProperties` key `"aiPanelVisible"`, default
`false`. It is read in `MainComponent::initialiseCommon()`:

```cpp
isAiPanelVisible = appProperties.getUserSettings()->getBoolValue("aiPanelVisible", false);
```

Changes are written back to the same key when the panel is toggled.

## Model discovery ordering contract

`AIChatComponent`'s constructor calls `refreshModels()`, which calls
`AIIntegrationService::fetchAvailableModels()`. **If the service has no provider installed at that
point, discovery short-circuits** — `fetchAvailableModels` immediately invokes the callback with
`({}, false)` when `provider == nullptr` — and no model is ever selected;
`AIProvider::currentModel` stays empty for the rest of the session.

This matters because `MainComponent` declares `aiChatComponent` as a member constructed in the
member-initialiser list, i.e. **before** the constructor body runs, while `aiService.setProvider(...)`
only happens later inside `MainComponent::initialiseCommon()`. The chat component's own ctor-time
`refreshModels()` call is therefore guaranteed to run with no provider installed and is a no-op: it
issues no `/api/tags` request at all.

**Any owner that constructs `AIChatComponent` before installing a provider on the
`AIIntegrationService` it was given MUST call `chatComponent.refreshModels()` again AFTER
`aiService.setProvider(...)`.** `MainComponent::initialiseCommon()` does this immediately after
constructing the provider — either the one injected by a caller or test, or the one built via
`synth::AIProviderRegistry` from the persisted provider id. Skipping this step means `currentModel`
stays empty and every subsequent `/api/chat` request is sent with `"model": ""`, which Ollama
rejects with HTTP 400 `"model is required"`. Locked by
`MainComponentTest.AiProviderGetsModelSelectedOnStartup` and
`AIChatComponentTest.RefreshModelsSelectsModelWhenProviderInstalledAfterConstruction`.

Because `refreshModels()` runs more than once by design — constructor, post-`setProvider()`, and
again whenever `SettingsWindow` triggers a re-fetch after a host or provider change — it must call
`modelPicker.clear()` before re-adding the `"Loading models..."` placeholder at item ID 1. Skipping
the clear lets that `addItem(..., 1)` collide with an ID already in the box (a model from a prior
successful fetch, or the placeholder itself): `juce::ComboBox::addItem()` asserts on duplicate IDs,
and the picker is left showing stale and fresh entries together for the duration of the new fetch.
Locked by `AIChatComponentTest.RefreshModelsClearsStaleItemsBeforeSecondFetchResolves`.

`refreshModels()` is also the resync point for
[the hosted-mode privacy notice](providers.md#hosted-mode-disclosure).

## Auth token re-push contract

`AIIntegrationService::setAuthToken()` is a second instance of the same ordering hazard, for the
same underlying reason: `AccountService` — and the `AIChatComponent`/`AccountSignIn` wiring that
observes it — can exist and fire callbacks before `MainComponent::initialiseCommon()` has installed
a real `AIProvider` on the service.

`setAuthToken(token)` stores the value in `currentAuthToken` **regardless of whether a provider is
currently installed**, and forwards it to `provider->setAuthToken(...)` only if one exists.
`setProvider(...)` then re-pushes `currentAuthToken`, when non-empty, onto whatever provider it just
installed, so a token set first is never lost. `AIProvider::setAuthToken()` defaults to a no-op, so
calling it on any provider — including `OllamaProvider`, which has no notion of auth — is always
safe.

Locked by `AIIntegrationServiceTest.SetAuthTokenForwardsToInstalledProvider` and
`AIIntegrationServiceTest.SetAuthTokenBeforeProviderInstalledIsRePushedBySetProvider` in
`Tests/AI/AIIntegrationService/AIIntegrationServiceProviderConfigTests.cpp`.
