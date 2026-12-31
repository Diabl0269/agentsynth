#include "EqScanText.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"

namespace synth::ui {

juce::String scanButtonText(EqClashScan::State state, int percent) {
    switch (state) {
    case EqClashScan::State::Scanning:
        return juce::String(percent) + "%";
    case EqClashScan::State::Stale:
        return "Scan again";
    case EqClashScan::State::Idle:
    case EqClashScan::State::Done:
        break;
    }
    return "Scan song";
}

juce::String scanPlacesText(int places) {
    return juce::String(places) + (places == 1 ? " place in the song" : " places in the song");
}

juce::String scanCountText(const juce::String& track, const juce::String& edited, int places) {
    return scanPlacesText(places) + " where " + track + " clashes with " + edited;
}

juce::String scanResultText(const juce::String& edited, int tracks) {
    if (tracks == 0)
        return "Nothing clashes with " + edited;
    return juce::String(tracks) + (tracks == 1 ? " track clashes with " : " tracks clash with ") + edited;
}

juce::String scanBarsText(const synth::ClashPlace& place) {
    if (place.lastBar <= place.firstBar)
        return "Bar " + juce::String(place.firstBar);
    return "Bars " + juce::String(place.firstBar) + juce::String::fromUTF8("\xE2\x80\x93") +
           juce::String(place.lastBar);
}

juce::String scanLoudestText(const synth::ClashPlace& place) {
    return "loudest at " + describeFrequency(place.frequencyHz);
}

juce::String scanJumpText(const synth::ClashPlace& place) {
    return "Jump to b" + scanBarsText(place).substring(1); // "bars", inside a sentence
}

} // namespace synth::ui
