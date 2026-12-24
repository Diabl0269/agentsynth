// Concern: MixerValueField's paint, text measuring, accessibility and the geometry of the fields' places in a strip.
#include "MixerValueField.h"

#include "MixerStripText.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ReadableText.h"
#include <cmath>

namespace synth::ui {

namespace {

// The box: corner radius and the text height inside it (pixels).
constexpr float kValueFieldRadius = 3.0f;
constexpr float kValueFieldFontHeight = 10.5f;

juce::Font fieldFont() { return synth::theme::AppLookAndFeel::uiFont(kValueFieldFontHeight); }

// Read-only: the field only ever reflects a value some control owns, so a screen reader announces it and offers no
// adjust gesture.
class FieldValueInterface : public juce::AccessibilityValueInterface {
public:
    explicit FieldValueInterface(const juce::String& value)
        : value_(value) {}
    bool isReadOnly() const override { return true; }
    double getCurrentValue() const override { return 0.0; }
    juce::String getCurrentValueAsString() const override { return value_; }
    void setValue(double) override {}
    void setValueAsString(const juce::String&) override {}
    AccessibleValueRange getRange() const override { return {{0.0, 1.0}, 0.1}; }

private:
    juce::String value_;
};

} // namespace

// A hidden 1x1 child that reports the field to test mode (see setFieldTestId).
class MixerValueField::FieldProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit FieldProbe(const MixerValueField& field)
        : field_(field) {
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override { field_.fillTestModeState(into); }

private:
    const MixerValueField& field_;
};

MixerValueField::MixerValueField() {
    setInterceptsMouseClicks(false, false);
    setWantsKeyboardFocus(false);
    setAccessible(false);
    fieldProbe_ = std::make_unique<FieldProbe>(*this);
    addChildComponent(*fieldProbe_);
}

MixerValueField::~MixerValueField() = default;

void MixerValueField::setFieldTestId(const juce::String& id) { fieldProbe_->setComponentID(id); }

void MixerValueField::setText(const juce::String& text) {
    if (text == text_)
        return;
    text_ = text;
    repaint();
}

bool MixerValueField::hasRoomFor(const juce::String& text) const {
    return juce::GlyphArrangement::getStringWidth(fieldFont(), text) <= (float)getWidth() - 4.0f;
}

void MixerValueField::setAccessibleValue(const juce::String& value) {
    if (value == accessibleValue_)
        return;
    accessibleValue_ = value;
    setAccessible(value.isNotEmpty());
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void MixerValueField::fillTestModeState(juce::DynamicObject& into) const {
    const auto rectText = [](juce::Rectangle<float> r) {
        return juce::String(r.getX(), 1) + " " + juce::String(r.getY(), 1) + " " + juce::String(r.getWidth(), 1) + " " +
               juce::String(r.getHeight(), 1);
    };
    into.setProperty("text", text_);
    into.setProperty("fieldBounds", rectText(getFieldBounds().toFloat()));
    into.setProperty("textBounds", rectText(textBounds()));
    into.setProperty("clipAmount", (double)clipAmount());
}

std::unique_ptr<juce::AccessibilityHandler> MixerValueField::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::staticText, juce::AccessibilityActions{},
        juce::AccessibilityHandler::Interfaces{std::make_unique<FieldValueInterface>(accessibleValue_)});
}

// The one place the number's rectangle is decided; paint() draws into exactly this, so a test that reads it proves
// where the number lands.
juce::Rectangle<float> MixerValueField::textBounds() const {
    const auto font = fieldFont();
    const float width = juce::GlyphArrangement::getStringWidth(font, text_);
    const float height = font.getHeight();
    const auto box = getFieldBounds().toFloat();
    return juce::Rectangle<float>(width, height).withCentre(box.getCentre());
}

void MixerValueField::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const float clip = clipAmount();
    const auto box = getFieldBounds().toFloat();

    const auto plainText = readableOnStrip(*this, colors.textPrimary);
    const auto clippedText = synth::theme::readableTextOn(colors.meterClip, colors.textPrimary);

    g.setColour(colors.bg0);
    g.fillRoundedRectangle(box, kValueFieldRadius);
    if (clip > 0.0f) {
        g.setColour(colors.meterClip.withMultipliedAlpha(clip));
        g.fillRoundedRectangle(box, kValueFieldRadius);
    }
    g.setColour(colors.border.interpolatedWith(colors.meterClip, clip));
    g.drawRoundedRectangle(box.reduced(0.5f), kValueFieldRadius, 1.0f);

    g.setColour(plainText.interpolatedWith(clippedText, clip));
    g.setFont(fieldFont());
    g.drawText(text_, textBounds(), juce::Justification::centred, false);
}

juce::String mixerLevelDbText(float db) {
    if (!std::isfinite(db))
        return "-inf";
    return (db >= 0.0f ? "+" : "") + juce::String(db, 1);
}

} // namespace synth::ui
