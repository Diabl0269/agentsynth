// The Launch Control XL 3's bytes, from Novation's programmer's reference guide (docs/control/
// midi-remote-launch-control-xl3.md#the-device names the pages).
#include "LaunchControlProtocol.h"

#include <array>
#include <initializer_list>

namespace synth::midi::lcxl {

namespace {

// The side buttons, in ControlIndex order from kPlay.
constexpr std::array<int, kControlCount - kPlay> kSideButtonCcs{116, 118, 106, 107, 103, 102, 65, 66};

constexpr std::array<juce::uint8, 5> kDeviceHeader{0x00, 0x20, 0x29, 0x02, 0x15};

juce::MidiMessage deviceSysex(std::initializer_list<int> body, const juce::String& text = {}) {
    std::vector<juce::uint8> bytes(kDeviceHeader.begin(), kDeviceHeader.end());
    for (const int byte : body)
        bytes.push_back(static_cast<juce::uint8>(byte & 0x7f));
    for (int i = 0; i < text.length(); ++i)
        bytes.push_back(static_cast<juce::uint8>(text[i] & 0x7f));
    return juce::MidiMessage::createSysExMessage(bytes.data(), static_cast<int>(bytes.size()));
}

// U+00C0 to U+017F with the accent dropped, one ASCII letter each.
constexpr const char* kUnaccented = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"
                                    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlL"
                                    "lLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
constexpr int kFirstAccented = 0xc0;
constexpr int kLastAccented = 0x17f;

} // namespace

MessageSpec specOf(int index) {
    MessageSpec spec;
    spec.type = MessageType::cc;
    spec.channel = index < kTopButton ? kPositionChannel : kButtonChannel;
    if (index < kFader)
        spec.number = kFirstKnobCc + index;
    else if (index < kTopButton)
        spec.number = kFirstFaderCc + index - kFader;
    else if (index < kBottomButton)
        spec.number = kTopButtonCc + index - kTopButton;
    else if (index < kPlay)
        spec.number = kBottomButtonCc + index - kBottomButton;
    else
        spec.number = kSideButtonCcs[static_cast<std::size_t>(index - kPlay)];
    return spec;
}

int indexOf(const MessageSpec& spec) noexcept {
    if (spec.type != MessageType::cc)
        return -1;
    const auto within = [&](int first, int count) { return spec.number >= first && spec.number < first + count; };
    if (spec.channel == kPositionChannel) {
        if (within(kFirstKnobCc, kStrips * kKnobRows))
            return kKnob + spec.number - kFirstKnobCc;
        return within(kFirstFaderCc, kStrips) ? kFader + spec.number - kFirstFaderCc : -1;
    }
    if (spec.channel != kButtonChannel)
        return -1;
    if (within(kTopButtonCc, kStrips))
        return kTopButton + spec.number - kTopButtonCc;
    if (within(kBottomButtonCc, kStrips))
        return kBottomButton + spec.number - kBottomButtonCc;
    for (std::size_t i = 0; i < kSideButtonCcs.size(); ++i)
        if (kSideButtonCcs[i] == spec.number)
            return kPlay + static_cast<int>(i);
    return -1;
}

bool isLaunchControl(const ControllerProfile& profile) {
    static const std::vector<std::uint8_t> kEnterDawMode{0xf0, 0x00, 0x20, 0x29, 0x02, 0x15, 0x02, 0x7f, 0xf7};
    return !profile.isVirtual() && !profile.isProtocolSurface() && profile.handshake.openMessage == kEnterDawMode;
}

juce::MidiMessage selectMode(int mode) { return juce::MidiMessage::controllerEvent(kDeviceChannel, kModeCc, mode); }

juce::MidiMessage faderPickupOff() { return juce::MidiMessage::controllerEvent(kDeviceChannel, kFaderPickupCc, 0); }

// RGB for every light, off included: a palette value would be a second way to say the same colour.
juce::MidiMessage light(int index, juce::Colour colour) {
    return deviceSysex(
        {0x01, 0x53, specOf(index).number, colour.getRed() >> 1, colour.getGreen() >> 1, colour.getBlue() >> 1});
}

juce::MidiMessage knobPosition(int index, int value7) {
    return juce::MidiMessage::controllerEvent(kPositionChannel, specOf(index).number, juce::jlimit(0, 127, value7));
}

juce::MidiMessage configureDisplay(int target, int arrangement, bool showsOnChange) {
    constexpr int kShowOnChange = 0x40;
    constexpr int kShowOnTouch = 0x20;
    return deviceSysex({0x04, target, arrangement | (showsOnChange ? kShowOnChange | kShowOnTouch : 0)});
}

juce::MidiMessage showDisplay(int target) { return deviceSysex({0x04, target, 0x7f}); }

juce::MidiMessage displayText(int target, int field, const juce::String& text) {
    return deviceSysex({0x06, target, field}, toScreenText(text));
}

juce::String toScreenText(const juce::String& text) {
    juce::String result;
    for (int i = 0; i < text.length() && result.length() < kScreenTextLength; ++i) {
        const auto c = static_cast<int>(text[i]);
        if (c >= 0x20 && c <= 0x7e)
            result += static_cast<char>(c);
        else if (c >= kFirstAccented && c <= kLastAccented)
            result += kUnaccented[c - kFirstAccented];
    }
    return result.trim();
}

} // namespace synth::midi::lcxl
