// MacroCardBetween.cpp -- the live wave of its first audio output that a folded module's face can show between its port
// names. The band's height and place, and the knobs that can stand there instead, are in MacroCardFace.cpp.
// MacroCardComponent is declared in MacroCardComponent.h. docs/layout/macro-cards.md#the-header.

#include "AudioEngine/AudioEngine.h"
#include "MacroCardComponent.h"
#include "MacroFaceGeometry.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/ModuleViews/ScopeComponent.h"

using Between = synth::MacroFaceHeader::Between;

// The wave is there while the face asks for it and the macro has an audio output. It listens to that output's own node,
// so a port that went or was swapped for another gets a new one.
void MacroCardComponent::syncWave() {
    const auto* macro = owner.getMacros().find(macroId);
    const auto* port =
        macro != nullptr && faceHeader().between == Between::Wave ? macro_face::firstAudioOutput(*macro) : nullptr;
    const auto nodeId = port != nullptr ? owner.getMacroController().resolveMemberNodeId(port->nodeUuid)
                                        : juce::AudioProcessorGraph::NodeID();
    auto* node = owner.getAudioEngine().getGraph().getNodeForId(nodeId);
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    if (module == nullptr || module->getVisualBuffer() == nullptr) {
        if (waveFade_ != nullptr)
            waveFade_->setShown(false);
        return;
    }
    if (wave_ == nullptr || waveProcessor_ != module) {
        dropWave();
        auto scope = std::make_unique<ScopeComponent>(*module->getVisualBuffer());
        scope->setComponentID("liveWave");
        scope->setTitle("Live wave");
        scope->setDescription("The sound leaving " + port->name + ", drawn live");
        wave_ = std::move(scope);
        waveNode_ = nodeId;
        waveProcessor_ = module;
        addChildComponent(*wave_);
        waveFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{wave_.get()});
    }
    waveFade_->setShown(true);
    wave_->setInterceptsMouseClicks(false, false); // a picture: a press on it is the card's
}

void MacroCardComponent::dropWave() {
    waveFade_.reset();
    wave_.reset();
    waveNode_ = {};
    waveProcessor_ = nullptr;
}
