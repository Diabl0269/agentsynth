#pragma once

// PartLitWash: the soft accent wash that lights one part of the project (a card, a track row, a clip) while a name in
// Synthy's reply is hovered or has the keys. It is a child of the main window, always on top, takes no mouse, and fades
// in and out through the app's shared fade (FadeVisibility). docs/ai/chat-component.md#names-in-replies

#include "UI/Layout/FadeVisibility.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class PartLitWash : public juce::Component {
public:
    PartLitWash();

    /** Lights `area` (in the parent's coordinates) for the part called `name`; a part already lit moves the wash. */
    void lightUp(juce::Rectangle<int> area, const juce::String& name);
    /** Fades the wash out when it lights the part called `name`; another part's wash stays. */
    void lightOff(const juce::String& name);
    /** The part lit now, empty when none (a fade-out already counts as off). */
    const juce::String& litName() const noexcept { return lit_; }
    float progress() const { return fade_.progress(); }

    void paint(juce::Graphics& g) override;

private:
    FadeVisibility fade_{this};
    juce::String lit_;
};

} // namespace synth::ui
