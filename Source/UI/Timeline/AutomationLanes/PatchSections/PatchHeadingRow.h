#pragma once

#include "UI/Timeline/AutomationLanes/TrackFoldArrow.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

struct PatchSection;

// A voice heading inside the Patch section: fold arrow, name, module count (the tooltip lists the chain) and lane
// count. It holds no clips, mute, solo or colour, and is not draggable. A keyboard stop like a lane header: Up/Down
// walk the rows, Return and A fold it (Space is the transport's). Message thread only.
class PatchHeadingRow
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kHeight = 24; // px, not zoom-scaled
    static constexpr int kIndent = 8;

    PatchHeadingRow();

    void setSection(const PatchSection& section, int laneCount, bool expanded);
    bool isExpanded() const noexcept { return arrow_.isExpanded(); }
    TrackFoldArrow& getFoldArrow() noexcept { return arrow_; }
    const juce::String& getShownName() const noexcept { return name_; }

    std::function<void()> onToggle;
    std::function<void(int direction)> onFocusMoveRequested;
    std::function<void()> onKeyboardFocused;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    TrackFoldArrow arrow_;
    juce::String name_;
    int moduleCount_ = 0;
    int laneCount_ = 0;
};

} // namespace synth::ui
