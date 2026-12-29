// EQSuggestText.h -- the words of the EQ window's Suggest: its button and its hint lines. Pure.
#pragma once

#include "EQSuggestModel.h"
#include "UI/ModuleViews/EQHints.h"

namespace synth::ui {

/** "Suggest", "Listening, 3 s" or "Waiting for sound". */
juce::String suggestButtonText(EQSuggestModel::State state, double heardSeconds);

/** While it listens: what to do and how to stop. `playKey` is empty in a plugin, where the host plays. */
EqHint suggestListeningHint(EQSuggestModel::State state, const juce::String& playKey);

/** "3 bands suggested", which side plays (nothing while `canHear` is false), and the key that drops them. */
EqHint suggestShowingHint(int bands, bool after, bool canHear);

/** What Amount does, while it moves. */
EqHint suggestAmountHint();

/** Why there is no suggestion. */
juce::String suggestNoteText(EQSuggestModel::Note note);

/** "-2.4 dB at 118 Hz, +1.5 dB at 3 kHz", for a screen reader. */
juce::String suggestedBandsText(const std::vector<EQSuggestModel::Offer>& offers, float amount);

} // namespace synth::ui
