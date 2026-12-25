#include "GraphEditorShapedOutputs.h"

#include "GraphEditor.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/ShapedOutputRing.h"
#include "UI/ModuleViews/ModCurve/ModCurveEditTarget.h"
#include <map>

namespace synth::ui::shaped_outputs {

// The cable list is the canvas' memo, so this reads no graph of its own; a curve is read once per bent-or-not cable.
// The source jack is the visible one the card draws (a raw channel behind a mapped output is translated like the cable
// build does). A Macros card whose knob curve is bent adds a ring to that knob's jack on top of any bent cable.
void tick(GraphEditor& editor) {
    std::map<juce::uint32, std::map<int, ShapedOutput>> perCard;
    if (editor.showShapedOutputs) {
        for (const auto& cable : editor.buildVisibleCables()) {
            if (cable.kind != graph_editor_types::VisibleCable::Kind::AttenuverterChain)
                continue;
            ModCurveEditTarget target(editor, juce::AudioProcessorGraph::NodeID{cable.id.attenUid});
            if (const auto curve = target.read(); !curve.has_value() || curve->isLinear())
                continue;
            int jack = cable.id.srcPort;
            for (auto* card : editor.getModuleComponents())
                if (card != nullptr && card->getNodeId().uid == cable.id.srcUid)
                    if (auto* mb = dynamic_cast<ModuleBase*>(card->getModule()))
                        jack = mb->mapOutputChannel(cable.id.srcPort).visibleJackIndex;
            ++perCard[cable.id.srcUid][jack].cables;
        }
    }
    for (auto* card : editor.getModuleComponents()) {
        if (card == nullptr)
            continue;
        auto now = perCard[card->getNodeId().uid];
        if (editor.showShapedOutputs)
            if (const auto* macros = dynamic_cast<const MacroControlModule*>(card->getModule()))
                for (int i = 0; i < macros->getMacroCount(); ++i)
                    if (!macros->getMacroCurve(i).isLinear())
                        now[i].knobBent = true;
        card->setShapedOutputs(now, editor.showShapedOutputs);
    }
}

} // namespace synth::ui::shaped_outputs
