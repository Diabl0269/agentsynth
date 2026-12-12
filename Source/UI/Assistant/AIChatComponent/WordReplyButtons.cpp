#include "WordReplyButtons.h"
#include "UI/Layout/IconButton.h"

namespace synth {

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
    return std::make_unique<synth::ui::IconButton>("Remove this reply", synth::theme::Glyph::Close);
}

} // namespace synth
