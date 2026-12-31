#include "EqClashCount.h"
#include "EqScanText.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr int kMostShown = 99;

juce::Font countFont() { return synth::theme::AppLookAndFeel::uiFont(10.0f).boldened(); }
juce::String numberText(int count) { return count > kMostShown ? juce::String(kMostShown) + "+" : juce::String(count); }
} // namespace

EqClashCount::EqClashCount()
    : juce::Button({}) {
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) {
        into.setProperty("count", look_.count);
        into.setProperty("stale", look_.stale);
        into.setProperty("open", isOpen());
    });
}

void EqClashCount::setLook(const Look& look, bool animate) {
    if (look == look_)
        return;
    if (look.count != look_.count && look_.count > 0 && animate) {
        leavingText_ = getButtonText();
        number_.retarget(0, {0.0f, 0.0f}, {1.0f, 0.0f});
    }
    look_ = look;
    if (animate)
        stale_.setShown(look.stale);
    else
        stale_.snapTo(look.stale);
    setButtonText(numberText(look.count));
    setComponentID("eqClashCount:" + look.track);
    const auto words = scanCountText(look.track, look.edited, look.count);
    setTooltip(words);
    setTitle(words + ". Show them.");
    repaint();
}

void EqClashCount::setOpen(bool open) { open_.setShown(open); }

juce::Rectangle<int> EqClashCount::pill() const {
    const int text = juce::GlyphArrangement::getStringWidthInt(countFont(), getButtonText()) + 6;
    return getLocalBounds().withSizeKeepingCentre(juce::jlimit(kMinWidth, juce::jmax(kMinWidth, getWidth()), text),
                                                  kHeight);
}

bool EqClashCount::keyPressed(const juce::KeyPress& key) {
    return juce::Button::keyPressed(key) || (onListKey && onListKey(key));
}

void EqClashCount::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto ease = ButtonStateEase::update(*this, highlighted, down);
    const auto box = pill().toFloat().reduced(0.5f);
    const float corner = box.getHeight() * 0.5f;
    const float live = 1.0f - stale_.value();
    const float lit = juce::jmax(ease.hover, open_.value());
    const auto clash = colors.error;

    g.setColour(clash.withMultipliedAlpha(lit * live));
    g.fillRoundedRectangle(box, corner);
    g.setColour(colors.textPrimary.withAlpha(0.12f * lit * stale_.value()));
    g.fillRoundedRectangle(box, corner);
    g.setColour(clash.withMultipliedAlpha(live));
    g.drawRoundedRectangle(box, corner, 1.0f);
    if (stale_.value() > 0.0f) {
        juce::Path outline, dashes;
        outline.addRoundedRectangle(box, corner);
        const float dash[] = {2.5f, 2.0f};
        juce::PathStrokeType(1.0f).createDashedStroke(dashes, outline, dash, 2);
        g.setColour(colors.textMuted.withMultipliedAlpha(stale_.value()));
        g.fillPath(dashes);
    }

    const auto onFill = clash.getPerceivedBrightness() > 0.5f ? colors.iconInk : colors.iconPaper;
    const auto ink =
        colors.textPrimary.interpolatedWith(onFill, lit).interpolatedWith(colors.textMuted, stale_.value());
    g.setFont(countFont());
    const auto draw = [&](const juce::String& text, float alpha) {
        if (alpha <= 0.0f)
            return;
        g.setColour(ink.withMultipliedAlpha(alpha));
        g.drawText(text, pill(), juce::Justification::centred, false);
    };
    const float arrived = number_.drawnAt(0, {1.0f, 0.0f}).x;
    draw(leavingText_, 1.0f - arrived);
    draw(getButtonText(), arrived);
    const auto ring = pill().expanded(kRingRoom).getIntersection(getLocalBounds()).toFloat();
    paintFocusRing(g, ring, *this, ring.getHeight() * 0.5f);
}

} // namespace synth::ui
