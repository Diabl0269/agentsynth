// Concern: the timeline bar's joined edit-tool strip: its cells, its ground and its dividers.
#include "EditToolStrip.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/ToolIcons.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kEditToolRadioGroupId = 4300;
constexpr int kDividerInset = 5; // from the strip's top and bottom edge
} // namespace

// The strip never takes the mouse itself (a press between two cells is a press on neither), and no cell ever takes
// keyboard focus: Cut and Copy go to whatever holds real focus, so picking a tool must not move it out of the clip
// lanes. Two calls per cell: one keeps it out of the Tab order, the other stops the click taking focus.
EditToolStrip::EditToolStrip() {
    setComponentID("timelineToolStrip");
    setWantsKeyboardFocus(false);
    setInterceptsMouseClicks(false, true);
    for (int i = 0; i < kNumCells; ++i) {
        const auto tool = kAllEditTools[(std::size_t)i];
        const auto title = juce::String(editToolName(tool)) + " Tool";
        std::unique_ptr<ToolbarButton> button;
        if (tool == EditTool::Draw) {
            auto pen = std::make_unique<DrawPenButton>(title);
            pen_ = pen.get();
            button = std::move(pen);
        } else {
            button = std::make_unique<ToolbarButton>(title);
            button->setLabel(title, false);
            button->setLook(ToolbarButtonLook::Neutral);
            button->setLayout(ToolbarButtonLayout::Inline);
            // The glyph the tool's cursor is rendered from, so button and cursor never disagree.
            button->setIcon(iconForTool(tool), ToolbarGroup::Edit);
        }
        button->setStripCell(true, i < kNumCells - 1);
        button->setConnectedEdges((i > 0 ? juce::Button::ConnectedOnLeft : 0) |
                                  (i < kNumCells - 1 ? juce::Button::ConnectedOnRight : 0));
        button->setComponentID("timelineTool" + juce::String(editToolName(tool)));
        button->setClickingTogglesState(true);
        button->setRadioGroupId(kEditToolRadioGroupId);
        button->setWantsKeyboardFocus(false);
        button->setMouseClickGrabsKeyboardFocus(false);
        button->onClick = [this, tool] {
            if (onToolPicked)
                onToolPicked(tool);
        };
        button->onStateFrame = [this, i] {
            repaint(getDividerBounds(i - 1));
            repaint(getDividerBounds(i));
        };
        addAndMakeVisible(*button);
        buttons_[(std::size_t)tool] = std::move(button);
    }
    showActive(EditTool::Select);
}

EditToolStrip::~EditToolStrip() = default;

void EditToolStrip::showActive(EditTool tool) {
    for (const auto candidate : kAllEditTools)
        getButton(candidate).setToggleState(candidate == tool, juce::dontSendNotification);
}

juce::Rectangle<int> EditToolStrip::getGroundBounds() const {
    const int height = (int)neutralChipSpec(ToolbarButtonLayout::Inline).height;
    return {0, (getHeight() - height) / 2, kWidth, height};
}

// Empty before the first cell and after the last one: there is no divider there.
juce::Rectangle<int> EditToolStrip::getDividerBounds(int index) const {
    if (index < 0 || index >= kNumCells - 1)
        return {};
    const auto ground = getGroundBounds().reduced(0, kDividerInset);
    return {index * (kCellWidth + kDividerWidth) + kCellWidth, ground.getY(), kDividerWidth, ground.getHeight()};
}

float EditToolStrip::getDividerAmount(int index) const {
    if (index < 0 || index >= kNumCells - 1)
        return 0.0f;
    const auto activityOf = [this](int cell) { return getButton(kAllEditTools[(std::size_t)cell]).getActivity(); };
    return 1.0f - std::max(activityOf(index), activityOf(index + 1));
}

void EditToolStrip::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    for (const auto tool : kAllEditTools)
        getButton(tool).syncRing(); // the cells paint after this, and the dividers follow their rings
    g.setColour(neutralGround(theme));
    g.fillRoundedRectangle(getGroundBounds().toFloat(), neutralChipSpec(ToolbarButtonLayout::Inline).radius);
    for (int i = 0; i < kNumCells - 1; ++i) {
        g.setColour(neutralDivider(theme).withMultipliedAlpha(getDividerAmount(i)));
        g.fillRect(getDividerBounds(i));
    }
}

void EditToolStrip::resized() {
    for (int i = 0; i < kNumCells; ++i) {
        const int divider = i < kNumCells - 1 ? kDividerWidth : 0;
        getButton(kAllEditTools[(std::size_t)i])
            .setBounds(i * (kCellWidth + kDividerWidth), 0, kCellWidth + divider, getHeight());
    }
}

} // namespace synth::ui
