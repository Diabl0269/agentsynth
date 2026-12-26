// Concern: the Audio tab's MIDI section -- input switches, the output choice and the controllers caption.
#include "UI/Settings/AudioSettingsTab/AudioMidiSection.h"

#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"

AudioMidiSection::AudioMidiSection(AudioSettingsSource& source, const juce::StringArray& profiledControllers)
    : source_(source) {
    inputsNone_.setText("No MIDI inputs available", juce::dontSendNotification);
    addChildComponent(inputsNone_);
    outputLabel_.attachToComponent(&output_, true);
    output_.setTitle("MIDI output");
    output_.setTooltip("MIDI output");
    output_.onChange = [this] {
        const int id = output_.getSelectedId();
        source_.setMidiOutput(id > 0 && id <= (int)outputs_.size() ? outputs_[(size_t)id - 1].identifier
                                                                   : juce::String());
    };
    addAndMakeVisible(output_);

    addChildComponent(caption_);
    if (!profiledControllers.isEmpty()) {
        caption_.setText("Controllers: " + profiledControllers.joinIntoString(", ") +
                             ". These are opened as controllers whether or not they are on above; "
                             "turning one on only decides whether it also plays the patch.",
                         juce::dontSendNotification);
        caption_.setFont(juce::Font(juce::FontOptions(11.5f)));
        caption_.setMinimumHorizontalScale(1.0f); // wrap, don't squeeze
        caption_.setJustificationType(juce::Justification::topLeft);
        caption_.setVisible(true);
    }
    lookAndFeelChanged();
    refresh();
}

void AudioMidiSection::lookAndFeelChanged() {
    caption_.setColour(juce::Label::textColourId, findColour(juce::Label::textColourId).withAlpha(0.65f));
}

int AudioMidiSection::captionHeight(int width) const {
    if (!caption_.isVisible())
        return 0;
    return wrappedHeight(caption_.getText(), caption_.getFont(), width - 2 * kPad) + 8;
}

int AudioMidiSection::preferredHeight(int width) const {
    return kPad * 2 + juce::jmax(1, (int)switches_.size()) * kRowHeight + kRowHeight + captionHeight(width);
}

juce::String AudioMidiSection::summary() const {
    int on = 0;
    for (const auto& toggle : switches_)
        on += toggle->getToggleState() ? 1 : 0;
    return switches_.empty() ? juce::String("No MIDI inputs")
                             : juce::String(on) + " of " + juce::String((int)switches_.size()) + " inputs on";
}

// The same devices keep their switches, so a flip glides and the keys stay on it.
void AudioMidiSection::refreshInputSwitches() {
    const auto devices = source_.midiInputs();
    juce::StringArray ids;
    for (const auto& device : devices)
        ids.add(device.identifier + "\n" + device.name);
    if (ids == inputIds_) {
        for (size_t i = 0; i < switches_.size(); ++i)
            switches_[i]->setToggleState(devices[i].enabled, juce::dontSendNotification);
        return;
    }
    inputIds_ = ids;
    switches_.clear();
    for (const auto& device : devices) {
        auto toggle = std::make_unique<juce::ToggleButton>(device.name);
        toggle->getProperties().set(synth::ui::kSwitchToggleProperty, true);
        toggle->setToggleState(device.enabled, juce::dontSendNotification);
        toggle->setTitle("MIDI input " + device.name);
        toggle->setTooltip("Play the patch from this MIDI device");
        toggle->onClick = [this, id = device.identifier, raw = toggle.get()] {
            source_.setMidiInputEnabled(id, raw->getToggleState());
        };
        addAndMakeVisible(*toggle);
        switches_.push_back(std::move(toggle));
    }
}

void AudioMidiSection::refresh() {
    refreshInputSwitches();
    inputsNone_.setVisible(switches_.empty());

    outputs_ = source_.midiOutputs();
    output_.clear(juce::dontSendNotification);
    output_.addItem("No MIDI output", 1000000);
    int selected = 1000000;
    for (size_t i = 0; i < outputs_.size(); ++i) {
        output_.addItem(outputs_[i].name, (int)i + 1);
        if (outputs_[i].enabled)
            selected = (int)i + 1;
    }
    output_.setSelectedId(selected, juce::dontSendNotification);
    resized();
}

void AudioMidiSection::resized() {
    auto area = getLocalBounds().reduced(kPad);
    if (inputsNone_.isVisible()) // a hidden note takes no row, or the output picker gets squeezed out
        inputsNone_.setBounds(area.removeFromTop(kRowHeight));
    for (auto& toggle : switches_)
        toggle->setBounds(area.removeFromTop(kRowHeight));
    auto row = area.removeFromTop(kRowHeight);
    row.removeFromLeft(kLabelWidth);
    output_.setBounds(row.reduced(0, 2));
    if (caption_.isVisible())
        caption_.setBounds(area.removeFromTop(captionHeight(getWidth())).reduced(0, 4));
}
