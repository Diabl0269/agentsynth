# Pins in the AI chat

The [selection chips](chat-component.md#selection-as-context) follow the project; a pin is what the user added by name.

Only an explicit add pins: "Ask Synthy about this", the + menu (track, clip, preset, sample, whole project), an @ name
and a drop. The live selection and the touched-last control follow the user instead. `ChatPins` holds them, at most
eight, in the order added. A ninth is refused with a toast and an announcement ("8 things is the most a
message can carry. Remove one first."); a held pin whose target is deleted gives up its place instead.

- **One chip per thing**, accent-tinted with a filled pin glyph: "Clip: Bass, bars 1-4", "Track: Lead", "Card: Filter",
  "About: Cutoff on Filter". A multi-selection asked about pins one chip each.
- **Kept by id, never by name** (`selectionctx::Part::id`: the clip's or track's id, the card's node uuid, a control's
  `ControlRef::id()`, a bar range's and a note pin's ids). The app words each pin as of now
  (`MainComponentAISelection.cpp`, `resolvePin`), so a rename shows on the chip. A deleted target hides its chip and
  keeps the pin, so undo brings it back, and a message never names it. A mixer control
  goes by what its column is called now.
- **Order.** Numbered areas, then pins in the order added, then the dashed selection chips, so a pin never moves when
  the selection chip comes and goes. The sent "With:" line and the message's block follow the same order.
- **Keys.** Shift+Tab from the request field goes to the first chip while there is one (Up steps back to the chips too);
  Left and Right walk them, Backspace or Delete takes one off and the keys move to the next.
- **Pinned and selected** shows the pinned chip alone; a live part naming several things keeps the rest
  (`withoutKeys`). A thing unpinned while selected shows no selection chip until it is selected afresh.
- **Lifetime.** A pin stays through sends until its x, Backspace, a new or restored chat, or another project. Settings >
  AI "Keep added context after sending" (on by default, `kKeepAddedContextSettingKey`, also in the command palette,
  read at each send) makes them leave with each message instead. Pins are saved with neither the project nor the history.
- **Sent once.** A message snapshots the pins it went with; Try again, Recalculate and a resend send those same
  things, whatever is pinned by then, each as the project words it now and without the ones deleted since
  (`ChatPins::asOfNow`). Points, automation and sections have no id and keep their words. A pinned whole
  project makes a message an edit request only when it is not a question.
- **Ask about one part.** "Ask Synthy about this" ends the right-click menu of a clip, a bar range, a track row, a
  card, a knob or other control (on a card, in the mixer, on the transport bar and on a macro's face), a mixer strip
  and a piano-roll note. One shared item (`UI/Assistant/AskSynthyMenu.h`; the app wires its one handler, so a build
  with no panel shows no item) shows the Ask About Selection key. A part with a selection (clip, track, strip with
  tracks, note, card) first joins the selection unless it is in one already, then the selected things of that kind are
  pinned. A control (`Kind::pinned`, block head `About: `) has no selection and is pinned by its own item. Opt+Cmd+A
  with the keys on a card knob or a mixer control pins that control the same way (`focusedControlPin` reads the focus
  before the panel takes it), and a second press takes that one chip off, also from the request field, where the first
  press left the keys. The piano roll's note menu also opens from the keyboard (Shift+F10 on the focused note).
- **Timeline clip drag.** A clip dragged over the request field lights it (`asksynthy::clipDrag`); releasing pins the
  dragged clips and moves nothing (no undo step).
- **Pointer and keys** on a clip's, track's or card's pin light it in the project, as a [name in a reply](chat-component.md#names-in-replies)
  does.

Tests: `Tests/UI/Assistant/AIChatComponent/AIChatComponentPinTests.cpp`; scenarios `ai-pinned-context.yaml`,
`ai-pinned-context-leave.yaml`.
