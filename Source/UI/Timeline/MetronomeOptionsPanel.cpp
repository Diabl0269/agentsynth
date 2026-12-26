// MetronomeOptionsPanel.cpp -- the metronome options popover's controls and layout.
#include "MetronomeOptionsPanel.h"
#include "UI/Controls/FineDrag/FineDragSlider.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

namespace {

constexpr int kOptPad = 10;
constexpr int kOptGap = 8;
constexpr int kOptLabelHeight = 14;
constexpr float kOptLabelFont = 10.5f;

juce::StringArray clickSoundNames() {
    juce::StringArray names;
    for (int i = 0; i < kClickSoundCount; ++i)
        names.add(clickSoundName((ClickSound)i));
    return names;
}

} // namespace

MetronomeOptionsPanel::MetronomeOptionsPanel(const MetronomeOptions& initial, int countInBars)
    : options_(initial)
    , sound_("Click sound", clickSoundNames())
    , countIn_("Count-in", {"Off", "1 bar", "2 bars"}) {
    setTitle("Metronome options");
    for (auto* label : {&title_, &volumeLabel_, &volumeValue_, &soundLabel_, &countInLabel_}) {
        label->setInterceptsMouseClicks(false, false);
        label->setWantsKeyboardFocus(false);
        addAndMakeVisible(*label);
    }
    title_.setFont(theme::AppLookAndFeel::uiSemiBoldFont(13.0f));
    for (auto* label : {&volumeLabel_, &volumeValue_, &soundLabel_, &countInLabel_})
        label->setFont(theme::AppLookAndFeel::uiFont(kOptLabelFont));
    volumeValue_.setJustificationType(juce::Justification::centredRight);

    volume_ = std::make_unique<FineDragSlider>(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox);
    volume_->setComponentID("metronomeVolume");
    volume_->setRange(0.0, 100.0 * MetronomeOptions::kMaxVolume, 1.0);
    volume_->setValue(std::round(options_.volume * 100.0f), juce::dontSendNotification);
    volume_->setTitle("Click volume");
    volume_->setWantsKeyboardFocus(true);
    volume_->setTooltip("How loud the click is. 100% is the original level; drag with Shift for fine steps");
    volume_->onValueChange = [this] {
        options_.volume = (float)volume_->getValue() / 100.0f;
        changed();
    };
    addAndMakeVisible(*volume_);

    sound_.setComponentID("metronomeSound");
    sound_.setTooltip("The click's voice: Beep (the original), Wood block, Tick or Soft");
    sound_.setSelectedIndex((int)options_.sound, juce::dontSendNotification);
    sound_.onChange = [this](int index) {
        options_.sound = (ClickSound)index;
        changed();
    };
    addAndMakeVisible(sound_);

    countIn_.setComponentID("metronomeCountIn");
    countIn_.setTooltip("Bars of click before a take starts recording: Off, 1 bar or 2 bars");
    countIn_.setSelectedIndex(juce::jlimit(0, 2, countInBars), juce::dontSendNotification);
    countIn_.onChange = [this](int index) {
        if (onCountInChange)
            onCountInChange(index);
    };
    addAndMakeVisible(countIn_);

    addToggle(accent_, "metronomeAccent",
              "Beat 1 of each bar clicks higher and louder. Off: every beat sounds the same", options_.accentFirstBeat);
    accent_.onClick = [this] {
        options_.accentFirstBeat = accent_.getToggleState();
        changed();
    };
    addToggle(onlyRecording_, "metronomeOnlyRecording",
              "No click on plain Play; it clicks while a take records, and in the count-in",
              options_.onlyWhileRecording);
    onlyRecording_.onClick = [this] {
        options_.onlyWhileRecording = onlyRecording_.getToggleState();
        changed();
    };
    addToggle(halfBeat_, "metronomeHalfBeat", "A softer click halfway between every two beats, for a swung or odd feel",
              options_.halfBeat);
    halfBeat_.onClick = [this] {
        options_.halfBeat = halfBeat_.getToggleState();
        changed();
    };

    volumeValue_.setText(juce::String(juce::roundToInt(options_.volume * 100.0f)) + "%", juce::dontSendNotification);
    setSize(kWidth, 2 * kOptPad + 18 + kOptGap + kOptLabelHeight + 4 + 18 + 2 * (kOptGap + kOptLabelHeight + 4 + 24) +
                        kOptGap + 3 * (theme::AppLookAndFeel::kTogglePillHeight + 6));
    applyColours();
}

MetronomeOptionsPanel::~MetronomeOptionsPanel() = default;

void MetronomeOptionsPanel::setCountInBars(int bars) {
    countIn_.setSelectedIndex(juce::jlimit(0, 2, bars), juce::dontSendNotification);
}

void MetronomeOptionsPanel::addToggle(juce::ToggleButton& toggle, const char* id, const char* tip, bool on) {
    toggle.setComponentID(id);
    toggle.setTitle(toggle.getButtonText());
    toggle.setTooltip(tip);
    toggle.setClickingTogglesState(true);
    toggle.setToggleState(on, juce::dontSendNotification);
    setTogglePillStyle(toggle, true);
    addAndMakeVisible(toggle);
}

void MetronomeOptionsPanel::changed() {
    volumeValue_.setText(juce::String(juce::roundToInt(options_.volume * 100.0f)) + "%", juce::dontSendNotification);
    if (onChange)
        onChange(options_);
}

// A keyboard-opened popover starts on its first control, so Tab and the arrows work at once.
void MetronomeOptionsPanel::visibilityChanged() {
    if (!isShowing())
        return;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MetronomeOptionsPanel>(this)] {
        if (safe != nullptr && safe->isShowing())
            safe->volume_->grabKeyboardFocus();
    });
}

void MetronomeOptionsPanel::applyColours() {
    const auto& c = theme::themeOf(*this).colors;
    title_.setColour(juce::Label::textColourId, c.textPrimary);
    for (auto* label : {&volumeLabel_, &volumeValue_, &soundLabel_, &countInLabel_})
        label->setColour(juce::Label::textColourId, c.textMuted);
}

void MetronomeOptionsPanel::lookAndFeelChanged() { applyColours(); }

void MetronomeOptionsPanel::paint(juce::Graphics& g) { theme::fillPopoverContent(g, *this); }

void MetronomeOptionsPanel::resized() {
    auto area = getLocalBounds().reduced(kOptPad);
    title_.setBounds(area.removeFromTop(18));
    area.removeFromTop(kOptGap);
    auto volumeRow = area.removeFromTop(kOptLabelHeight);
    volumeValue_.setBounds(volumeRow.removeFromRight(40));
    volumeLabel_.setBounds(volumeRow);
    area.removeFromTop(4);
    volume_->setBounds(area.removeFromTop(18));
    area.removeFromTop(kOptGap);
    soundLabel_.setBounds(area.removeFromTop(kOptLabelHeight));
    area.removeFromTop(4);
    sound_.setBounds(area.removeFromTop(24));
    area.removeFromTop(kOptGap);
    countInLabel_.setBounds(area.removeFromTop(kOptLabelHeight));
    area.removeFromTop(4);
    countIn_.setBounds(area.removeFromTop(24));
    area.removeFromTop(kOptGap);
    for (auto* toggle : {&accent_, &onlyRecording_, &halfBeat_}) {
        const int pillWidth = theme::AppLookAndFeel::togglePillWidth(toggle->getButtonText());
        toggle->setBounds(area.removeFromTop(theme::AppLookAndFeel::kTogglePillHeight).removeFromLeft(pillWidth));
        area.removeFromTop(6);
    }
}

} // namespace synth::ui
