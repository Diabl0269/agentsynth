#include "UI/Assistant/PartLitWash.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

// Concern: the lit look of a part named in a reply -- one fill and outline in the accent, faded in and out.

namespace {
constexpr float kFillAlpha = 0.16f;
constexpr float kOutline = 2.0f;
constexpr float kCorner = 6.0f;
} // namespace

PartLitWash::PartLitWash() {
    setInterceptsMouseClicks(false, false);
    setComponentID("partLitWash");
    setTitle("Part lit by a name in the reply");
    setVisible(false);
}

void PartLitWash::lightUp(juce::Rectangle<int> area, const juce::String& name) {
    if (area.isEmpty()) { // off screen: nothing is drawn, and the view never moves for a hover
        fade_.setShown(false);
        lit_ = {};
        return;
    }
    lit_ = name;
    setBounds(area);
    toFront(false);
    fade_.setShown(true);
    repaint();
}

void PartLitWash::lightOff(const juce::String& name) {
    if (lit_ != name)
        return;
    lit_ = {};
    fade_.setShown(false);
}

void PartLitWash::paint(juce::Graphics& g) {
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    const auto box = getLocalBounds().toFloat().reduced(kOutline * 0.5f);
    g.setColour(accent.withAlpha(kFillAlpha));
    g.fillRoundedRectangle(box, kCorner);
    g.setColour(accent);
    g.drawRoundedRectangle(box, kCorner, kOutline);
}

} // namespace synth::ui
