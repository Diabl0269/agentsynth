#pragma once

// PlainTextButtons.h -- the walk behind the guard for the sibling-gap kind "a button on a toolbar that is not a
// ToolbarButton". The Timeline's transport row and the Mixer's toolbar are built of ToolbarButtons, which carry the
// bar's chip, icon, caption, "Show button labels" behaviour, hover tween and focus ring. A plain juce::TextButton in
// either bar misses all of that (the clip sizing control was one, with a text-only look and a width of its own), so
// the walk fails on any visible TextButton outside a short allow-list of controls that are deliberately not toolbar
// buttons.
#include <juce_gui_basics/juce_gui_basics.h>
#include <typeinfo>
#include <vector>

namespace synth::test::toolbar_bars {

// Controls that sit in a bar but are not toolbar buttons, with the reason each stays a TextButton.
struct Allowed {
    const char* typeName; // part of typeid(...).name()
    const char* reason;
};
inline const std::vector<Allowed> kAllowed = {};

inline bool isAllowed(const juce::Component& c) {
    const juce::String type(typeid(c).name());
    for (const auto& allowed : kAllowed)
        if (type.contains(allowed.typeName))
            return true;
    return false;
}

inline juce::String describe(const juce::Component& c) {
    return juce::String(typeid(c).name()) + " \"" + c.getComponentID() + "\" " + c.getTitle() + " " +
           c.getBounds().toString();
}

// Every visible TextButton under `root` (at any depth) whose bounds sit inside `area` (root's own coordinates).
inline void collectTextButtons(juce::Component& root, juce::Rectangle<int> area, std::vector<juce::Component*>& found) {
    for (auto* child : root.getChildren()) {
        if (!child->isVisible())
            continue;
        if (dynamic_cast<juce::TextButton*>(child) != nullptr && area.contains(child->getBounds().getCentre()))
            found.push_back(child);
        collectTextButtons(*child, area.translated(-child->getX(), -child->getY()), found);
    }
}

} // namespace synth::test::toolbar_bars
