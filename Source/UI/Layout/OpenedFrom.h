#pragma once

// OpenedFrom.h -- what a popover or window was opened from. Its content is its own top-level window, so the parent
// chain of a control in it ends there; this lets a reader go on to the card or strip that opened it.

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

namespace detail {
struct OpenerLink final : juce::ReferenceCountedObject {
    explicit OpenerLink(juce::Component* from)
        : opener(from) {}
    juce::Component::SafePointer<juce::Component> opener;
};
inline const juce::Identifier& openerProperty() {
    static const juce::Identifier id("openedFrom");
    return id;
}
} // namespace detail

/** Marks `content` (what a popover or window holds) as opened from `opener`, the control, card or strip it belongs to;
 *  null leaves it unmarked. The opener may go first. */
inline void setOpenedFrom(juce::Component& content, juce::Component* opener) {
    if (opener != nullptr)
        content.getProperties().set(detail::openerProperty(), juce::var(new detail::OpenerLink(opener)));
}

/** What `content` was opened from; null when it is unmarked or its opener is gone. */
inline juce::Component* openedFrom(const juce::Component& content) {
    const auto* found = content.getProperties().getVarPointer(detail::openerProperty());
    const auto* link = found != nullptr ? dynamic_cast<const detail::OpenerLink*>(found->getObject()) : nullptr;
    return link != nullptr ? link->opener.getComponent() : nullptr;
}

/** What the popover or window that holds `inside` was opened from; null outside one. */
inline juce::Component* openerAround(const juce::Component& inside) {
    for (const auto* c = &inside; c != nullptr; c = c->getParentComponent())
        if (auto* opener = openedFrom(*c))
            return opener;
    return nullptr;
}

} // namespace synth::ui
