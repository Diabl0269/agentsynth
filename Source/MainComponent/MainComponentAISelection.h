#pragma once

#include "UI/Assistant/AIChatComponent/SelectionContext.h"

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <utility>
#include <vector>

class GraphEditor;
class ShortcutManager;
namespace synth {
class AIChatComponent;
class TimelineDoc;
namespace ui {
class LibrarySidebarViews;
class TimelinePanelComponent;
} // namespace ui
} // namespace synth

/** What is selected in the project now, as the AI panel's selection chips name it: the canvas cards (by the titles
 * their cards show, numbered when two share one), the timeline clips, a bar range, the tracks (only when no clip or
 * range is selected: those lines name their tracks already) and the piano roll's selected notes. Message thread only.
 */
synth::selectionctx::Snapshot readAISelection(GraphEditor& graph, synth::ui::TimelinePanelComponent& timeline,
                                              const synth::TimelineDoc& doc, double beatsPerBar);

/** Every card of the patch by the name the AI panel gives it (its title, numbered "Filter 1", "Filter 2" when two cards
 *  share one), as (node uid, name) in graph order. The selection chips, the edit-plan rows and the links in a reply's
 * text all name a card this way. */
std::vector<std::pair<juce::uint32, juce::String>> cardNamesOf(GraphEditor& graph);

/** Wires the "Ask Synthy about this" menu item (UI/Assistant/AskSynthyMenu.h): picking it runs `openPanel`, then shows
 *  the request as chips in `chat`; the item shows the ask-about-selection key `chat` names. */
void wireAskSynthyMenu(synth::AIChatComponent& chat, const ShortcutManager& shortcuts, std::function<void()> openPanel);

/** Wires what the + menu offers from the app (MainComponentAISelection.cpp): the factory presets with the modules
 *  each holds, the favourite sounds and a sound search from `sidebar` (null while it is not built), and
 * `openSoundBrowser` for "Browse sounds...". */
void wireAIContextSources(synth::AIChatComponent& chat, std::function<synth::ui::LibrarySidebarViews*()> sidebar,
                          std::function<void()> openSoundBrowser);

/** The control the keyboard focus is on, as "<control> on <owner>" (a card's knob, a mixer strip's fader; the same
 *  words the last-touched control's chip has); empty when
 *  focus is on none. Read before the AI panel opens, which takes the focus. */
juce::String focusedControlLabel();

/** The ask-about-selection key from outside the AI panel: `control` is focusedControlLabel() as read before the panel
 *  opened, `panelWasOpen` false (the key opened it) always adds. */
void toggleAISelectionContext(synth::AIChatComponent& chat, const juce::String& control, bool panelWasOpen);
