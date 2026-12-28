#include "EQCompareRow.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr int kRowPadX = 6;
constexpr int kSwatch = 8;
constexpr int kPartGap = 8;
constexpr int kTickSize = 12;
constexpr int kDetailWidth = 58;

juce::Point<float> tickLook(EQCompareModel::Tick tick) {
    return {tick == EQCompareModel::Tick::On ? 1.0f : 0.0f, tick == EQCompareModel::Tick::Mixed ? 1.0f : 0.0f};
}
} // namespace

void paintTickMark(juce::Graphics& g, juce::Rectangle<float> area) {
    juce::Path tick;
    tick.startNewSubPath(area.getX() + 1.0f, area.getCentreY() + 0.5f);
    tick.lineTo(area.getX() + 4.5f, area.getBottom() - 1.0f);
    tick.lineTo(area.getRight() - 1.0f, area.getY() + 1.0f);
    g.strokePath(tick, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

EQCompareRow::EQCompareRow() {
    setClickingTogglesState(true); // the arrows tick and untick it like any check box
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
}

void EQCompareRow::setLook(const Look& look) {
    look_ = look;
    setTitle(look.name);
    setDescription(look.detail);
    setTooltip(look.tooltip);
    repaint();
}

void EQCompareRow::setTick(EQCompareModel::Tick tick, bool animate) {
    setToggleState(tick == EQCompareModel::Tick::On, juce::dontSendNotification);
    if (tick == tick_)
        return;
    const auto from = tickEase_.drawnAt(0, tickLook(tick_));
    tick_ = tick;
    if (animate)
        tickEase_.retarget(0, from, tickLook(tick_));
    else
        tickEase_.clear();
    repaint();
}

bool EQCompareRow::keyPressed(const juce::KeyPress& key) {
    // A dash reads as unticked to the shared arrow keys, which would leave it alone.
    if (key == juce::KeyPress::leftKey && tick_ == EQCompareModel::Tick::Mixed && onUntickRest) {
        onUntickRest();
        return true;
    }
    return juce::ToggleButton::keyPressed(key);
}

void EQCompareRow::paintButton(juce::Graphics& g, bool highlighted, bool) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colors = theme.colors;
    const auto bounds = getLocalBounds().toFloat();
    if (highlighted || showsFocusRing(*this)) {
        g.setColour(highlighted ? colors.textPrimary.withAlpha(0.07f) : colors.accent.withAlpha(0.14f));
        g.fillRoundedRectangle(bounds, 4.0f);
    }

    auto area = getLocalBounds().reduced(kRowPadX, 0);
    const auto tickArea = area.removeFromRight(kTickSize).toFloat().withSizeKeepingCentre((float)kTickSize, 10.0f);
    area.removeFromRight(kPartGap);
    if (!look_.swatch.isTransparent()) {
        g.setColour(look_.swatch);
        g.fillEllipse(area.removeFromLeft(kSwatch).toFloat().withSizeKeepingCentre((float)kSwatch, (float)kSwatch));
        area.removeFromLeft(kPartGap);
    }
    if (look_.detail.isNotEmpty()) {
        g.setFont(synth::theme::AppLookAndFeel::uiFont(11.0f));
        g.setColour(colors.textMuted);
        g.drawText(look_.detail, area.removeFromRight(kDetailWidth), juce::Justification::centredRight, false);
        area.removeFromRight(4);
    }
    g.setFont(synth::theme::AppLookAndFeel::uiFont(12.5f));
    g.setColour(colors.textPrimary);
    g.drawText(look_.name, area, juce::Justification::centredLeft, true);

    const auto ease = tickEase_.drawnAt(0, tickLook(tick_));
    if (ease.x > 0.0f) {
        g.setColour(colors.accent.withMultipliedAlpha(ease.x));
        paintTickMark(g, tickArea);
    }
    if (ease.y > 0.0f) {
        g.setColour(colors.accent.withMultipliedAlpha(ease.y));
        g.fillRoundedRectangle(tickArea.withSizeKeepingCentre(10.0f, 2.0f), 1.0f);
    }
    paintFocusRing(g, bounds, *this, 4.0f);
}

} // namespace synth::ui
