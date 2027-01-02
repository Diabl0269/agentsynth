#include "EqEditLineParts.h"
#include "UI/Theme/ControlEdge.h"

#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr float kCorner = 6.0f;
constexpr int kPadX = 10;
constexpr int kCompactPadX = 8;
constexpr int kIconWidth = 14;
constexpr int kIconGap = 6;
constexpr int kChevronWidth = 8;
constexpr int kDot = 8;
constexpr int kDotGap = 6;
constexpr int kCross = 18;
constexpr int kChipLeft = 8;
constexpr int kChipRight = 4;

int textWidth(const juce::Font& font, const juce::String& text) {
    return (int)std::ceil(juce::GlyphArrangement::getStringWidth(font, text));
}

juce::Font lineFont() { return synth::theme::AppLookAndFeel::uiFont(12.0f); }

// Two overlapping humps on one floor line (two spectra), or two arrows going opposite ways.
juce::Path iconPath(EqLineButton::Icon icon, juce::Rectangle<float> area) {
    juce::Path path;
    if (icon == EqLineButton::Icon::Compare) {
        path.startNewSubPath(1.0f, 10.0f);
        path.cubicTo(3.0f, 10.0f, 3.0f, 3.0f, 5.0f, 3.0f);
        path.cubicTo(7.0f, 3.0f, 7.0f, 10.0f, 9.0f, 10.0f);
        path.startNewSubPath(5.0f, 10.0f);
        path.cubicTo(7.0f, 10.0f, 7.0f, 5.0f, 9.0f, 5.0f);
        path.cubicTo(11.0f, 5.0f, 11.0f, 10.0f, 13.0f, 10.0f);
    } else {
        path.startNewSubPath(2.0f, 4.0f);
        path.lineTo(12.0f, 4.0f);
        path.startNewSubPath(9.0f, 1.0f);
        path.lineTo(12.0f, 4.0f);
        path.lineTo(9.0f, 7.0f);
        path.startNewSubPath(12.0f, 10.0f);
        path.lineTo(2.0f, 10.0f);
        path.startNewSubPath(5.0f, 7.0f);
        path.lineTo(2.0f, 10.0f);
        path.lineTo(5.0f, 13.0f);
    }
    path.applyTransform(juce::AffineTransform::translation(area.getX(), area.getCentreY() - 6.5f));
    return path;
}
} // namespace

EqLineButton::EqLineButton(const juce::String& componentId, Style style)
    : juce::Button(componentId)
    , style_(style) {
    setComponentID(componentId);
    setWantsKeyboardFocus(true);
}

void EqLineButton::setPressable(bool pressable) {
    pressable_ = pressable;
    setWantsKeyboardFocus(pressable);
    setEnabled(pressable); // as a plain label it is no control; its paint does not dim
    setInterceptsMouseClicks(true, false);
    if (!pressable && hasKeyboardFocus(true))
        giveAwayKeyboardFocus();
    repaint();
}

void EqLineButton::setLit(float amount) {
    if (amount == lit_)
        return;
    lit_ = amount;
    repaint();
}

juce::Font EqLineButton::font() const {
    if (compact_)
        return synth::theme::AppLookAndFeel::uiFont(11.5f);
    return style_ == Style::Filled ? lineFont() : lineFont().boldened();
}

int EqLineButton::idealWidth() const {
    int width = 2 * (compact_ ? kCompactPadX : kPadX) + textWidth(font(), getButtonText());
    if (icon_ != Icon::None)
        width += kIconWidth + kIconGap;
    if (chevron_)
        width += kChevronWidth + kIconGap;
    return width;
}

void EqLineButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto ease = ButtonStateEase::update(*this, highlighted && pressable_, down && pressable_);
    const auto box = getLocalBounds().toFloat().reduced(0.5f);
    if (style_ != Style::Bare) {
        const bool name = style_ == Style::Name;
        g.setColour(name ? colors.accent.withAlpha(0.16f) : colors.surfaceHi.withMultipliedAlpha(1.0f - lit_));
        g.fillRoundedRectangle(box, kCorner);
        if (lit_ > 0.0f) {
            g.setColour(colors.accent.withAlpha(0.14f * lit_));
            g.fillRoundedRectangle(box, kCorner);
        }
        g.setColour(name ? colors.accent
                         : synth::theme::controlEdge(colors, colors.surfaceHi).interpolatedWith(colors.accent, lit_));
        g.drawRoundedRectangle(box, kCorner, 1.0f);
    }
    g.setColour(colors.textPrimary.withAlpha(0.06f * ease.hover + 0.06f * ease.press));
    g.fillRoundedRectangle(box, kCorner);

    auto area = getLocalBounds().reduced(compact_ ? kCompactPadX : kPadX, 0);
    g.setColour(style_ == Style::Bare ? colors.textMuted : colors.textPrimary);
    if (icon_ != Icon::None) {
        g.strokePath(iconPath(icon_, area.removeFromLeft(kIconWidth).toFloat()), juce::PathStrokeType(1.3f));
        area.removeFromLeft(kIconGap);
    }
    if (chevron_) {
        const auto at = area.removeFromRight(kChevronWidth).toFloat().withSizeKeepingCentre(kChevronWidth, 5.0f);
        juce::Path arrow;
        arrow.startNewSubPath(at.getX() + 1.0f, at.getY() + 0.5f);
        arrow.lineTo(at.getCentreX(), at.getBottom() - 0.5f);
        arrow.lineTo(at.getRight() - 1.0f, at.getY() + 0.5f);
        g.strokePath(arrow, juce::PathStrokeType(1.4f));
        area.removeFromRight(kIconGap);
    }
    g.setFont(font());
    if (compact_) {
        // Its width eases between labels: the label is revealed or covered by the edge, never dropped a glyph at a
        // time.
        const juce::Graphics::ScopedSaveState clipped(g);
        g.reduceClipRegion(area);
        const int whole = textWidth(font(), getButtonText()) + 2;
        g.drawText(getButtonText(), area.withWidth(juce::jmax(area.getWidth(), whole)),
                   juce::Justification::centredLeft, false);
    } else {
        g.drawText(getButtonText(), area, juce::Justification::centredLeft, true);
    }
    paintFocusRing(g, getLocalBounds().toFloat(), *this, kCorner);
}

class EqLineChip::Cross : public juce::Button {
public:
    Cross()
        : juce::Button("Stop comparing") {
        setWantsKeyboardFocus(true);
    }
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        const auto& colors = synth::theme::themeOf(*this).colors;
        const auto ease = ButtonStateEase::update(*this, highlighted, down);
        const auto box = getLocalBounds().toFloat();
        g.setColour(colors.surfaceHi.withMultipliedAlpha(juce::jmax(ease.hover, ease.press)));
        g.fillRoundedRectangle(box, 4.0f);
        const auto at = box.withSizeKeepingCentre(8.0f, 8.0f);
        g.setColour(colors.textPrimary);
        g.drawLine({at.getTopLeft(), at.getBottomRight()}, 1.4f);
        g.drawLine({at.getTopRight(), at.getBottomLeft()}, 1.4f);
        paintFocusRing(g, box, *this, 4.0f);
    }
};

EqLineChip::EqLineChip(const juce::String& strip)
    : cross_(std::make_unique<Cross>()) {
    setComponentID("eqLineChip:" + strip);
    cross_->setComponentID("eqLineRemove:" + strip);
    cross_->onClick = [this] {
        if (onRemove)
            onRemove();
    };
    addAndMakeVisible(*cross_);
}

juce::Button& EqLineChip::removeButton() noexcept { return *cross_; }

void EqLineChip::setChannel(const juce::String& name, juce::Colour colour) {
    if (name.isEmpty())
        return;
    name_ = name;
    colour_ = colour;
    setTitle(name);
    cross_->setTitle("Stop comparing with " + name);
    cross_->setTooltip("Stop comparing with " + name);
    repaint();
}

int EqLineChip::idealWidth() const {
    return kChipLeft + kDot + kDotGap + textWidth(lineFont(), name_) + kDotGap + kCross + kChipRight;
}

void EqLineChip::resized() {
    cross_->setBounds(
        getLocalBounds().withTrimmedRight(kChipRight).removeFromRight(kCross).withSizeKeepingCentre(kCross, kCross));
}

void EqLineChip::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto box = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(colour_.withAlpha(0.13f));
    g.fillRoundedRectangle(box, kCorner);
    g.setColour(colour_);
    g.drawRoundedRectangle(box, kCorner, 1.0f);
    auto area = getLocalBounds().withTrimmedLeft(kChipLeft).withTrimmedRight(kCross + kChipRight);
    g.fillEllipse(area.removeFromLeft(kDot).toFloat().withSizeKeepingCentre((float)kDot, (float)kDot));
    area.removeFromLeft(kDotGap);
    g.setColour(colors.textPrimary);
    g.setFont(lineFont());
    g.drawText(name_, area, juce::Justification::centredLeft, true);
}

} // namespace synth::ui
