#pragma once

// DrawPenRow.h -- the "Draw or type" box's tools in a row: Select, then the seven pens. One Tab stop: the arrows move
// the choice, and the tool keys (ShapeToolKeys) pick from anywhere but a text field.
#include "BoxIconButton.h"
#include "UI/ModuleViews/ShapeEditor/ShapeToolKeys.h"
#include <vector>

namespace synth::ui {

class DrawPenRow final : public juce::Component {
public:
    DrawPenRow();

    /** Fired when the user picks a tool, never by setTool(). */
    std::function<void(ShapeTool)> onPick;
    void setTool(ShapeTool tool);
    ShapeTool getTool() const noexcept { return tool_; }
    /** Where the bindings are read from; the tooltips then name them. */
    void setKeysAnchor(juce::Component* anchor);
    /** Picks the tool `key` is bound to; false for any other key and while a text field has the keys. */
    bool pickFromKey(const juce::KeyPress& key);
    BoxIconButton& getButton(ShapeTool tool);

    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    struct Entry {
        ShapeTool tool;
        std::unique_ptr<BoxIconButton> button;
    };
    void pick(size_t index, bool takeFocus);
    size_t indexOf(ShapeTool tool) const;

    std::vector<Entry> entries_;
    ShapeTool tool_;
    ShapeToolKeys keys_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrawPenRow)
};

} // namespace synth::ui
