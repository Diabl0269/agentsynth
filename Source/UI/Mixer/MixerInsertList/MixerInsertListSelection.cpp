// Concern: MixerInsertList's edits of several selected rows: which rows an edit reaches, and moving a block one step
// (docs/mixer/row-selection.md).
#include "MixerInsertList.h"

#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/InsertGap/InsertGapKeyboard.h"
#include "UI/Mixer/MixerRowLookGlide.h"
#include "UI/Mixer/MixerRowWash.h"
#include <algorithm>

namespace synth::ui {

void MixerInsertList::setSelectedRows(int first, int last) { wash_->setRange(first, last); }

float MixerInsertList::drawnRowOffset(int rowIndex) const { return lookGlide_->yOffsetFor(rowIndex); }

// A block takes the step its leading row could take alone; every row of it and the row it passes are one run.
bool MixerInsertList::canMoveRow(int rowIndex, int delta) const {
    const auto [first, last] = wash_->rowsActedOn(rowIndex);
    if (first == last)
        return moveFeasible(rowIndex, rowIndex + delta);
    const int passed = delta < 0 ? first - 1 : last + 1;
    if (!inSameRun(first, last) || !inSameRun(passed, delta < 0 ? last : first))
        return false;
    if (!hasSplits_)
        return moveFeasible(passed, delta < 0 ? last : first);
    return !(graph_ != nullptr && headIsSoundSource(juce::jmin(first, passed), last)) &&
           moveFeasible(delta < 0 ? first : last, passed);
}

bool MixerInsertList::moveRow(int rowIndex, int delta) {
    if (!canMoveRow(rowIndex, delta))
        return false;
    const auto [first, last] = wash_->rowsActedOn(rowIndex);
    const auto announce = onStepMove; // a move that goes through frees this list
    if (announce)
        announce(true);
    bool moved = false;
    if (first == last)
        moved = moveRowTo(rowIndex, rowIndex + delta);
    else if (hasSplits_)
        moved = moveBlockOnPath(first, last, delta);
    else // the row the block passes crosses it: one splice whatever the block's size
        moved = delta < 0 ? moveRowTo(first - 1, last) : moveRowTo(last + 1, first);
    if (!moved && announce)
        announce(false);
    return moved;
}

// On a split chain each row steps past the neighbour in turn, the leading one first: the neighbour could not always
// cross the block itself, since the block's far end may meet a merge. Once the leading row has passed, the neighbour
// has a single cable to it, so the rest always follow.
bool MixerInsertList::moveBlockOnPath(int first, int last, int delta) {
    std::vector<juce::AudioProcessorGraph::NodeID> block;
    for (int row = first; row <= last; ++row)
        block.push_back(entryForRow(row)->nodeId);
    const auto passed = entryForRow(delta < 0 ? first - 1 : last + 1)->nodeId;
    const auto [before, after] = delta < 0 ? runOrderAround(first - 1, last) : runOrderAround(last + 1, first);
    if (delta > 0)
        std::reverse(block.begin(), block.end());
    return mutateAndNotify(
        [&, before = before, after = after] {
            bool changed = false;
            for (const auto node : block) {
                const bool stepped = delta < 0 ? synth::moveInsertBefore(*graph_, node, passed, stripNodeId_)
                                               : synth::moveInsertAfter(*graph_, node, passed, stripNodeId_);
                if (!stepped)
                    break;
                changed = true;
            }
            if (changed && graphEditor_ != nullptr)
                synth::followReorderOnCanvas(*graphEditor_, before, after);
            return changed;
        },
        true);
}

} // namespace synth::ui
