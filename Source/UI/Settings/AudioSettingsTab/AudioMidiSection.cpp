// Concern: the Audio tab's MIDI section -- input switches, the output choice and the controllers caption.
#include "UI/Settings/AudioSettingsTab/AudioMidiSection.h"

#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"

namespace {
constexpr int kOffsetWidth = 120;

void setOffset(synth::ui::CardStepper& field, int ms) {
    field.setValue(ms);
    field.setValueText((field.getValue() > 0 ? "+" : "") + juce::String(field.getValue()) + " ms");
}
// What a list of rows was built from: a port that became usable, or stopped being, needs its rows afresh.
juce::StringArray rowKeys(const std::vector<AudioMidiDevice>& devices) {
    juce::StringArray keys;
    for (const auto& device : devices)
        keys.add(device.identifier + "\n" + device.name + "\n" + device.blocked);
    return keys;
}

// A port that cannot be used keeps its row, switched off, with the reason in the row and in its tooltip.
void markBlocked(juce::ToggleButton& toggle, const AudioMidiDevice& device) {
    if (device.blocked.isEmpty())
        return;
    toggle.setButtonText(toggle.getButtonText() + " - " + device.blocked);
    toggle.setTooltip(device.blocked);
    toggle.setEnabled(false);
}
} // namespace

// One MIDI output's clock: the "Send clock" switch and how many ms later (or, negative, earlier) it is sent.
struct AudioMidiSection::ClockRow {
    explicit ClockRow(const juce::String& device)
        : toggle("Send clock to " + device)
        , offset("Clock offset for " + device) {}
    juce::ToggleButton toggle;
    synth::ui::CardStepper offset;
};

AudioMidiSection::~AudioMidiSection() = default;

juce::ToggleButton& AudioMidiSection::getClockSwitchForTest(int index) { return clockRows_[(size_t)index]->toggle; }

synth::ui::CardStepper& AudioMidiSection::getClockOffsetForTest(int index) { return clockRows_[(size_t)index]->offset; }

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
    return kPad * 2 + juce::jmax(1, (int)switches_.size()) * kRowHeight + kRowHeight +
           (int)clockRows_.size() * kRowHeight + captionHeight(width);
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
    const auto ids = rowKeys(devices);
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
        markBlocked(*toggle, device);
        addAndMakeVisible(*toggle);
        switches_.push_back(std::move(toggle));
    }
}

// As the inputs: the same devices keep their rows, so a flip glides and the keys stay on the switch or field.
void AudioMidiSection::refreshClockRows() {
    const auto devices = source_.midiClockOutputs();
    const auto ids = rowKeys(devices);
    if (ids != clockIds_) {
        clockIds_ = ids;
        clockRows_.clear();
        for (const auto& device : devices) {
            auto row = std::make_unique<ClockRow>(device.name);
            auto* raw = row.get();
            row->toggle.getProperties().set(synth::ui::kSwitchToggleProperty, true);
            row->toggle.setTitle("Send clock to " + device.name);
            row->toggle.setTooltip("Send the project's MIDI clock, Start and Stop to " + device.name +
                                   " so it follows the tempo");
            row->toggle.onClick = [this, raw, id = device.identifier] {
                raw->offset.setEnabled(raw->toggle.getToggleState());
                source_.setMidiClockOutput(id, raw->toggle.getToggleState());
            };
            row->offset.setRange(-AudioSettingsSource::kMaxClockOffsetMs, AudioSettingsSource::kMaxClockOffsetMs, 0);
            row->offset.setTypable(true);
            row->offset.setWidestValueText("-100 ms");
            row->offset.setTooltip("Send the clock to " + device.name +
                                   " this much later, or earlier when negative (no earlier than the audio delay)");
            const auto apply = [this, raw, id = device.identifier](int ms) {
                setOffset(raw->offset, ms);
                source_.setMidiClockOffset(id, raw->offset.getValue());
            };
            // The field has already moved to the new value when it reports a step.
            row->offset.onStep = [raw, apply](int) { apply(raw->offset.getValue()); };
            row->offset.onTypedValue = [raw, apply](const juce::String& text) {
                const auto number = text.upToFirstOccurrenceOf("ms", false, true).trim();
                const bool isNumber = number.containsAnyOf("0123456789") && number.containsOnly("+-0123456789");
                apply(isNumber ? number.getIntValue() : raw->offset.getValue());
            };
            markBlocked(row->toggle, device);
            addAndMakeVisible(row->toggle);
            addChildComponent(row->offset);
            row->offset.setVisible(device.blocked.isEmpty());
            clockRows_.push_back(std::move(row));
        }
    }
    for (size_t i = 0; i < clockRows_.size(); ++i) {
        clockRows_[i]->toggle.setToggleState(devices[i].enabled, juce::dontSendNotification);
        clockRows_[i]->offset.setEnabled(devices[i].enabled);
        setOffset(clockRows_[i]->offset, devices[i].clockOffsetMs);
    }
}

void AudioMidiSection::refresh() {
    refreshInputSwitches();
    inputsNone_.setVisible(switches_.empty());

    refreshClockRows();

    outputs_ = source_.midiOutputs();
    output_.clear(juce::dontSendNotification);
    output_.addItem("No MIDI output", 1000000);
    int selected = 1000000;
    for (size_t i = 0; i < outputs_.size(); ++i) {
        const auto& device = outputs_[i];
        output_.addItem(device.blocked.isEmpty() ? device.name : device.name + " - " + device.blocked, (int)i + 1);
        output_.setItemEnabled((int)i + 1, device.blocked.isEmpty());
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
    for (auto& clock : clockRows_) {
        auto line = area.removeFromTop(kRowHeight);
        if (clock->offset.isVisible())
            clock->offset.setBounds(line.removeFromRight(kOffsetWidth).reduced(0, 3));
        clock->toggle.setBounds(line.withTrimmedRight(kPad));
    }
    if (caption_.isVisible())
        caption_.setBounds(area.removeFromTop(captionHeight(getWidth())).reduced(0, 4));
}
