#pragma once

// PadTargetMark.h (docs/modules/drum-kit.md#instrument-pads): the ring a Drum Kit draws around the card an instrument
// pad plays while that pad is pointed at or picked by key, so the link the pad keeps without a cable shows on the
// canvas. It sits on the canvas over the card, takes no clicks and is not in the accessibility tree.

#include "UI/Layout/FadeVisibility.h"
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class PadTargetMark : public juce::Component {
public:
    /** The room round the card's body: the glow spreads about 4 px out, and the rest keeps its edge unclipped. */
    static constexpr int kOutset = 5;

    PadTargetMark();
    ~PadTargetMark() override;

    /** Fades in around `card` (a module card or a folded macro's card), or fades out with null. */
    void markCard(juce::Component* card);
    bool isShownForTest() const { return fade_.isShown(); }
    float fadeProgressForTest() const { return fade_.progress(); }

    void paint(juce::Graphics& g) override;

private:
    FadeVisibility fade_{this};
};

/** Two marks that hand over to each other: pointing from one pad to another whose instrument is elsewhere fades the
 *  old ring out while the new one fades in, never moving a ring across the canvas. */
class PadTargetMarks {
public:
    /** Marks `card` (null clears). The same card again changes nothing. */
    void markCard(juce::Component* card);
    /** The card marked now, or null. */
    juce::Component* marked() const { return marked_.getComponent(); }
    const PadTargetMark& mark(size_t i) const { return *marks_[i]; }

private:
    std::array<std::unique_ptr<PadTargetMark>, 2> marks_{std::make_unique<PadTargetMark>(),
                                                         std::make_unique<PadTargetMark>()};
    size_t live_ = 0;
    juce::Component::SafePointer<juce::Component> marked_;
};

} // namespace synth::ui
