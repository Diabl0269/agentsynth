// KeepOutMenuItem.cpp -- the item is built for the knob's map as it is now and looks that map up again when picked: an
// undo or a deleted macro may have taken it away while the menu was open.
#include "KeepOutMenuItem.h"

#include "AudioEngine/AudioEngine.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/CardKeyPickers.h"
#include "UI/Layout/ActionTexts.h"
#include <optional>
#include <utility>

namespace synth::ui {

namespace {

std::optional<ModuleSnapshots::KeepOut> keepOutOf(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                                                  const juce::String& paramId) {
    auto* graphNode = editor.getAudioEngine().getGraph().getNodeForId(node);
    auto* snapshots = graphNode != nullptr ? snapshotsOf(graphNode->getProcessor()) : nullptr;
    return snapshots != nullptr ? snapshots->keepOutFor(paramId) : std::nullopt;
}

} // namespace

void appendKeepOutItem(juce::PopupMenu& menu, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                       const juce::String& paramId, std::function<bool()> stillThere) {
    const auto now = keepOutOf(editor, node, paramId);
    if (!now.has_value())
        return;
    juce::Component::SafePointer<GraphEditor> safe(&editor);
    const bool keepOut = !now->isOut;
    menu.addItem(actiontext::kKeepOutOfSnapshots, true, now->isOut,
                 [safe, node, paramId, keepOut, stillThere = std::move(stillThere)] {
                     if (safe == nullptr || !stillThere())
                         return;
                     if (const auto live = keepOutOf(*safe, node, paramId); live.has_value())
                         oneUndoStep (*safe)([&live, keepOut] { live->set(keepOut); });
                 });
}

} // namespace synth::ui
