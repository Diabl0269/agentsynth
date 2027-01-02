#pragma once

// The panel of the dot on a closed card tab (or a Drum Kit pad tile): "String: 3 modulations", then one group per knob
// under it, each the knob panel's rows (ModDotSourcesPage::useAsGroup) under a heading that brings the knob back. It
// follows the graph, scrolls past the room on screen and closes with the last row. docs/layout/cables.md.

#include "ModDotSourcesPage.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

class GraphEditor;
class ModuleComponent;

namespace synth::ui {

class ModDotController;
class SnapshotsCard;

class ModDotTabPanel final
    : public juce::Component
    , private juce::Timer
    , private juce::FocusChangeListener {
public:
    static constexpr int kWidth = ModDotPage::kWidth;
    static constexpr int kTitleHeight = 30;
    static constexpr int kBottomPadding = 6;

    /** `slot` is the tab's or tile's (ModuleComponent::parkedCableSlot); `anchor` the dot's button. */
    ModDotTabPanel(GraphEditor& editor, ModDotController& controller, juce::AudioProcessorGraph::NodeID card, int slot,
                   juce::Component& anchor);
    ~ModDotTabPanel() override;

    juce::AudioProcessorGraph::NodeID card() const noexcept { return card_; }
    int slot() const noexcept { return slot_; }
    bool isEmpty() const noexcept { return groups_.empty(); }
    /** The editor's tick: rows follow the graph; closes the panel when nothing is left to list. */
    void syncFromGraph();
    /** The tallest the panel may be (the room on screen); the groups scroll past it. */
    void setMaxHeight(int height);
    void dismiss();
    std::function<void()> onDismiss;
    /** The controller is going away before this panel is deleted. */
    void orphan() noexcept { controller_ = nullptr; }

    juce::String titleText() const;
    int groupCount() const noexcept { return (int)groups_.size(); }
    ModDotSourcesPage* groupAt(int index) const { return groups_[(size_t)index].page.get(); }
    juce::Viewport& viewport() noexcept { return viewport_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void parentHierarchyChanged() override;

private:
    struct Group {
        int channel = 0;
        std::unique_ptr<ModDotSourcesPage> page;
    };

    ModuleComponent* cardComponent() const;
    SnapshotsCard* macroSnapshots() const; // a folded macro's, whose Snapshots button parks its cables
    std::vector<int> parkedChannels() const;
    void addGroups(const std::vector<int>& channels);
    void openKnob(int channel);
    void step(const ModDotSourcesPage& from, int direction);
    void layoutGroups();
    void focusFirstRow();
    void timerCallback() override;
    void globalFocusChanged(juce::Component* focused) override;

    GraphEditor& editor_;
    ModDotController* controller_;
    juce::AudioProcessorGraph::NodeID card_;
    int slot_;
    juce::String name_;
    juce::Component::SafePointer<juce::Component> anchor_;
    juce::Component::SafePointer<juce::Component> fallbackFocus_; // the strip or grid, once the dot is gone
    juce::Component::SafePointer<juce::Component> returnFocus_;   // the knob a heading opened
    juce::Viewport viewport_;
    juce::Component column_;
    std::vector<Group> groups_;
    int maxHeight_ = 0;
    int focusTries_ = 0;
};

} // namespace synth::ui
