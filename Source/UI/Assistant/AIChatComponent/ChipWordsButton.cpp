#include "ChipWordsButton.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth {

using synth::theme::AppLookAndFeel;

namespace {
int commonStart(const juce::String& a, const juce::String& b) {
    auto pa = a.getCharPointer(), pb = b.getCharPointer();
    int n = 0;
    while (!pa.isEmpty() && !pb.isEmpty() && pa.getAndAdvance() == pb.getAndAdvance())
        ++n;
    return n;
}
} // namespace

void ChipWordsButton::setWords(const juce::String& text, int chipWidth) {
    now_ = {text, chipWidth, 1.0f};
    old_.clear();
    progress_ = 1.0f;
    setButtonText(text);
    repaint();
}

bool ChipWordsButton::changeWords(const juce::String& text, int chipWidth) {
    if (now_.text.isEmpty()) {
        setWords(text, chipWidth);
        return false;
    }
    fromStart_ = drawnStart();
    now_.alpha = incoming();
    for (auto& words : old_)
        words.alpha *= 1.0f - progress_;
    if (text != now_.text) {
        old_.push_back(now_);
        now_ = {text, chipWidth, 0.0f};
        // Back to words still fading out: they return from where they are.
        for (const auto& words : old_)
            if (words.text == text)
                now_.alpha = words.alpha;
    }
    now_.width = chipWidth;
    std::erase_if(old_, [&](const Words& words) { return words.alpha <= 0.0f || words.text == text; });
    progress_ = 0.0f;
    setButtonText(text);
    repaint();
    return !old_.empty() || now_.alpha < 1.0f;
}

void ChipWordsButton::setWordsProgress(float progress) {
    if (progress == progress_)
        return;
    progress_ = progress;
    repaint();
}

// Exactly what the look and feel's drawFittedText lays out for a chip of that width, so landing moves nothing.
juce::GlyphArrangement ChipWordsButton::layOut(const Words& words) const {
    auto& self = const_cast<ChipWordsButton&>(*this); // getTextButtonFont only reads it
    const auto area = AppLookAndFeel::textButtonLabelArea(*this, words.width).toFloat();
    juce::GlyphArrangement glyphs;
    glyphs.addFittedText(self.getLookAndFeel().getTextButtonFont(self, getHeight()), words.text, area.getX(),
                         area.getY(), area.getWidth(), area.getHeight(), juce::Justification::centred, 1);
    return glyphs;
}

float ChipWordsButton::startOf(const Words& words) const { return layOut(words).getBoundingBox(0, -1, true).getX(); }

float ChipWordsButton::drawnStart() const {
    const float target = startOf(now_);
    if (progress_ >= 1.0f || synth::ui::prefersReducedMotion())
        return target;
    return fromStart_ + (target - fromStart_) * progress_;
}

void ChipWordsButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    if (progress_ >= 1.0f || now_.text.isEmpty()) {
        juce::TextButton::paintButton(g, highlighted, down);
        return;
    }
    getLookAndFeel().drawButtonBackground(
        g, *this, findColour(getToggleState() ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId),
        highlighted, down);

    const juce::Graphics::ScopedSaveState saved(g);
    g.reduceClipRegion(AppLookAndFeel::textButtonLabelArea(*this));
    const auto ink = AppLookAndFeel::textButtonInk(*this);
    const float start = drawnStart();
    // Nothing slides under Reduce Motion: words that begin elsewhere fade where they were.
    const float oldStart = synth::ui::prefersReducedMotion() ? fromStart_ : start;
    const bool aligned = std::abs(oldStart - start) < 0.5f;
    int held = aligned ? now_.text.length() : 0;
    for (const auto& words : old_)
        held = juce::jmin(held, commonStart(words.text, now_.text));

    const auto draw = [&](const Words& words, float at, float alpha) {
        auto glyphs = layOut(words);
        glyphs.moveRangeOfGlyphs(0, -1, at - glyphs.getBoundingBox(0, -1, true).getX(), 0.0f);
        // One glyph a character, or the shared start cannot be told apart from the rest.
        const int keep = glyphs.getNumGlyphs() == words.text.length() ? held : 0;
        if (&words == &now_ && keep > 0) {
            auto shared = glyphs;
            shared.removeRangeOfGlyphs(keep, -1);
            g.setColour(ink);
            shared.draw(g);
        }
        glyphs.removeRangeOfGlyphs(0, keep);
        g.setColour(ink.withMultipliedAlpha(alpha));
        glyphs.draw(g);
    };
    for (const auto& words : old_)
        draw(words, oldStart, words.alpha * (1.0f - progress_));
    draw(now_, start, incoming());
}

float ChipWordsButton::strengthForTesting(const juce::String& text) const {
    if (text == now_.text)
        return incoming();
    for (const auto& words : old_)
        if (words.text == text)
            return words.alpha * (1.0f - progress_);
    return 0.0f;
}

} // namespace synth
