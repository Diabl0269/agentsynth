// AllEqsHostList.cpp -- what the EQ list shows and the edits it asks for.
#include "AllEqsHost.h"
#include "AllEqsTrackList.h"
#include "AllEqsWindow.h"
#include "AudioEngine/AudioEngine.h"
#include "EqDirectory.h"
#include "EqTickSwap.h"
#include "MacroSet.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ModuleBase.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Mixer/MixerInsertList/MixerChainAdd.h"
#include "UI/ModuleViews/EQCompare/EqCompareSource.h"

namespace synth::ui {

namespace {
/** Runs `use` on the project's document, or on an empty one when the canvas has no project around it. */
template <typename Use>
auto withDocument(const EqCompareSource* source, Use&& use) {
    if (const auto* doc = source != nullptr ? source->document() : nullptr)
        return use(*doc);
    const synth::TimelineDoc none;
    return use(none);
}
} // namespace

EqDirectory AllEqsHost::directory() {
    return withDocument(keys_.getEqCompareSource(), [this](const synth::TimelineDoc& doc) {
        return buildEqDirectory(editor_.getAudioEngine().getGraph(), doc, editor_.getMacros());
    });
}

juce::AudioProcessorGraph::Node::Ptr AllEqsHost::eqNode(const juce::String& eq) { return findEq(eq); }

juce::String AllEqsHost::editedEq() { return getEditedEq(); }

void AllEqsHost::editEq(const juce::String& eq) {
    showEq(eq);
    userSwitch_ = isUpdatePending() && pending_ == eq; // only a switch still to come carries the ticks
}

// The one place the ticks follow a switch: every way the user picks another EQ in the window ends in editEq(). A switch
// the project makes (a deletion, an undo) or a card opens with leaves them alone.
void AllEqsHost::carryTicksAcross(const juce::String& from, const juce::String& to) {
    const auto rows = directory();
    const auto stripOf = [&rows](const juce::String& eq) {
        const auto* row = rows.rowOfEq(eq);
        return row != nullptr ? row->strip : juce::String();
    };
    swapTicksForSwitch(*ticks_, stripOf(from), stripOf(to));
}

void AllEqsHost::addEq(const juce::String& strip) {
    if (undo_ == nullptr)
        return;
    auto& graph = editor_.getAudioEngine().getGraph();
    auto& macros = editor_.getMacros();
    // Asked for now: the list's rows may be older than the last edit.
    const auto mixer = withDocument(keys_.getEqCompareSource(), [&](const synth::TimelineDoc& doc) {
        return synth::buildMixerSnapshot(graph, doc, macros);
    });
    for (const auto& column : mixer.columns) {
        if (column.uuid != strip)
            continue;
        const auto chain = chainOf(column);
        const auto target = addAtEnd(&graph, chain);
        if (!target.has_value())
            return;
        const auto added = addToChain(editor_, *undo_, macros, chain, "Parametric EQ", *target);
        if (const auto* node = graph.getNodeForId(added))
            editEq(node->properties["uuid"].toString());
        return;
    }
}

void AllEqsHost::toggleEq(const juce::String& eq) {
    auto* node = findEq(eq);
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    if (module == nullptr)
        return;
    auto& graph = editor_.getAudioEngine().getGraph();
    if (undo_ != nullptr)
        undo_->captureBeforeState(graph);
    module->setBypassed(!module->isBypassed());
    if (undo_ != nullptr)
        undo_->pushSnapshotFromCapture(graph);
}

void AllEqsHost::changeListenerCallback(juce::ChangeBroadcaster* source) {
    if (source == scan_ && scan_ != nullptr)
        followScan();
    else
        refreshList();
}

void AllEqsHost::refreshList() {
    if (auto* window = getWindow()) {
        window->getShell().getList().refresh();
        window->getShell().getEditLine().refresh();
        window->getShell().refreshEmptyText();
        followScan();
    }
}

} // namespace synth::ui
