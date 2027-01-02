#include "PreviewSoundRow.h"
#include "UI/Layout/SwitchGlide.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"
#include "UI/Theme/IconGlyphs.h"

namespace synth::ui {

namespace {
constexpr int kIconWidth = 22;
constexpr int kRingRoom = 4;                                                        // the focus ring around the pill
constexpr int kSwitchWidth = kTickToggleBoxInset + SwitchGlide::kWidth + kRingRoom; // the pill and its ring
constexpr float kFontHeight = 13.0f;
constexpr float kReasonFontHeight = 12.0f;
constexpr int kReasonBar = 3;
} // namespace

bool previewSoundEnabledIn(juce::PropertiesFile* settings) {
    return settings == nullptr || settings->getBoolValue(kPreviewSoundSettingsKey, true);
}

void setPreviewSoundEnabledIn(juce::PropertiesFile* settings, bool enabled) {
    if (settings == nullptr)
        return;
    settings->setValue(kPreviewSoundSettingsKey, enabled ? "1" : "0");
    settings->saveIfNeeded();
}

PreviewSoundRow::PreviewSoundRow(const juce::String& idPrefix, bool on, const juce::String& silentReason)
    : reason_(silentReason) {
    switch_.setTitle("Preview sound");
    switch_.setComponentID(idPrefix + "PreviewSound");
    switch_.setTooltip("Hear the change while you choose it. The clip stays as it is until Apply");
    switch_.setDescription(reason_);
    switch_.getProperties().set(kSwitchToggleProperty, true);
    switch_.setToggleState(on, juce::dontSendNotification);
    switch_.setWantsKeyboardFocus(true);
    switch_.onClick = [this] {
        waves_.setShown(isOn());
        if (onChange)
            onChange(isOn());
    };
    addAndMakeVisible(switch_);
    waves_.snapTo(on);
}

void PreviewSoundRow::paint(juce::Graphics& g) {
    const auto& c = synth::theme::themeOf(*this).colors;
    auto row = getLocalBounds().removeFromTop(kRowHeight);
    const auto icon = row.removeFromLeft(kIconWidth).toFloat();
    using synth::theme::Glyph;
    if (const float on = waves_.value(); on > 0.0f)
        synth::theme::paintGlyph(g, Glyph::Speaker, icon, c.textPrimary.withMultipliedAlpha(on));
    if (const float off = 1.0f - waves_.value(); off > 0.0f)
        synth::theme::paintGlyph(g, Glyph::Mute, icon, c.textMuted.withMultipliedAlpha(off));
    g.setColour(c.textPrimary);
    g.setFont(juce::Font(juce::FontOptions(kFontHeight)));
    g.drawText("Preview sound", row.withTrimmedLeft(4), juce::Justification::centredLeft);
    if (reason_.isEmpty())
        return;
    auto line = getLocalBounds().withTrimmedTop(kRowHeight + 2);
    g.setColour(c.warning);
    g.fillRect(line.removeFromLeft(kReasonBar));
    g.setColour(c.textPrimary);
    g.setFont(juce::Font(juce::FontOptions(kReasonFontHeight)));
    g.drawText(reason_, line.withTrimmedLeft(6), juce::Justification::centredLeft);
}

void PreviewSoundRow::resized() {
    switch_.setBounds(getLocalBounds().removeFromTop(kRowHeight).removeFromRight(kSwitchWidth));
}

// The words are part of the switch, as they are on every other switch row.
void PreviewSoundRow::mouseUp(const juce::MouseEvent& e) {
    if (e.mouseWasClicked() && e.y < kRowHeight)
        switch_.triggerClick();
}

} // namespace synth::ui
