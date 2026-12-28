#include "DrawPenRow.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeIcons.h"

namespace synth::ui {

namespace {

constexpr int kButtonWidth = 27;

juce::String explain(ShapeTool tool) {
    if (!tool)
        return "Move points and bend lines; double-click to add a point";
    switch (*tool) {
    case DrawShape::Free:
        return "Draw freely; it finds the corners itself";
    case DrawShape::Line:
        return "Drag a straight line";
    case DrawShape::Steps:
        return "Drag stairs that follow the mouse";
    default:
        return "Drag across to draw it; Option+drag up or down, or [ and ], sets the cycles";
    }
}

} // namespace

DrawPenRow::DrawPenRow() {
    setTitle("Tools");
    setComponentID("formulaPens");
    std::vector<ShapeTool> tools{std::nullopt};
    tools.insert(tools.end(), kWindowDrawShapes.begin(), kWindowDrawShapes.end());
    for (const auto tool : tools) {
        const juce::String name = tool ? drawShapeName(*tool) : "Select";
        auto button = std::make_unique<BoxIconButton>(
            name, tool ? drawShapeIconPath(*tool) : boxGlyphPath(BoxGlyph::select), 15.0f);
        button->setComponentID("formulaPen" + name);
        button->setRadioGroupId(1, juce::dontSendNotification);
        button->onClick = [this, index = entries_.size()] { pick(index, false); };
        addAndMakeVisible(*button);
        entries_.push_back({tool, std::move(button)});
    }
    setKeysAnchor(nullptr);
    setTool(std::nullopt);
}

void DrawPenRow::setKeysAnchor(juce::Component* anchor) {
    keys_.setAnchor(anchor);
    for (auto& entry : entries_)
        setButtonTooltip(*entry.button, formatShortcutHint(explain(entry.tool), keys_.hint(entry.tool)));
}

size_t DrawPenRow::indexOf(ShapeTool tool) const {
    for (size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].tool == tool)
            return i;
    return 0;
}

BoxIconButton& DrawPenRow::getButton(ShapeTool tool) { return *entries_[indexOf(tool)].button; }

void DrawPenRow::setTool(ShapeTool tool) {
    tool_ = tool;
    for (auto& entry : entries_) {
        entry.button->setToggleState(entry.tool == tool, juce::dontSendNotification);
        entry.button->setWantsKeyboardFocus(entry.tool == tool);
    }
}

void DrawPenRow::pick(size_t index, bool takeFocus) {
    const auto tool = entries_[index].tool;
    const bool changed = tool != tool_;
    setTool(tool);
    if (takeFocus)
        entries_[index].button->grabKeyboardFocus();
    if (changed && onPick)
        onPick(tool);
}

bool DrawPenRow::pickFromKey(const juce::KeyPress& key) {
    if (dynamic_cast<juce::TextInputTarget*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;
    const auto tool = keys_.toolFor(key);
    if (tool.has_value())
        pick(indexOf(*tool), false);
    return tool.has_value();
}

bool DrawPenRow::keyPressed(const juce::KeyPress& key) {
    const auto at = indexOf(tool_);
    const auto count = entries_.size();
    if (key == juce::KeyPress::leftKey)
        pick((at + count - 1) % count, true);
    else if (key == juce::KeyPress::rightKey)
        pick((at + 1) % count, true);
    else if (key == juce::KeyPress::homeKey)
        pick(0, true);
    else if (key == juce::KeyPress::endKey)
        pick(count - 1, true);
    else
        return false;
    return true;
}

// The buttons spread over the width, first and last flush with the row's ends.
void DrawPenRow::resized() {
    const int count = (int)entries_.size();
    const float step = juce::jmin(35.0f, (float)(getWidth() - kButtonWidth) / (float)(count - 1));
    for (int i = 0; i < count; ++i)
        entries_[(size_t)i].button->setBounds(juce::roundToInt(step * (float)i), 0, kButtonWidth, getHeight());
}

} // namespace synth::ui
