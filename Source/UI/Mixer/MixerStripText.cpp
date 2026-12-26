#include "MixerStripText.h"
#include "UI/Theme/ReadableText.h"

namespace synth::ui {

juce::Colour readableOnStrip(const juce::Component& part, juce::Colour text) {
    for (auto* p = part.getParentComponent(); p != nullptr; p = p->getParentComponent())
        if (const auto* backdrop = dynamic_cast<const StripBackdrop*>(p))
            return synth::theme::nudgeToReadable(text, backdrop->backdropFills());
    return text;
}

} // namespace synth::ui
