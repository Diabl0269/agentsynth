#pragma once

#include "UI/Assistant/AIChatComponent/SelectionContext.h"

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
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
                                              const synth::TimelineDoc& doc, const synth::TempoMapData* meter);

/** Every card of the patch by the name the AI panel gives it (its title, numbered "Filter 1", "Filter 2" when two cards
 *  share one), as (node uid, name) in graph order. The selection chips, the edit-plan rows and the links in a reply's
 * text all name a card this way. */
std::vector<std::pair<juce::uint32, juce::String>> cardNamesOf(GraphEditor& graph);

/** The cards a request shows the model in full: the canvas selection, and every card the message was sent about, so
 *  a pinned card that is no longer selected is not left in a track's one-line summary. A pinned track or clip stands
 *  for the modules it plays. */
std::vector<juce::AudioProcessorGraph::NodeID> aiScopeNodes(GraphEditor& graph, synth::AIChatComponent& chat,
                                                            const synth::TimelineDoc& doc);

/** The parts of the app the chat's pins are read from. */
struct AISelectionSources {
    GraphEditor& graph;
    synth::ui::TimelinePanelComponent& timeline;
    const synth::TimelineDoc& doc;
    std::function<const synth::TempoMapData*()> meter;    ///< the song's bar lines
    std::function<void(const juce::String&)> notify = {}; ///< a short notice to the user
};

/** Wires the "Ask Synthy about this" menu item (UI/Assistant/AskSynthyMenu.h): picking it runs `openPanel`, then pins
 *  what was asked about in `chat`; the item shows the ask-about-selection key `chat` names. Also gives the chat's pins
 *  their current names, their pick from the + menu and their light in the project. */
void wireAskSynthyMenu(synth::AIChatComponent& chat, const ShortcutManager& shortcuts, AISelectionSources from,
                       std::function<void()> openPanel);

/** Wires what the + menu offers from the app (MainComponentAISelection.cpp): the factory presets with the modules
 *  each holds, the favourite sounds and a sound search from `sidebar` (null while it is not built), and
 * `openSoundBrowser` for "Browse sounds...". */
void wireAIContextSources(synth::AIChatComponent& chat, std::function<synth::ui::LibrarySidebarViews*()> sidebar,
                          std::function<void()> openSoundBrowser);

/** The control the keyboard focus is on (a card's knob, a mixer strip's fader) as a pin: "<control> on <owner>", the
 *  words the last-touched control's chip has, under its ControlRef id; none when focus is on no control. Read before
 *  the AI panel opens, which takes the focus. */
std::optional<synth::selectionctx::Part> focusedControlPin();

/** The ask-about-selection key from outside the AI panel: `control` is focusedControlPin() as read before the panel
 *  opened, `panelWasOpen` false (the key opened it) always adds. */
void toggleAISelectionContext(synth::AIChatComponent& chat, const std::optional<synth::selectionctx::Part>& control,
                              bool panelWasOpen);
