// MacroSnapshotsHost.cpp -- see MacroSnapshotsHost.h. The gestures on the ring's knobs are in
// MacroSnapshotsHostGestures.cpp, what it asks of its card in MacroCardSnapshots.cpp.
#include "MacroSnapshotsHost.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Modules/Snapshots/MacroSnapshots.h"
#include "Modules/Snapshots/MacroSnapshotsModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "SnapshotPanels.h"
#include "SnapshotsCard.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/CableEndGlide.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Layout/ActionTexts.h"

namespace synth::ui {

namespace {
// Bypass and mute are switches of every module and no knob a snapshot would hold.
bool hasKnobsOfItsOwn(const juce::AudioProcessor& processor) {
    const auto& params = processor.getParameters();
    return std::any_of(params.begin(), params.end(), [](const auto* param) {
        const auto* withId = dynamic_cast<const juce::AudioProcessorParameterWithID*>(param);
        return withId == nullptr || (withId->paramID != "bypassed" && withId->paramID != "muted");
    });
}
} // namespace

MacroSnapshotsHost::MacroSnapshotsHost(MacroCardComponent& card, GraphEditor& editor, juce::String macroId)
    : card_(card)
    , editor_(editor)
    , macroId_(std::move(macroId)) {}

MacroSnapshotsHost::~MacroSnapshotsHost() = default;

AppUndoManager* MacroSnapshotsHost::undo() const { return editor_.getUndoManager(); }

// The panel holds the node it is bound to, so a node an undo or a load takes out of the graph lives until the panel has
// let go of its parameters.
SnapshotsHost::Map MacroSnapshotsHost::map() {
    auto* node = macroSnapshotsNode(SnapshotPanels::graphOf(editor_), editor_.getMacros(), macroId_);
    ModuleBase* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    if (module == nullptr) {
        if (draft_ == nullptr)
            draft_ = std::make_shared<MacroSnapshotsModule>();
        module = draft_.get();
    }
    const auto id = node != nullptr ? node->nodeID : NodeID();
    if (current_.module != module || current_.node != id) {
        current_ = {id, module, module->getSnapshots(), nullptr};
        if (node != nullptr)
            current_.keepAlive = std::make_shared<juce::AudioProcessorGraph::Node::Ptr>(node);
        else
            current_.keepAlive = draft_;
    }
    return current_;
}

juce::String MacroSnapshotsHost::title() const {
    const auto* macro = editor_.getMacros().find(macroId_);
    return macro != nullptr && macro->name.isNotEmpty() ? macro->name : juce::String("Macro");
}

juce::Point<float> MacroSnapshotsHost::glideOffset() const {
    return editor_.getCardGlide().offsetFor(CardGlideAnimator::macroKey(macroId_));
}

// ---- saving ----

void MacroSnapshotsHost::refresh() const {
    // A plugin that finishes loading tells no card of its macro, so a "no" is asked again.
    if (!std::exchange(stale_, false) && canSave_)
        return;
    const auto& graph = SnapshotPanels::graphOf(editor_);
    const auto& macros = editor_.getMacros();
    canSave_ = canSaveMacroSnapshots(graph, macros, macroId_);
    stay_.clear();
    for (const auto id : modulesWithoutSnapshots(graph, macros, macroId_))
        if (const auto* node = graph.getNodeForId(id); node != nullptr && hasKnobsOfItsOwn(*node->getProcessor()))
            stay_.add(editor_.getModuleTitle(id, node->getProcessor()));
    stay_.sortNatural();
}

bool MacroSnapshotsHost::canSave() const {
    refresh();
    return canSave_;
}

const char* MacroSnapshotsHost::saveTip() const { return actiontext::kMacroSnapshotsTip; }
const char* MacroSnapshotsHost::cannotSaveTip() const { return actiontext::kMacroSnapshotsNothingTip; }

SnapshotsHost::LeftOut MacroSnapshotsHost::leftOut() const {
    refresh();
    const auto* macro = current_.snapshots != nullptr ? current_.snapshots->macro() : nullptr;
    const int modules = stay_.size(), settings = macro != nullptr ? macro->leftOut().size() : 0;
    if (modules + settings == 0)
        return {};
    juce::StringArray what, why;
    if (modules > 0) {
        what.add(juce::String(modules) + (modules == 1 ? " module" : " modules"));
        why.add((modules == 1 ? "On its own knobs: " : "On their own knobs: ") + stay_.joinIntoString(", ") + ".");
    }
    if (settings > 0) {
        what.add(juce::String(settings) + (settings == 1 ? " setting" : " settings"));
        why.add("The ring moves only so many of a plugin's settings. The rest stay where the plugin has them.");
    }
    return {what.joinIntoString(" and ") + (modules + settings == 1 ? " does" : " do") + " not move with the ring",
            why.joinIntoString("\n")};
}

bool MacroSnapshotsHost::addFirst(juce::Point<float> at) {
    if (nodeId() != NodeID())
        return false;
    if (auto* panels = SnapshotPanels::of(editor_))
        panels->addToMacro(macroId_, at);
    return true;
}

void MacroSnapshotsHost::removeAll() {
    if (auto* panels = SnapshotPanels::of(editor_); panels != nullptr && nodeId() != NodeID())
        panels->removeSnapshots(nodeId());
}

void MacroSnapshotsHost::glideCableEnds() {
    if (nodeId() == NodeID())
        return;
    if (auto* memo = graph_editor_paint::CanvasMemo::of(editor_))
        memo->cableEndGlide().beginMove(card(), nodeId());
}

} // namespace synth::ui
