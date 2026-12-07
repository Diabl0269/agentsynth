#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerInstrumentPicker.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/MarkFade.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr float kTextIndent = 8.0f;
constexpr float kCaretSize = 10.0f;
constexpr float kCaretMargin = 8.0f;
constexpr float kFontSize = 12.0f;
} // namespace

SamplerInstrumentPicker::SamplerInstrumentPicker()
    : juce::Button("Instrument") {
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    setInstrument({}, {});
}

SamplerInstrumentPicker::~SamplerInstrumentPicker() { fade_.stop(); }

void SamplerInstrumentPicker::setInstrument(const juce::String& name, const juce::String& origin) {
    name_ = name;
    origin_ = name.isEmpty() ? juce::String() : origin;
    setTitle("Instrument, " + (name.isEmpty() ? noneSpoken_ : name));
    setTooltip("Choose an instrument (Enter)");
    repaint();
}

// What was drawn (the text now, or the incoming text of a fade a change cuts short) leaves while the new text comes in.
void SamplerInstrumentPicker::setInstrumentFaded(const juce::String& name, const juce::String& origin) {
    const bool same = name == name_ && (name.isEmpty() || origin == origin_);
    if (same) { // nothing changed: a fade already running carries on and ends fully drawn
        setInstrument(name, origin);
        return;
    }
    const auto oldName = name_, oldOrigin = origin_;
    setInstrument(name, origin);
    fade_.stop();
    fading_ = false;
    progress_ = 1.0f;
    if (!FadeVisibility::canAnimateIn(this))
        return;
    leavingName_ = oldName;
    leavingOrigin_ = oldOrigin;
    fading_ = true;
    progress_ = 0.0f;
    fadeReduced_ = prefersReducedMotion();
    fade_.start(
        updater_, markfade::durationMs(fadeReduced_), [](float t) { return t; },
        [this](float t) {
            progress_ = t;
            repaint();
        },
        [this] {
            fading_ = false;
            progress_ = 1.0f;
            repaint();
        });
}

void SamplerInstrumentPicker::setNoneLabel(const juce::String& shown, const juce::String& spoken) {
    noneShown_ = shown;
    noneSpoken_ = spoken;
    setInstrument(name_, origin_);
}

// A closed combo's look: the shared chip with the name at the left and the shared caret at the right.
void SamplerInstrumentPicker::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto bounds = getLocalBounds().toFloat();
    synth::theme::paintChip(g, bounds, theme, {highlighted, down});

    const float caretLeft = bounds.getRight() - kCaretMargin - kCaretSize;
    const auto textArea = juce::Rectangle<float>(bounds.getX() + kTextIndent, bounds.getY(),
                                                 caretLeft - bounds.getX() - kTextIndent, bounds.getHeight());
    const auto drawText = [&](const juce::String& name, const juce::String& origin, float alpha) {
        const bool empty = name.isEmpty();
        juce::AttributedString text;
        text.setWordWrap(juce::AttributedString::none);
        text.setJustification(juce::Justification::centredLeft);
        const juce::Font font{juce::FontOptions(kFontSize)};
        text.append(empty ? noneShown_ : name, font,
                    (empty ? theme.colors.textMuted : theme.colors.textPrimary).withMultipliedAlpha(alpha));
        if (origin.isNotEmpty())
            text.append(juce::String(" ") + juce::String(juce::CharPointer_UTF8("\xc2\xb7")) + " " + origin, font,
                        theme.colors.textMuted.withMultipliedAlpha(alpha));
        text.draw(g, textArea);
    };
    if (fading_) {
        drawText(leavingName_, leavingOrigin_, markfade::alphaAt(1.0f, 0.0f, progress_, fadeReduced_));
        drawText(name_, origin_, progress_);
    } else {
        drawText(name_, origin_, 1.0f);
    }

    const auto caretArea =
        juce::Rectangle<float>(caretLeft, bounds.getCentreY() - kCaretSize * 0.5f, kCaretSize, kCaretSize);
    synth::theme::paintDisclosureChevron(g, caretArea, caret_.openness(), theme.colors.textMuted);
    paintFocusRing(g, bounds, *this, theme.metrics.cornerRadiusSmall);
}

bool SamplerInstrumentPicker::keyPressed(const juce::KeyPress& key) {
    if (isEnabled() && key == juce::KeyPress::returnKey) {
        if (onClick)
            onClick();
        return true;
    }
    return false;
}

} // namespace synth::ui
