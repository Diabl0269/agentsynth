#pragma once

// ShapeToolKeys.h -- the shape window's tool keys: 1 Select, 2..8 the seven Draw pens (rebindable, ShortcutCategory
// ShapeEditor). They are the window's own: the timeline's tool digits are never reached from it.
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShape.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

class ShortcutManager;

namespace synth::ui {

/** A tool of the shape window: a Draw pen, or none (Select, the plain cursor). */
using ShapeTool = std::optional<DrawShape>;

class ShapeToolKeys {
public:
    /** The bindings are read through `anchor`, the card or panel the window was opened from, so a rebind follows.
     *  With no shortcut table reachable the default digits stand. */
    void setAnchor(juce::Component* anchor) { anchor_ = anchor; }
    juce::Component* getAnchor() const { return anchor_.getComponent(); }
    void setShortcutsForTest(const ShortcutManager* shortcuts) { override_ = shortcuts; }

    /** The tool `key` picks, or nothing when it is not a tool key. */
    std::optional<ShapeTool> toolFor(const juce::KeyPress& key) const;
    bool isKeyFor(ShapeTool tool, const juce::KeyPress& key) const;
    /** The bound key's display text; empty when the action has no key. */
    juce::String hint(ShapeTool tool) const;

    static juce::String actionId(ShapeTool tool);
    static juce::KeyPress defaultKey(ShapeTool tool);

private:
    const ShortcutManager* shortcuts() const;

    juce::Component::SafePointer<juce::Component> anchor_;
    const ShortcutManager* override_ = nullptr;
};

} // namespace synth::ui
