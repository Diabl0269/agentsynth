#include "AI/MacroHeaderEdit.h"
#include "AI/QuickControls.h"
#include "AIChatComponent.h"

namespace synth {

// Concern: an answer that is words. A structured reply may carry its text in `answer`, beside a plan or instead of one,
// and a plan that would change nothing gets no card: the message is then plain text for the chat, its history and its
// export alike.

namespace {

const char* const kProposalLine = "Here is what I would change.";
const char* const kNothingToChange = "There is nothing to change in the project for this.";

// Whether the envelope names any edit at all. "replace" with nothing in it does (it empties the project); empty lists
// do not. An unknown key counts, so nothing this build cannot read is dropped as if it were empty.
bool namesAnEdit(const juce::var& plan) {
    const auto* object = plan.getDynamicObject();
    if (object == nullptr)
        return false;
    for (const auto& entry : object->getProperties()) {
        const auto& value = entry.value;
        if (entry.name == juce::Identifier("mode")) {
            if (value.toString() == "replace")
                return true;
            continue;
        }
        const bool empty = value.isVoid() || (value.isArray() && value.getArray()->isEmpty()) ||
                           (value.isString() && value.toString().trim().isEmpty());
        if (!empty && entry.name != juce::Identifier("suggestions"))
            return true;
    }
    return false;
}

} // namespace

// `live` false is a chat reopened: the plan may have been applied since, so a preview that finds nothing left to do
// says nothing about the answer, and only an envelope without an edit in it is text.
void AIChatComponent::presentPlan(MessageData& data, juce::var& plan, bool live) {
    if (plan.isVoid())
        return;
    if (auto* object = plan.getDynamicObject()) {
        const auto answer = object->getProperty("answer");
        object->removeProperty("answer");
        if (data.text.isEmpty() && answer.isString())
            data.text = answer.toString().trim();
    }
    const auto words = data.text == kProposalLine ? juce::String() : data.text;
    data.planJson = juce::JSON::toString(plan);
    if (namesAnEdit(plan)) {
        const bool changesNothing = attachPlanPreview(data, plan);
        if (data.planOk && data.text.isEmpty())
            data.text = kProposalLine;
        if (!live || !changesNothing)
            return;
    }
    // What was left out of the plan is why nothing is left of it: that is said rather than dropped with the card.
    const auto leftOut = data.planNotes.joinIntoString("\n");
    // Knobs that are all on the front, or a header that is there already: the plan's own sentence is the answer,
    // whatever the reply said it does.
    const auto alreadyThere = QuickControlsRequest::isIn(plan) || MacroHeaderRequest::isIn(plan)
                                  ? data.planPreviewLines.joinIntoString(" ")
                                  : juce::String();
    data.planJson = {};
    data.planOk = false;
    data.planApplied = false;
    data.place = nullptr;
    data.planPreviewLines = {};
    data.planRows = {};
    data.planPatchLines = 0;
    data.planNotes = {};
    data.planPlayed = juce::var();
    data.planSkippedCount = 0;
    data.planDetails = {};
    data.planEdits = nullptr;
    data.text = alreadyThere.isNotEmpty() ? alreadyThere
                : words.isNotEmpty()      ? words
                                          : kNothingToChange + (leftOut.isEmpty() ? juce::String() : "\n\n" + leftOut);
    plan = juce::var();
}

} // namespace synth
