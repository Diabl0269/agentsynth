#include "EQClashLabel.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr float kSidePad = 8.0f;
constexpr float kDotSize = 8.0f;
constexpr float kDotGap = 5.0f;
constexpr int kTipPadX = 8;
constexpr int kTipPadY = 6;
constexpr float kTipGap = 4.0f;

juce::Font labelFont() { return synth::theme::AppLookAndFeel::uiFont(11.0f).boldened(); }
} // namespace

EQClashLabel::EQClashLabel(std::int64_t labelKey)
    : key_(labelKey) {
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false); // a held focus would keep the label for as long as it lasts
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

float EQClashLabel::widthFor(const juce::String& text) {
    return std::ceil(juce::GlyphArrangement::getStringWidth(labelFont(), text)) + 2.0f * kSidePad + kDotSize + kDotGap;
}

void EQClashLabel::show(const juce::String& text, juce::Colour channel, float hz, const juce::String& spoken) {
    hz_ = hz;
    setDescription(spoken);
    if (text == text_ && channel == channel_)
        return;
    text_ = text;
    channel_ = channel;
    setTitle("Clash, " + text);
    repaint();
}

void EQClashLabel::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    auto area = pill();
    // Opaque: the curve and the spectra run under it, and the neon surface is see-through.
    g.setColour(synth::theme::windowBackgroundFor(theme).withAlpha(1.0f));
    g.fillRoundedRectangle(area, area.getHeight() * 0.5f);
    g.setColour(theme.colors.surface);
    g.fillRoundedRectangle(area, area.getHeight() * 0.5f);
    g.setColour(theme.colors.error);
    g.drawRoundedRectangle(area.reduced(0.5f), area.getHeight() * 0.5f, isMouseOver() ? 2.0f : 1.0f);

    auto inner = area.reduced(kSidePad, 0.0f);
    g.setColour(channel_);
    g.fillEllipse(inner.removeFromLeft(kDotSize).withSizeKeepingCentre(kDotSize, kDotSize));
    inner.removeFromLeft(kDotGap);
    g.setColour(theme.colors.textPrimary);
    g.setFont(labelFont());
    g.drawText(text_, inner.expanded(2.0f, 0.0f), juce::Justification::centredLeft, false);
    paintFocusRing(g, getLocalBounds().toFloat(), *this, (float)getHeight() * 0.5f);
}

bool EQClashLabel::hitTest(int x, int y) { return pill().contains((float)x, (float)y); }

void EQClashLabel::mouseDoubleClick(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu())
        onAddBand();
}

bool EQClashLabel::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::returnKey) {
        onAddBand();
        return true;
    }
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey) {
        onStep(key == juce::KeyPress::rightKey ? 1 : -1);
        return true;
    }
    return false;
}

std::unique_ptr<juce::AccessibilityHandler> EQClashLabel::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::button,
        juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press, [this] { onAddBand(); }));
}

// ---- EQClashTip -------------------------------------------------------------------------------------------------

EQClashTip::EQClashTip() {
    setComponentID("eqClashTip");
    setInterceptsMouseClicks(false, false);
    setAccessible(false); // the label carries the same words
    setVisible(false);
}

juce::TextLayout EQClashTip::layoutFor(juce::Colour colour) const {
    juce::AttributedString words;
    words.setWordWrap(juce::AttributedString::byWord);
    words.append(text_, synth::theme::AppLookAndFeel::uiFont(11.5f), colour);
    juce::TextLayout layout;
    layout.createLayout(words, (float)(kWidth - 2 * kTipPadX));
    return layout;
}

void EQClashTip::say(const juce::String& text, juce::Rectangle<float> target) {
    if (text.isEmpty()) {
        tipFade_.setShown(false);
        return;
    }
    if (text != text_) {
        text_ = text;
        repaint();
    }
    const auto height = (int)std::ceil(layoutFor(juce::Colours::black).getHeight()) + 2 * kTipPadY;
    if (auto* parent = getParentComponent()) {
        const auto room = parent->getLocalBounds().reduced(4);
        const float above = target.getY() - kTipGap - (float)height;
        const float y = above >= (float)room.getY() ? above : target.getBottom() + kTipGap;
        setBounds(juce::Rectangle<int>(juce::roundToInt(target.getCentreX()) - kWidth / 2, juce::roundToInt(y), kWidth,
                                       height)
                      .constrainedWithin(room));
    }
    tipFade_.setShown(true);
}

void EQClashTip::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto box = getLocalBounds().toFloat();
    g.setColour(synth::theme::windowBackgroundFor(theme).withAlpha(1.0f));
    g.fillRoundedRectangle(box, 5.0f);
    synth::theme::paintTooltipBox(g, box, theme);
    layoutFor(theme.colors.textPrimary).draw(g, box.reduced((float)kTipPadX, (float)kTipPadY));
}

} // namespace synth::ui
