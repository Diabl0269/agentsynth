// Concern: the Audio tab's Outputs section -- the output channel switches.
#include "UI/Settings/AudioSettingsTab/AudioOutputsSection.h"

#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"

AudioOutputsSection::AudioOutputsSection(juce::AudioDeviceManager& deviceManager)
    : deviceManager_(deviceManager) {
    none_.setText("No output device is open.", juce::dontSendNotification);
    addChildComponent(none_);
    refresh();
}

int AudioOutputsSection::preferredHeight(int) const {
    // The empty note ends its section, so it has no bottom padding.
    return switches_.empty() ? kPad + kRowHeight : kPad * 2 + (int)switches_.size() * kRowHeight;
}

juce::String AudioOutputsSection::summary() const {
    int on = 0;
    for (const auto& toggle : switches_)
        on += toggle->getToggleState() ? 1 : 0;
    return switches_.empty() ? juce::String() : juce::String(on) + " of " + juce::String((int)switches_.size()) + " on";
}

void AudioOutputsSection::refresh() {
    auto* device = deviceManager_.getCurrentAudioDevice();
    rebuild(device != nullptr ? device->getOutputChannelNames() : juce::StringArray(),
            device != nullptr ? device->getActiveOutputChannels() : juce::BigInteger());
}

// The same channels keep their switches, so a flip glides and the keys stay on it.
void AudioOutputsSection::rebuild(const juce::StringArray& names, const juce::BigInteger& active) {
    bool same = !names.isEmpty() && names.size() == (int)switches_.size();
    for (int channel = 0; same && channel < names.size(); ++channel)
        same = switches_[(size_t)channel]->getButtonText() == names[channel];
    if (same) {
        for (int channel = 0; channel < names.size(); ++channel)
            switches_[(size_t)channel]->setToggleState(active[channel], juce::dontSendNotification);
        return;
    }
    switches_.clear();
    for (int channel = 0; channel < names.size(); ++channel) {
        auto toggle = std::make_unique<juce::ToggleButton>(names[channel]);
        toggle->getProperties().set(synth::ui::kSwitchToggleProperty, true);
        toggle->setToggleState(active[channel], juce::dontSendNotification);
        // Devices often name a channel "Output 3" already: read aloud once.
        toggle->setTitle(names[channel].startsWithIgnoreCase("Output") ? names[channel] : "Output " + names[channel]);
        toggle->setTooltip("Play sound on this output");
        toggle->onClick = [this, channel, raw = toggle.get()] { setChannel(channel, raw->getToggleState()); };
        addAndMakeVisible(*toggle);
        switches_.push_back(std::move(toggle));
    }
    none_.setVisible(switches_.empty());
    resized();
}

// The setup keeps explicit channels (not the device default) so the choice is what JUCE persists.
void AudioOutputsSection::setChannel(int channel, bool on) {
    auto setup = deviceManager_.getAudioDeviceSetup();
    if (auto* device = deviceManager_.getCurrentAudioDevice())
        if (setup.useDefaultOutputChannels)
            setup.outputChannels = device->getActiveOutputChannels();
    setup.useDefaultOutputChannels = false;
    setup.outputChannels.setBit(channel, on);
    if (setup.outputChannels.isZero()) {
        refresh(); // the last channel stays on
        return;
    }
    deviceManager_.setAudioDeviceSetup(setup, true);
}

void AudioOutputsSection::resized() {
    auto area = getLocalBounds().reduced(kPad);
    // The empty note takes a slot only while shown; preferredHeight() counts switches alone, so a hidden note's slot
    // would push the first switch down and the last one past the bottom edge (same rule as AudioInterfacesList).
    if (switches_.empty())
        none_.setBounds(area.getX(), area.getY(), area.getWidth(), kRowHeight); // runs into the unpadded bottom
    for (auto& toggle : switches_)
        toggle->setBounds(area.removeFromTop(kRowHeight));
}
