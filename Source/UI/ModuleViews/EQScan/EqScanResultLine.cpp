#include "EqScanResultLine.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr int kTextInset = 12;
constexpr juce::Point<float> kArrived{1.0f, 0.0f};
} // namespace

EqScanResultLine::EqScanResultLine() {
    setComponentID("allEqsScanResult");
    setInterceptsMouseClicks(false, false);
    setVisible(false);
    const auto changed = [this] {
        if (onHeightChanged)
            onHeightChanged();
    };
    shown_.onFrame = changed;
    shown_.onHidden = changed;
    change_.onDirty = [this, changed](juce::Rectangle<int>) {
        changed();
        repaint();
    };
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) {
        into.setProperty("text", getText());
        into.setProperty("note", getNote());
    });
}

void EqScanResultLine::show(const juce::String& result, const juce::String& note, bool animate) {
    const bool wasShown = shown_.isShown();
    if (result.isEmpty()) {
        if (animate)
            shown_.setShown(false); // with the words it has
        else
            shown_.snapTo(false);
    } else {
        const Words next{result, note};
        if (next != words_ || !wasShown) {
            if (wasShown && animate) {
                const auto taller = (float)(words_.height() - next.height()) + change_.drawnAt(0, kArrived).y;
                leaving_ = words_;
                change_.retarget(0, {0.0f, taller}, kArrived);
            } else {
                change_.clear();
            }
            words_ = next;
            setTitle(note.isEmpty() ? result : result + ". " + note);
        }
        if (animate)
            shown_.setShown(true);
        else
            shown_.snapTo(true);
        repaint();
    }
    if (onHeightChanged)
        onHeightChanged();
}

int EqScanResultLine::getEasedHeight() const {
    const float height = (float)words_.height() + change_.drawnAt(0, kArrived).y;
    if (prefersReducedMotion()) // the words still fade, but the list does not move with them
        return shown_.isShown() || shown_.isFading() ? words_.height() : 0;
    return juce::roundToInt(height * shown_.progress());
}

void EqScanResultLine::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    g.fillAll(colors.surface);
    g.setColour(colors.border);
    g.fillRect(getLocalBounds().removeFromTop(1));
    const float arrived = change_.drawnAt(0, kArrived).x;
    paintWords(g, leaving_, 1.0f - arrived);
    paintWords(g, words_, arrived);
}

void EqScanResultLine::paintWords(juce::Graphics& g, const Words& words, float alpha) const {
    if (alpha <= 0.0f)
        return;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto area = getLocalBounds().reduced(kTextInset, 0);
    g.setColour(colors.textPrimary.withMultipliedAlpha(alpha));
    g.setFont(synth::theme::AppLookAndFeel::uiFont(12.0f));
    g.drawText(words.result, area.withHeight(kLine), juce::Justification::centredLeft, true);
    g.setColour(colors.textMuted.withMultipliedAlpha(alpha));
    g.setFont(synth::theme::AppLookAndFeel::uiFont(11.0f));
    g.drawText(words.note, area.withTop(kLine - 4).withHeight(kNote), juce::Justification::centredLeft, true);
}

std::unique_ptr<juce::AccessibilityHandler> EqScanResultLine::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
}

} // namespace synth::ui
