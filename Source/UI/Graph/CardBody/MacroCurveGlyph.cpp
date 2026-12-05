#include "MacroCurveGlyph.h"
#include "Modules/ModCurve.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth {

namespace {
constexpr const char* kGlyphId = "macroCurveGlyph";
}

MacroCurveGlyph::MacroCurveGlyph(juce::Component& knob)
    : knob_(knob) {
    setComponentID(kGlyphId);
    setInterceptsMouseClicks(false, false);
    setWantsKeyboardFocus(false);
    setAccessible(false);
    stateProbe_ = synth::ui::makeGlyphStateProbe("macroCurveGlyphState", [this](juce::DynamicObject& into) {
        into.setProperty("bent", isBent());
        into.setProperty("morphing", key_ != 0 && synth::ui::glyph_morph::isMorphing(key_));
        into.setProperty("glyphMid", juce::String(painted_[(size_t)synth::ui::kGlyphSteps / 2], 3));
    });
    addAndMakeVisible(*stateProbe_);
    knob_.addAndMakeVisible(*this);
    knob_.addComponentListener(this);
    place();
}

MacroCurveGlyph::~MacroCurveGlyph() { knob_.removeComponentListener(this); }

MacroCurveGlyph* MacroCurveGlyph::of(juce::Component& knob) {
    for (auto* child : knob.getChildren())
        if (child->getComponentID() == kGlyphId)
            return static_cast<MacroCurveGlyph*>(child);
    return nullptr;
}

// Observed even when unchanged here: a glyph a card rebuild just made carries on the morph its predecessor drew.
void MacroCurveGlyph::setCurve(synth::ui::GlyphKey key, const synth::ModCurve& curve) {
    synth::ui::glyph_morph::observe(key, curve);
    if (key_ == key && curve_ == curve && !synth::ui::glyph_morph::isMorphing(key))
        return;
    key_ = key;
    curve_ = curve;
    repaint();
}

void MacroCurveGlyph::componentMovedOrResized(juce::Component&, bool, bool wasResized) {
    if (wasResized)
        place();
}

// The knob's bottom-right corner, beside the value's text box.
void MacroCurveGlyph::place() {
    // Clear of the corner, where Edit Layout draws its resize handle.
    setBounds(knob_.getWidth() - kWidth - 14, knob_.getHeight() - kHeight - 4, kWidth, kHeight);
}

void MacroCurveGlyph::paint(juce::Graphics& g) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    painted_ = key_ != 0 ? synth::ui::glyph_morph::drawn(key_) : synth::ui::glyphLevels(curve_);
    synth::ui::paintGlyphLevels(g, getLocalBounds().toFloat().reduced(1.5f), painted_,
                                isBent() ? colours.accent : colours.textMuted, 1.2f);
    if (key_ != 0)
        pump_.follow(key_);
}

} // namespace synth
