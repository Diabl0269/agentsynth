#include "EQCompareText.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"

namespace synth::ui {

juce::String compareButtonText(int ticked) {
    return ticked > 0 ? "Compare " + juce::String(ticked) : juce::String("Compare");
}

juce::String compareLabelText(const juce::StringArray& names, float frequencyHz) {
    auto who = names[0];
    if (names.size() > 1)
        who += " +" + juce::String(names.size() - 1);
    return who + ", " + describeFrequency(frequencyHz);
}

juce::String compareTipText(const juce::StringArray& names, const juce::String& edited, float lowHz, float highHz,
                            bool byKeyboard, bool full) {
    constexpr int kMostNames = 3;
    juce::StringArray who(names);
    if (who.size() > kMostNames) {
        const int rest = who.size() - (kMostNames - 1);
        who.removeRange(kMostNames - 1, rest);
        who.add(juce::String(rest) + " more tracks");
    }
    const auto last = edited.isNotEmpty() ? edited : juce::String("this EQ");
    const auto subject = who.joinIntoString(", ") + " and " + last;
    const auto from = describeFrequency(lowHz), to = describeFrequency(highHz);
    const auto where = from == to ? "around " + from : "from " + from + " to " + to;
    const auto next = full         ? juce::String("All 24 bands are in use.")
                      : byKeyboard ? juce::String("Return adds a band.")
                                   : juce::String("Double-click adds a band.");
    return subject + (names.size() == 1 ? " are both loud here, " : " are all loud here, ") + where + ". " + next;
}

juce::String trackCountText(int count) { return juce::String(count) + (count == 1 ? " track" : " tracks"); }

} // namespace synth::ui
