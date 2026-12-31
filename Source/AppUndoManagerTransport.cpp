// Concern: AppUndoManager's transport (tempo, time signature, loop) undo step.
#include "AppUndoManager.h"
#include "AppUndoManagerStepLabels.h"
#include "Transport/TransportDoc.h"

namespace {

// Same firstPerform convention as MixerPanLawAction: the initial edit is already applied when the action is
// pushed, so the first perform() only registers it; undo applies `before`, redo applies `after`.
class TransportDocAction : public juce::UndoableAction {
public:
    TransportDocAction(std::function<void(const synth::TransportDoc&)> apply, const synth::TransportDoc& before,
                       const synth::TransportDoc& after)
        : apply(std::move(apply))
        , before(before)
        , after(after) {}

    bool perform() override {
        if (firstPerform) {
            firstPerform = false;
            return true;
        }
        apply(after);
        return true;
    }

    bool undo() override {
        apply(before);
        return true;
    }

    int getSizeInUnits() override { return 1; }

private:
    std::function<void(const synth::TransportDoc&)> apply;
    synth::TransportDoc before;
    synth::TransportDoc after;
    bool firstPerform = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TransportDocAction)
};

// The song key counts: patterns and note effects can follow it.
bool sameButForRanges(synth::TransportDoc a, const synth::TransportDoc& b) {
    a.loopStartBeat = b.loopStartBeat;
    a.loopEndBeat = b.loopEndBeat;
    a.loopEnabled = b.loopEnabled;
    a.punchStartBeat = b.punchStartBeat;
    a.punchEndBeat = b.punchEndBeat;
    a.punchEnabled = b.punchEnabled;
    return a == b;
}

} // namespace

// A tempo, signature or loop edit changes what the saved project holds, so it goes through the undo manager:
// that bumps the edit serial, the one dirty-state funnel.
// With `joinPreviousStep` the edit joins the latest step instead of opening its own, so one Cmd+Z undoes both (a tap
// tempo series is one step); the caller only passes it while that latest step is its own.
void AppUndoManager::recordTransportChange(std::function<void(const synth::TransportDoc&)> apply,
                                           const synth::TransportDoc& before, const synth::TransportDoc& after,
                                           bool joinPreviousStep) {
    if (before == after)
        return;
    beforeEdit();

    if (joinPreviousStep)
        editSerialAtRestore_ = -1; // an edit has begun, as beginTransaction() says; the transaction stays open
    else
        beginTransaction();
    const auto label = undo_label::forTransport(before, after);
    performAction(new TransportDocAction(std::move(apply), before, after), label, !sameButForRanges(before, after));
}
