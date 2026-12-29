#include "SelectionSentLine.h"
#include "UI/Assistant/ChatPalette.h"

namespace synth {

// Concern: the sent message's selection line; the bubble places it where the reply quote line goes.

namespace {
// The selection chips' dashed square, smaller, in the line's own muted colour.
void paintMarquee(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) {
    juce::Path square;
    square.addRoundedRectangle(area.reduced(1.5f), 1.5f);
    juce::Path dashed;
    const float dashes[] = {2.0f, 1.5f};
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, square, dashes, 2);
    g.setColour(colour);
    g.fillPath(dashed);
}
} // namespace

SelectionSentLine::SelectionSentLine(const selectionctx::Snapshot& sent)
    : text_("With: " + selectionctx::sentLine(sent)) {
    setComponentID("aiSelectionSentLine");
    setInterceptsMouseClicks(false, false);
    setTitle("Sent " + text_.replaceSection(0, 1, "w"));
}

void SelectionSentLine::paint(juce::Graphics& g) {
    constexpr int kGlyph = 12;
    const auto colour = synth::ui::chatPaletteFor(*this).mutedText;
    auto b = getLocalBounds();
    paintMarquee(g, b.removeFromLeft(kGlyph).toFloat().withSizeKeepingCentre((float)kGlyph, (float)kGlyph), colour);
    b.removeFromLeft(4);
    g.setColour(colour);
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText(text_, b, juce::Justification::centredLeft, true); // cut with an ellipsis, never squeezed
}

} // namespace synth
