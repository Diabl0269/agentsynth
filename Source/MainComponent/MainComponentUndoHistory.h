#pragma once

// MainComponentUndoHistory.h -- MainComponent's Undo History panel: built once, laid out at the right of the canvas
// (left of the AI panel), slid by the window's shared panel driver, refreshed on every undo-manager change
// (docs/layout/undo-history.md). Defined in MainComponentPanels.cpp.
#include <memory>

class MainComponent;
namespace juce {
class Component;
}

namespace synth::ui {
class UndoHistoryPanel;
}

struct MainComponentUndoHistory {
    explicit MainComponentUndoHistory(MainComponent& owner);
    ~MainComponentUndoHistory();

    /** Builds the panel; once, from the constructor, before the focus regions are registered. */
    static void install(MainComponent& mc);
    /** Shows or hides it ("Show Undo History"); opening hands the keys to its list, closing to the main view. */
    static void toggle(MainComponent& mc);
    static synth::ui::UndoHistoryPanel* panelOf(MainComponent& mc);
    /** The panel's close button, for the Cmd-hold key-cap bubble ("toggleUndoHistory"); null before install(). */
    static juce::Component* hintTarget(MainComponent& mc);

    MainComponent& mc;
    std::unique_ptr<synth::ui::UndoHistoryPanel> panel;
};
