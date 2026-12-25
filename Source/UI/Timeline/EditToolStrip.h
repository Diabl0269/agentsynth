#pragma once

#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.h"
#include "UI/Timeline/EditTool.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

// The seven edit tools of the timeline bar, joined into one strip: one ground, flush cells and a hairline divider
// between two of them (docs/timeline/edit-tools.md#the-tool-strip). The cells are neutral ToolbarButtons in one radio
// group; the strip paints the ground and the dividers. A divider fades out by the strongest of lit, hover, press and
// ring on either side of it, so no fill, ring or glyph ever stands against a line. Message thread only.
class EditToolStrip : public juce::Component {
public:
    static constexpr int kCellWidth = 28;
    static constexpr int kDividerWidth = 1;
    static constexpr int kNumCells = (int)kAllEditTools.size();
    static constexpr int kWidth = kNumCells * kCellWidth + (kNumCells - 1) * kDividerWidth;

    EditToolStrip();
    ~EditToolStrip() override;

    /** A click (or a key ring press) on a tool. */
    std::function<void(EditTool)> onToolPicked;

    ToolbarButton& getButton(EditTool tool) const noexcept { return *buttons_[(std::size_t)tool]; }
    DrawPenButton& getPen() const noexcept { return *pen_; }
    /** Lights `tool` and puts the others out, with no callback. */
    void showActive(EditTool tool);

    /** The strip's painted ground, and the divider after cell `index` (0-based), in the strip's coordinates. */
    juce::Rectangle<int> getGroundBounds() const;
    juce::Rectangle<int> getDividerBounds(int index) const;
    /** 0..1: how much of that divider shows now. */
    float getDividerAmount(int index) const;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    std::array<std::unique_ptr<ToolbarButton>, kAllEditTools.size()> buttons_;
    DrawPenButton* pen_ = nullptr; // the Draw entry of buttons_

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditToolStrip)
};

} // namespace synth::ui
