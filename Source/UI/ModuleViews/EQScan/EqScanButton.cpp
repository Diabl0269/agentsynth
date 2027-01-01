#include "EqScanButton.h"
#include "EqScanText.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
using State = EqClashScan::State;
constexpr int kPadX = 10;
constexpr int kIconWidth = 13;
constexpr int kIconHeight = 12;
constexpr int kIconGap = 6;
constexpr const char* kTip = "Scan the song for clashes";
constexpr const char* kStopTip = "Stop the scan";

juce::Font buttonFont() { return synth::theme::AppLookAndFeel::uiFont(12.0f); }

const char* stateName(State state) {
    switch (state) {
    case State::Scanning:
        return "scanning";
    case State::Done:
        return "done";
    case State::Stale:
        return "stale";
    case State::Idle:
        break;
    }
    return "idle";
}

// The song between two bar lines, with three levels standing on its middle.
juce::Path scanIcon(juce::Rectangle<float> area) {
    juce::Path icon;
    const float middle = area.getCentreY();
    const auto stroke = [&](float x, float height) {
        icon.startNewSubPath(area.getX() + x, middle - height * 0.5f);
        icon.lineTo(area.getX() + x, middle + height * 0.5f);
    };
    const auto tall = (float)kIconHeight - 1.4f;
    stroke(0.7f, tall);
    stroke((float)kIconWidth - 0.7f, tall);
    icon.startNewSubPath(area.getX() + 0.7f, middle);
    icon.lineTo(area.getX() + (float)kIconWidth - 0.7f, middle);
    stroke(3.6f, 4.0f);
    stroke(6.5f, 8.0f);
    stroke(9.4f, 5.5f);
    return icon;
}
} // namespace

EqScanButton::EqScanButton()
    : juce::Button("Scan song") {
    setComponentID("eqScan");
    setWantsKeyboardFocus(true);
    setToggleable(true);
    setButtonText(scanButtonText(State::Idle, 0));
    setTitle(getButtonText());
    setDescription("Plays the whole song silently and counts where each track clashes with this EQ's track");
    refreshTooltip();
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) {
        into.setProperty("scan", stateName(look_.state));
        into.setProperty("percent", look_.percent);
        into.setProperty("blocked", look_.blocked);
        into.setProperty("compact", compact_);
    });
}

int EqScanButton::idealWidth() {
    float widest = 0.0f;
    for (const auto& [state, percent] : {std::pair{State::Idle, 0}, {State::Stale, 0}, {State::Scanning, 100}})
        widest =
            juce::jmax(widest, juce::GlyphArrangement::getStringWidth(buttonFont(), scanButtonText(state, percent)));
    return 2 * kPadX + kIconWidth + kIconGap + (int)std::ceil(widest) + 1;
}

int EqScanButton::compactWidth() { return 2 * kPadX + kIconWidth; }

void EqScanButton::setCompact(bool compact) {
    if (compact == compact_)
        return;
    compact_ = compact;
    refreshTooltip();
    repaint();
}

void EqScanButton::show(const EqScanButtonLook& look) {
    if (look == look_)
        return;
    const bool stateChanged = look.state != look_.state;
    const auto text = scanButtonText(look.state, look.percent);
    const bool scanning = look.state == State::Scanning;
    if (stateChanged && text != getButtonText()) {
        leavingText_ = getButtonText();
        words_.retarget(0, {0.0f, 0.0f}, {1.0f, 0.0f});
    }
    if (scanning) {
        const auto from = stateChanged ? juce::Point<float>() : fill_.drawnAt(0, {fillTarget(), 0.0f});
        lastPercent_ = look.percent;
        fill_.retarget(0, from, {fillTarget(), 0.0f});
    }
    look_ = look;
    filling_.setShown(scanning);
    dim_.setShown(look.blocked.isNotEmpty());
    setToggleState(look.state == State::Done || look.state == State::Stale, juce::dontSendNotification);
    setButtonText(text);
    if (stateChanged)
        setTitle(scanning ? juce::String(kStopTip) : text);
    setHelpText(look.blocked);
    refreshTooltip();
    repaint();
}

void EqScanButton::refreshTooltip() {
    juce::String tip = look_.blocked.isNotEmpty() ? look_.blocked : juce::String(kTip);
    if (look_.state == State::Scanning)
        tip = compact_ ? kStopTip + (", " + getButtonText()) + " done" : juce::String(kStopTip);
    if (tip != getTooltip())
        setTooltip(tip);
}

void EqScanButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colors = theme.colors;
    const auto ease = ButtonStateEase::update(*this, highlighted, down);
    const auto whole = getLocalBounds().toFloat();
    // Lit, the edge is the accent too, so it steps in and leaves the focus ring a band of its own.
    const auto box = focusSteppedFill(*this, theme, whole.reduced(0.5f), whole, ease.on);
    const float corner = juce::jmin(7.0f, theme.metrics.cornerRadius);
    g.setColour(colors.surfaceHi);
    g.fillRoundedRectangle(box, corner);
    if (filling_.value() > 0.0f) {
        juce::Graphics::ScopedSaveState state(g);
        juce::Path clip;
        clip.addRoundedRectangle(box, corner);
        g.reduceClipRegion(clip);
        g.setColour(colors.accent.withAlpha(0.32f * filling_.value()));
        g.fillRect(box.withWidth(box.getWidth() * fill_.drawnAt(0, {fillTarget(), 0.0f}).x));
    }
    g.setColour(colors.accent.withAlpha(0.14f * ease.on));
    g.fillRoundedRectangle(box, corner);
    g.setColour(colors.textPrimary.withAlpha(0.06f * ease.hover + 0.06f * ease.press));
    g.fillRoundedRectangle(box, corner);
    g.setColour(synth::theme::controlEdge(colors, colors.surfaceHi).interpolatedWith(colors.accent, ease.on));
    g.drawRoundedRectangle(box, corner, 1.0f);

    const float ink = isEnabled() ? 1.0f - 0.55f * dim_.value() : 0.45f;
    auto area = getLocalBounds().reduced(kPadX, 0);
    g.setColour(colors.textPrimary.withMultipliedAlpha(ink));
    g.strokePath(scanIcon(area.removeFromLeft(kIconWidth).toFloat()), juce::PathStrokeType(1.4f));
    if (!compact_) {
        area.removeFromLeft(kIconGap);
        g.setFont(buttonFont());
        const auto draw = [&](const juce::String& text, float alpha) {
            if (alpha <= 0.0f)
                return;
            g.setColour(colors.textPrimary.withMultipliedAlpha(ink * alpha));
            g.drawText(text, area, juce::Justification::centredLeft, false);
        };
        const float arrived = words_.drawnAt(0, {1.0f, 0.0f}).x;
        draw(leavingText_, 1.0f - arrived);
        draw(getButtonText(), arrived);
    }
    paintFocusRing(g, getLocalBounds().toFloat(), *this, corner);
}

} // namespace synth::ui
