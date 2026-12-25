// DrumPadKeyRow.cpp -- the "Follow song key" switch and the key's name beside it.
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadKeyRow.h"
#include "Music/SongKey.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"

namespace synth::ui {

namespace {
constexpr int kSwitchWidth = 140;
} // namespace

DrumPadKeyRow::DrumPadKeyRow(DrumKitModule& kit)
    : kit_(kit) {
    toggle_.getProperties().set(synth::ui::kSwitchToggleProperty, true);
    toggle_.setComponentID("drumFollowSongKey");
    toggle_.setTitle("Follow song key");
    toggle_.setTooltip("Instrument, tuned drum and file pads with a root play the nearest note in the song key. Hats, "
                       "cymbals, noise and recorded kit sounds stay as they are.");
    toggle_.setWantsKeyboardFocus(true);
    addAndMakeVisible(toggle_);
    attachment_ = std::make_unique<juce::ButtonParameterAttachment>(kit.followSongKeyParameter(), toggle_);
    key_.setComponentID("drumFollowKeyName");
    key_.setFont(synth::theme::AppLookAndFeel::uiFont(11.0f));
    key_.setJustificationType(juce::Justification::centredRight);
    key_.setMinimumHorizontalScale(0.8f);
    addAndMakeVisible(key_);
}

void DrumPadKeyRow::refresh(const std::optional<synth::MusicalScale>& songKey) {
    juce::String text = "Off";
    if (kit_.followsSongKey())
        text = songKey.has_value() ? synth::keyDisplayName(*songKey) : juce::String("No key");
    if (seeded_ && text == key_.getText())
        return;
    // Only one key giving way to another glows; the switch moving says the rest.
    const bool keyChanged = seeded_ && kit_.followsSongKey() && songKey.has_value() && key_.getText() != "Off";
    seeded_ = true;
    key_.setText(text, juce::dontSendNotification);
    toggle_.setDescription(songKey.has_value() ? "Song key " + synth::keyDisplayName(*songKey)
                                               : juce::String("No song key set"));
    if (keyChanged)
        startGlow();
}

void DrumPadKeyRow::startGlow() {
    if (animationsOff() || !isShowing())
        return;
    glow_ = 1.0f;
    const double ms = prefersReducedMotion() ? 80.0 : kGlowMs;
    glowDriver_.start(updater_, ms, easeOutCubic, [this](float t) {
        glow_ = 1.0f - t;
        repaint();
    });
    repaint();
}

void DrumPadKeyRow::resized() {
    auto area = getLocalBounds();
    toggle_.setBounds(area.removeFromLeft(juce::jmin(kSwitchWidth, area.getWidth())));
    key_.setBounds(area);
}

void DrumPadKeyRow::lookAndFeelChanged() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    key_.setColour(juce::Label::textColourId, colours.textMuted.interpolatedWith(colours.textPrimary, 0.2f));
}

void DrumPadKeyRow::paintOverChildren(juce::Graphics& g) {
    if (glow_ <= 0.0f)
        return;
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    const auto width = juce::jmin((float)key_.getWidth(),
                                  juce::GlyphArrangement::getStringWidth(key_.getFont(), key_.getText()) + 14.0f);
    const auto area = key_.getBounds().toFloat().removeFromRight(width).reduced(0.5f, 2.0f);
    g.setColour(accent.withAlpha(0.25f * glow_));
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(accent.withAlpha(glow_));
    g.drawRoundedRectangle(area, 4.0f, 1.5f);
}

} // namespace synth::ui
