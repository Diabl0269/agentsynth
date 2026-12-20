# Knowledge

Short notes the assistant reads with each request. Only the user sees and edits them; nothing else about the user's
music leaves the computer.

## What a note is

A plain sentence of 1 to 120 characters (`synth::knowledge::Note`, `Source/AI/KnowledgeNote.h`): its text, an enabled
switch, a **reach** (Everywhere, or This song) and a **source** (From you, or Learned). A Learned note becomes From you
once it is edited. The text may hold several lines: each line is trimmed, blank lines are dropped, and a newline counts as
one character toward the 120. A request collapses whitespace and newlines to single spaces, so each note is still one
array entry (`KnowledgeStoreTests`).

## What is sent

`linesToSend()` returns the enabled notes that apply, in list order, at most 8 (`kMaxSentNotes`), each cut to 120
UTF-16 units (the server's own limit). Nothing is sent when the master switch ("Use my Knowledge") is off or the song's
"Use Knowledge" switch is off, whatever the other says. The lines ride as a `tasteProfile` array on `patch.generate`
(`RemoteProvider::setTasteProfile`, set by `AIIntegrationService` just before `sendPrompt`) and `project.generate`
(`buildProjectRequestBody`), and on the song steps' `/v1/song/plan` and `/v1/song/build` bodies; the field is omitted when there are no lines. It is additive and sent only by the app's own
client.

## Where notes live

- **Everywhere notes and the master switch:** this computer, one JSON file (`KnowledgeStore::defaultGlobalFile()`,
  `<user settings>/Knowledge/notes.json`). A damaged file reads as no notes.
- **This song notes and the per-song switch:** the project file, top-level key `"knowledge"`
  (`KnowledgeProjectDoc`, [project-bundle](../architecture/project-bundle.md)). Absent means no notes and Knowledge on;
  a malformed value reads as absent and never blocks the load. It is refused from AI-authored patches
  (`PatchValidationError::KnowledgeNotAllowed`).

## The store and undo

`KnowledgeStore` owns the one ordered list and both switches. Every edit commits once and hands the recorder the
state before and after; the app's recorder (`MainComponentKnowledge.cpp`) turns that into one undo step, so undo, redo,
the unsaved mark and autosave follow the app's own undo system. A change that touches only this computer's notes leaves a
clean project clean. Listeners hear every change synchronously.

## The card

The AI panel's title bar has a **Knowledge** icon button next to History and a strip under it holds the **Use Knowledge** pill switch (a Tab stop; saved
with the project, default on). The button opens `KnowledgeCard` through `launchPopover`: it grows out of the button and
shrinks back on every close path, with the same rise-and-fade, search and Esc / click-away rules as the History list.

Rows (`KnowledgeCardRow`): switch, text (up to 3 lines, then an ellipsis; the tooltip holds the whole note), reach
badge, source badge, pencil, cross; a switched-off row is dimmed. The row is the keyboard stop, the buttons are
pointer-only. Rows are as tall as their text needs, so the row height glides (`HeightGlide`) when the editor opens or
closes and as it grows.

**Editing, one key rule in the row editor and the Add field** (`NoteTextEditor`): Cmd+Enter (Ctrl+Enter elsewhere)
saves, plain Enter inserts a new line, Esc cancels and keeps the old text, Tab moves focus out and never types a tab.
The editor grows with its lines up to 4 (then scrolls inside); the row and the Add field follow it without a jump. A
visible Save button and the hint "Cmd+Enter to save, Esc to cancel" (the platform's key glyphs) sit under it, with the
reach choice. From 100 characters a counter ("112/120") shows under the field and turns warm at the cap. Tab order:
field, Save, reach. The last line is live:
"Sent with each request: the N notes switched on that apply to this song, about W words. Nothing else leaves your
computer."

Keys: Tab reaches the button, then the master switch, then the list (one Tab stop, roving); Up/Down walk rows, Space
flips the row switch (local to the card), Enter edits, Delete removes (undo brings it back), Esc closes the edit, then
the card. The rebindable action `toggleKnowledge` ("Toggle Knowledge for this song") flips the song switch; its tooltip
shows the live key.

Motion uses only shared helpers: `ExitEnterListMotion` (an added note grows with its space in one movement; a removed row
shrinks, then the rows close up, and its undo glides it open), `SwitchGlide` (knob), `FadeVisibility` (display and edit cross-fade), `PopupMotion`/`PopoverSlot` (the popover).

## Preferences > Knowledge

A **Knowledge** category in Settings > Preferences (`PreferencesSettingsTabKnowledge.cpp`, [settings-preferences](../layout/settings-preferences.md)):

- **Use my Knowledge** is the card's master switch (one state in the store, live in both places). Off: no notes are sent
  from any song.
- **Learn from my edits** (`KnowledgeStore::learnFromEditsOn()`, default on, kept in `notes.json` as `learnOn`, not an
  undo step). Only the switch exists: nothing learns yet, and a future learner reads this getter.
- **Learned notes**: "N notes. Notes you wrote are kept." and **Delete learned notes**, which asks first and removes only
  Learned notes (one undo step).
- **Everything**: "N notes." and **Delete all Knowledge**, which asks first and removes every Everywhere note (the
  user's and Learned; This song notes belong to the project and stay). A toast with Undo shows for a few seconds; the
  tab hosts its own toast because the Settings window covers the app's, and Undo is the app's undo.
- A footer says the assistant reads only the notes that are on, with each request, and nothing else leaves the computer.

The buttons disable when there is nothing to delete; counts follow the store live, with the card open or not.

## Guards

`KnowledgeStoreTests`, `KnowledgeRequestTests`, `ProjectBundleKnowledgeTests`, `KnowledgeCardTests`,
`KnowledgeCardMultilineTests`, `PreferencesSettingsTabKnowledgeTests`, `ShortcutManagerKnowledgeTests`; the UI scenarios
`Tools/ui-verify/scenarios/knowledge-card.yaml` and `knowledge-preferences.yaml`.
