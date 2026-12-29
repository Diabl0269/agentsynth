#include "CardKeyPickers.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponent.h"
#include "Modules/ModuleBase.h"
#include "SoundBrowser/KeyAuditionSound.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardWidgets/PitchKeyPill.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Layout/KeyPicker/KeyAuditioner.h"

namespace synth::ui {

namespace {

constexpr int kMiddleC = 60;

PitchKeyPill* pillOf(const ModuleComponent& card) {
    auto* body = card.getCardBody();
    return body != nullptr ? dynamic_cast<PitchKeyPill*>(body->findWidget(pitch_key_ids::kSwitch)) : nullptr;
}

} // namespace

void wireDefaultKeyAudition(KeyAuditioner& auditioner, AudioEngine& engine, juce::ApplicationProperties* props) {
    auditioner.setSettings(props != nullptr ? props->getUserSettings() : nullptr);
    auditioner.playDefaultSound = [&engine](const std::vector<int>& pitches) {
        synth::soundbrowser::playKeyAuditionSound(engine.getSoundPreview(), pitches);
    };
    auditioner.stopDefaultSound = [&engine] { engine.getSoundPreview().stop(); };
    auditioner.isPlaybackRunning = [&engine] { return engine.getTransport().getPositionSnapshot().playing; };
}

std::function<void(const std::function<void()>& edit)> oneUndoStep(GraphEditor& editor) {
    juce::Component::SafePointer<GraphEditor> safe(&editor);
    return [safe](const std::function<void()>& edit) {
        auto* undo = safe != nullptr ? safe->getUndoManager() : nullptr;
        if (undo == nullptr) {
            edit();
            return;
        }
        auto& graph = safe->getAudioEngine().getGraph();
        undo->captureBeforeState(graph);
        edit();
        undo->pushSnapshotFromCapture(graph);
    };
}

// The card body can be rebuilt under a new layout, which makes a new pill: it is wired the first time it is seen.
void pollPitchKeyPill(ModuleComponent& card, GraphEditor& editor) {
    auto* pill = pillOf(card);
    if (pill == nullptr)
        return;
    auto& engine = editor.getAudioEngine();
    if (!pill->recordEdit) {
        pill->recordEdit = oneUndoStep(editor);
        wireDefaultKeyAudition(pill->getPicker().getAuditioner(), engine, editor.getModDot().host.appProperties);
    }
    pill->refresh(engine.getTransport().getDocumentState().songKey);
}

float modRingTravel(const ModuleComponent& card, const juce::String& paramId) {
    auto* module = dynamic_cast<ModuleBase*>(card.getModule());
    if (module == nullptr || module->getPitchKey() == nullptr || paramId != module->getPitchKey()->pitchParamId())
        return 1.0f;
    const auto* knob = dynamic_cast<const juce::RangedAudioParameter*>(findParameterByID(module, paramId));
    const float span = knob != nullptr ? knob->getNormalisableRange().getRange().getLength() : 0.0f;
    return span > 0.0f ? module->getPitchKey()->semitonesPerCv() / span : 1.0f;
}

float landedModSignal(const ModuleComponent& card, const juce::String& paramId, float signal) {
    const float travel = signal * modRingTravel(card, paramId);
    const auto* pill = pillOf(card);
    const auto* module = dynamic_cast<const ModuleBase*>(card.getModule());
    if (pill == nullptr || module == nullptr || module->getPitchKey() == nullptr)
        return travel;
    const auto& pitchKey = *module->getPitchKey();
    const float moved = signal * pitchKey.semitonesPerCv();
    if (paramId != pitchKey.pitchParamId() || moved == 0.0f)
        return travel;
    const int held = pitchKey.lastHeldNote() >= 0 ? pitchKey.lastHeldNote() : kMiddleC;
    return travel * snapPitchMovement(held, moved, pill->landingKey()) / moved;
}

} // namespace synth::ui
