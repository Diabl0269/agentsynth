#pragma once

#include "SongSteps.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

// A change asked for while a song builds (POST /v1/song/change, docs/ai/song-steps.md#steering-a-build): what the
// server answered, and the words the build card's offer says it in. Pure data, no UI and no network.
namespace synth::songsteps {

struct SongChange {
    struct Parts {
        juce::StringArray notes, sounds; // track names
        bool automation = false;
    };
    struct FromTo {
        juce::String from, to;
    };

    juce::String changeId; // empty when changesNothing
    bool changesNothing = false;
    juce::StringArray removed, added; // track names
    Parts redone, kept;
    juce::StringArray sectionsRemoved, sectionsAdded, sectionsChanged;
    std::optional<FromTo> tempo, key;
    int units = 0; // 0 = free
    double estimatedUsd = 0.0;
    bool planCharged = false; // working the change out already cost one use
    SongPlan plan;
    std::vector<StepInfo> steps;
};

/** Reads the `data` of a change answer. False, with `error` set, when it is not usable. */
bool parseSongChange(const juce::String& dataJson, SongChange& out, juce::String& error);

/** One line of the offer: a short label ("Remove") and what it covers. */
struct ChangeRow {
    juce::String label, value;
    bool operator==(const ChangeRow& other) const { return label == other.label && value == other.value; }
};

/** Remove, Add, Change, Redo and Keep, in that order, without the ones that say nothing. */
std::vector<ChangeRow> changeRows(const SongChange& change);

/** "Change it · 2 more uses", "Change it · Free". */
juce::String changeButtonText(int units);
/** "This needs 2 and you have 1 left." */
juce::String usesShortText(int needed, int left);
/** Why a change that changes nothing does nothing, read from `request` and the running plan. */
juce::String changesNothingText(const juce::String& request, const SongPlan& plan);
/** The label of a step of a changed song: "Rewriting Bass" for a part made again, the server's words otherwise. */
juce::String changeStepLabel(const StepInfo& step, const SongChange& change);
/** "Kit", "Kit and Bass", "Kit, Bass and Lead". */
juce::String joinNames(const juce::StringArray& names);

/** What the card says when the server refuses a change or its confirmation. */
struct ChangeRefusal {
    juce::String text;
    bool offerStays = false;  // the same offer can be pressed again
    bool canAskAgain = false; // "Try again" makes sense
    bool outOfUses = false;   // the account has too few uses
};
/** `confirming` = the refusal answered "Change it", not the message itself. */
ChangeRefusal changeRefusal(int httpStatus, const juce::String& code, bool confirming);

} // namespace synth::songsteps
