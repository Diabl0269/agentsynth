#include "ModCurveChip.h"
#include "UI/Theme/ControlEdge.h"

#include <cmath>

#include "UI/Graph/ModDot/ModDotPalette.h"
#include "UI/Layout/FocusRing.h"

namespace synth::ui {

void ModCurvePresetButton::lookAndFeelChanged() {
    juce::TextButton::lookAndFeelChanged();
    const auto fill = findColour(juce::TextButton::buttonOnColourId);
    const auto contrast = [fill](juce::Colour text) {
        const auto luminance = [](juce::Colour c) {
            const auto channel = [](float v) {
                return v <= 0.03928f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
            };
            return 0.2126f * channel(c.getFloatRed()) + 0.7152f * channel(c.getFloatGreen()) +
                   0.0722f * channel(c.getFloatBlue());
        };
        const auto a = luminance(fill), b = luminance(text);
        return (juce::jmax(a, b) + 0.05f) / (juce::jmin(a, b) + 0.05f);
    };
    setColour(juce::TextButton::textColourOnId, contrast(juce::Colours::white) >= contrast(juce::Colours::black)
                                                    ? juce::Colours::white
                                                    : juce::Colours::black);
}

void ModCurvePresetButton::parentHierarchyChanged() {
    juce::TextButton::parentHierarchyChanged();
    lookAndFeelChanged();
}

ModCurveChip::ModCurveChip()
    : juce::Button("Curve") {
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTitle("Curve");
    setTooltip("Edit this modulation's response curve");
    stateProbe_ = makeGlyphStateProbe("curveChipState", [this](juce::DynamicObject& into) {
        into.setProperty("bent", bent_);
        into.setProperty("morphing", key_ != 0 && glyph_morph::isMorphing(key_));
        into.setProperty("glyphMid", juce::String(painted_[(size_t)kGlyphSteps / 2], 3));
    });
    addAndMakeVisible(*stateProbe_);
}

void ModCurveChip::setSourceName(const juce::String& sourceName) {
    setTitle(sourceName.isNotEmpty() ? sourceName + " curve" : juce::String("Curve"));
    setTooltip(sourceName.isNotEmpty() ? "Edit the response curve of " + sourceName
                                       : juce::String("Edit this modulation's response curve"));
}

// The chip hears a change from any view and every undo or redo as it happens, not on the owner's next poll, so its
// morph starts on the frame the edit lands.
void ModCurveChip::setTarget(std::shared_ptr<ModCurveEditTarget> target, const juce::String& sourceName) {
    target_ = std::move(target);
    key_ = target_ != nullptr ? target_->identity() : 0;
    changeHandle_ = target_ != nullptr ? target_->watchChanges([this] { refresh(); }) : nullptr;
    restoreHandle_ = target_ != nullptr ? target_->watchRestore([this] { refresh(); }) : nullptr;
    setSourceName(sourceName);
    refresh();
}

void ModCurveChip::refresh() {
    const auto curve = target_ != nullptr ? target_->read() : std::nullopt;
    const auto next = curve.value_or(synth::ModCurve::linear());
    if (target_ != nullptr)
        glyph_morph::observe(key_, next);
    if (next == shown_)
        return;
    shown_ = next;
    bent_ = !next.isLinear();
    repaint();
}

bool ModCurveChip::keyPressed(const juce::KeyPress& key) {
    if (isEnabled() && (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey)) {
        triggerClick();
        return true;
    }
    return false;
}

void ModCurveChip::paintButton(juce::Graphics& g, bool over, bool down) {
    const auto p = modDotPaletteFor(*this);
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(down || over ? p.hover : p.field);
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(bent_ ? p.accent : synth::theme::controlEdge(synth::theme::themeOf(*this).colors, p.field));
    g.drawRoundedRectangle(bounds, 4.0f, bent_ ? 1.5f : 1.0f);
    painted_ = target_ != nullptr ? glyph_morph::drawn(key_) : glyphLevels(synth::ModCurve::linear());
    paintGlyphLevels(g, bounds.reduced(5.0f, 4.0f), painted_, bent_ ? p.accent : p.muted);
    paintFocusRing(g, getLocalBounds().toFloat(), *this, 4.0f);
    if (target_ != nullptr)
        pump_.follow(key_);
}

} // namespace synth::ui
