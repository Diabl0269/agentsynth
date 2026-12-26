#include "WordReplyButtons.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/IconButton.h"

namespace synth {

namespace {
// Every chip family's x: quiet at rest, and on hover or keyboard focus a round wash behind a bright glyph.
class ChipRemoveButton : public synth::ui::IconButton {
public:
    ChipRemoveButton()
        : IconButton("Remove this reply", synth::theme::Glyph::Close, Style::Round) {
        setOnTone(OnTone::Plain); // lit by its chip: the glyph brightens, with no wash of its own
    }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        const bool keyed = forceFocusRingForTest || (hasKeyboardFocus(false) && synth::ui::focusMarksShown());
        IconButton::paintButton(g, highlighted || keyed, down);
    }
};
} // namespace

juce::Rectangle<int> chipRemoveBounds(juce::Rectangle<int> chip) {
    return chip.removeFromRight(chip.getHeight()).withSizeKeepingCentre(kChipRemoveSize, kChipRemoveSize);
}

void setChipRemoveLit(juce::Button& remove, bool lit) { remove.setToggleState(lit, juce::dontSendNotification); }

void paintWordReplyNote(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) {
    synth::theme::paintGlyph(g, synth::theme::Glyph::Note, area, colour);
}

std::unique_ptr<juce::Button> makeWordReplyButton(WordReplyButtonKind kind) {
    switch (kind) {
    case WordReplyButtonKind::Add:
        return std::make_unique<synth::ui::IconButton>("Add to message", synth::theme::Glyph::ReplyAdd);
    case WordReplyButtonKind::Send:
        return std::make_unique<synth::ui::IconButton>("Send now", synth::theme::Glyph::Send);
    case WordReplyButtonKind::Remove:
        break;
    }
    return std::make_unique<ChipRemoveButton>();
}

} // namespace synth
