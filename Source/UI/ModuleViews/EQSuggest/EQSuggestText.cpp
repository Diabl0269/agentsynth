#include "EQSuggestText.h"
#include "UI/Chrome/ShortcutHint/ShortcutHintText.h"
#include "UI/ModuleViews/FrequencyGrid.h"

namespace synth::ui {

namespace {
EqHintPart escapePart(const char* what) {
    return {hint::formatKeyCapTextForPlatform(juce::KeyPress(juce::KeyPress::escapeKey)), what};
}
} // namespace

juce::String suggestButtonText(EQSuggestModel::State state, double heardSeconds) {
    if (state == EQSuggestModel::State::Listening)
        return "Listening, " + juce::String((int)heardSeconds) + " s";
    return state == EQSuggestModel::State::Waiting ? "Waiting for sound" : "Suggest";
}

EqHint suggestListeningHint(EQSuggestModel::State state, const juce::String& playKey) {
    EqHint line;
    if (state == EQSuggestModel::State::Waiting) {
        line.parts.push_back({{}, "No sound yet"});
        if (playKey.isNotEmpty())
            line.parts.push_back({playKey, "plays the song"});
        line.parts.push_back(escapePart("stops waiting"));
    } else {
        line.parts = {{{}, "Listening to 8 seconds of this sound"}, escapePart("stops")};
    }
    return line;
}

EqHint suggestArrivedHint(int bands) {
    EqHint line;
    line.lead = juce::String(bands) + (bands == 1 ? " band suggested" : " bands suggested");
    line.parts = {{{}, "You hear it now"}, escapePart("drops it")};
    return line;
}

EqHint suggestAmountHint() {
    EqHint line;
    line.parts = {{{}, "At 0 % it lies on your curve. You hear the change as you drag."}};
    return line;
}

juce::String suggestNoteText(EQSuggestModel::Note note) {
    switch (note) {
    case EQSuggestModel::Note::SitsWell:
        return "Your curve already sits well here.";
    case EQSuggestModel::Note::Full:
        return "All 24 bands are in use. Remove one to make room for a suggestion.";
    case EQSuggestModel::Note::Frozen:
        return "This track is frozen, so its EQ does not play. Unfreeze it first.";
    case EQSuggestModel::Note::Muted:
        return "This EQ is muted. Unmute it to get a suggestion.";
    case EQSuggestModel::Note::Bypassed:
        return "This EQ is bypassed. Switch it on to get a suggestion.";
    case EQSuggestModel::Note::OtherWindow:
        return "Another window is trying a suggestion on this EQ.";
    }
    return {};
}

juce::String suggestedBandsText(const std::vector<EQSuggestModel::Offer>& offers, float amount) {
    juce::StringArray words;
    for (const auto& offer : offers) {
        const float gain = offer.band.gainDb * amount;
        words.add((gain > 0.0f ? "+" : "") + juce::String(gain, 1) + " dB at " +
                  FrequencyGrid::formatHzLabel(offer.band.freqHz));
    }
    return words.joinIntoString(", ");
}

} // namespace synth::ui
