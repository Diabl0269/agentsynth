#include "MixerStripText.h"
#include "UI/Theme/ReadableText.h"

namespace synth::ui {

juce::Colour readableOnStrip(const juce::Component& part, juce::Colour text) {
    for (auto* p = part.getParentComponent(); p != nullptr; p = p->getParentComponent())
        if (const auto* backdrop = dynamic_cast<const StripBackdrop*>(p))
            return synth::theme::nudgeToReadable(text, backdrop->backdropFills());
    return text;
}

juce::Colour readableOnStrip(const juce::Component& part, juce::Colour text, juce::Colour wash) {
    for (auto* p = part.getParentComponent(); p != nullptr; p = p->getParentComponent())
        if (const auto* backdrop = dynamic_cast<const StripBackdrop*>(p)) {
            auto fills = backdrop->backdropFills();
            for (auto& fill : fills)
                fill = fill.overlaidWith(wash);
            return synth::theme::nudgeToReadable(text, fills);
        }
    return text;
}

} // namespace synth::ui
