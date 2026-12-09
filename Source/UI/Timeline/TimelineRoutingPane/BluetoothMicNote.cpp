// Concern: the Bluetooth-microphone line of the routing pane's audio Input section.
#include "UI/Timeline/TimelineRoutingPane/BluetoothMicNote.h"

#include "AudioEngine/AudioBluetooth.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr float kFontHeight = 11.5f;
}

BluetoothMicNote::BluetoothMicNote() {
    setText(synth::audio::kBluetoothMicWarning, juce::dontSendNotification);
    setTitle("Bluetooth microphone warning");
    setComponentID("routingMicWarning");
    setFont(juce::Font(juce::FontOptions(kFontHeight)));
    setMinimumHorizontalScale(1.0f);
    setJustificationType(juce::Justification::topLeft);
    setBorderSize({});
    setInterceptsMouseClicks(false, false);
}

int BluetoothMicNote::layoutBelow(int x, int y, int width, int gap, float share) {
    if (!isVisible())
        return y;
    juce::AttributedString text;
    text.append(getText(), getFont());
    juce::TextLayout layout;
    layout.createLayout(text, (float)width);
    const int full = juce::roundToInt(std::ceil(layout.getHeight())) + 2;
    const float shown = share * fade_.progress();
    y += juce::roundToInt((float)gap * shown);
    setBounds(x, y, width, full);
    return y + juce::roundToInt((float)full * shown);
}

// Joining the pane sends no look-and-feel change, so the theme's colour is taken then too.
void BluetoothMicNote::parentHierarchyChanged() { lookAndFeelChanged(); }

void BluetoothMicNote::lookAndFeelChanged() {
    setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.warning);
}

} // namespace synth::ui
