#pragma once

// AskSynthyMenu: the "Ask Synthy about this" item every right-click menu of a part of the project shares (a clip, a
// track, a card, a knob, a mixer strip, a piano-roll note). Picking it opens the AI panel with that part as a chip
// above the message field (docs/ai/chat-component.md#selection-as-context). The app wires the one handler; with none (a
// headless build, a test that built no app) the item is not added, as MIDI Learn's is not.

#include "UI/Assistant/AIChatComponent/SelectionContext.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth::ui::asksynthy {

/** What to ask about, each thing to stay pinned in the chat (ChatPins.h): the selected things of one kind (the app
 *  reads them), or a `control` named here. */
struct Request {
    std::optional<selectionctx::Kind> selected;
    std::optional<selectionctx::Part> control;
};

/** Opens the AI panel and shows the request as chips. Null removes the item from every menu and drops the clip
 *  drag handler. Message thread only. */
void setHandler(std::function<void(const Request&)> handler);
/** The ask-about-selection key as the item shows it, read when a menu is built so a rebound key shows at once. */
void setKeyTextProvider(std::function<juce::String()> provider);
/** True while a handler is set. */
bool isWired();

/** Appends a separator and "Ask Synthy about this". Picking it first runs `selectFirst` (the clicked part joins the
 *  selection unless it is already in one) and then pins the selected things of `kind`: the clicked one, or all of
 *  those it is one of. A no-op with no handler. */
void appendItem(juce::PopupMenu& menu, selectionctx::Kind kind, std::function<void()> selectFirst);

/** Appends a separator and "Ask Synthy about this" for one control: picking it pins "<control> on <owner>"
 *  (just the control when `ownerName` is empty) under `id` (ControlRef::id()'s form). A no-op with no handler. */
void appendControlItem(juce::PopupMenu& menu, const juce::String& controlName, const juce::String& ownerName,
                       const juce::String& id = {});

/** Asks as the item does; the ask-about-selection key calls it with the control that had the keys pinned. */
void ask(const Request& request);

/** A timeline clip drag asks this whether the pointer is over the chat's field (`screen`; none: the drag ended or was
 *  abandoned), which lights the field. True there; with `release` the dragged clips are pinned in the chat and the
 *  caller moves nothing. Null when the app wired none. */
void setClipDragHandler(std::function<bool(std::optional<juce::Point<int>> screen, bool release)> handler);
bool clipDrag(std::optional<juce::Point<int>> screen, bool release);

/** The words a control's chip names: "<control> on <owner>". */
juce::String controlLabel(const juce::String& controlName, const juce::String& ownerName);

} // namespace synth::ui::asksynthy
