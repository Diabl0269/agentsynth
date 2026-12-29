// ModuleComponentSequencerCard.cpp -- the Sequencer and Poly Sequencer card's tie to its step grid view and its Key
// field: the grid edits the pattern itself, the card gives it the undo record and the height hooks, and the existing
// 15 Hz timer feeds it the playhead and the song key (no new Timer). docs/modules/sequencer-design.md#card.
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/AuditionMonitor.h"
#include "AudioEngine/ConnectionIndex.h"
#include "ModuleComponent.h"
#include "SoundBrowser/KeyAuditionSound.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include "UI/Layout/KeyPicker/KeyAuditioner.h"
#include "UI/Layout/PatternDrag.h"
#include "UI/ModuleViews/SequencerKey/SequencerKeyField.h"
#include "UI/ModuleViews/StepGrid/StepGridComponent.h"

namespace {

synth::ui::StepGridComponent* gridOf(synth::CardBody* body) {
    return body != nullptr ? dynamic_cast<synth::ui::StepGridComponent*>(body->findView(synth::CardView::StepGrid))
                           : nullptr;
}

synth::ui::SequencerKeyField* keyFieldOf(synth::CardBody* body) {
    return body != nullptr
               ? dynamic_cast<synth::ui::SequencerKeyField*>(body->findWidget(synth::sequencer_ids::kScaleRoot))
               : nullptr;
}

// Whether the sequencer's notes reach anything: it is not bypassed and its MIDI output is cabled to a module.
bool hasNoteDestination(AudioEngine& engine, const synth::SequencerModuleBase& sequencer,
                        juce::AudioProcessorGraph::NodeID nodeId) {
    if (sequencer.isBypassed())
        return false;
    const synth::ConnectionIndex index(engine.getGraph());
    for (const auto& connection : index.outOf(nodeId))
        if (connection.source.channelIndex == juce::AudioProcessorGraph::midiChannelIndex)
            return true;
    return false;
}

// A hovered key plays through the module's own note output, the path its step grid auditions with, and falls back to
// the default sound when nothing is cabled to hear it.
void wireSequencerKeyAudition(synth::ui::SequencerKeyField& key, juce::Component::SafePointer<ModuleComponent> card,
                              AudioEngine& engine, juce::ApplicationProperties* props) {
    auto& auditioner = key.getAuditioner();
    auditioner.setSettings(props != nullptr ? props->getUserSettings() : nullptr);
    auditioner.playDefaultSound = [&engine](const std::vector<int>& pitches) {
        synth::soundbrowser::playKeyAuditionSound(engine.getSoundPreview(), pitches);
    };
    auditioner.stopDefaultSound = [&engine] { engine.getSoundPreview().stop(); };
    auditioner.isPlaybackRunning = [&engine] { return engine.getTransport().getPositionSnapshot().playing; };
    auditioner.resolveTarget = [card, &engine]() -> synth::ui::KeyAuditioner::Target {
        auto* sequencer = card != nullptr ? dynamic_cast<synth::SequencerModuleBase*>(card->getModule()) : nullptr;
        if (sequencer == nullptr || !hasNoteDestination(engine, *sequencer, card->getNodeId()))
            return {};
        return {[card](int pitch, int velocity, bool on) {
                    auto* target =
                        card != nullptr ? dynamic_cast<synth::SequencerModuleBase*>(card->getModule()) : nullptr;
                    if (target == nullptr)
                        return;
                    if (on)
                        target->previewNotes(&pitch, 1, (float)velocity / 127.0f);
                    else
                        target->stopPreview();
                },
                [card, &engine](bool running) {
                    if (card == nullptr)
                        return;
                    if (running)
                        engine.getAuditionMonitor().begin(card->getNodeId());
                    else
                        engine.getAuditionMonitor().end();
                }};
    };
}

} // namespace

// A drag, key or menu pick in the grid is one undo step; a lane folding in or out re-measures the card every frame
// and asks the neighbours to make room once per direction.
void ModuleComponent::wireSequencerCard() {
    pollDrumSequencerCard();
    auto* grid = gridOf(cardBody_.get());
    if (grid == nullptr)
        return;
    juce::Component::SafePointer<ModuleComponent> safeThis(this);
    synth::ui::StepGridHooks hooks;
    hooks.recordEdit = [safeThis](const juce::var& before, const juce::var& after) {
        if (safeThis != nullptr && safeThis->undoManager != nullptr)
            safeThis->undoManager->recordNodeExtraStateChange(safeThis->owner.getAudioEngine().getGraph(),
                                                              safeThis->nodeId, before, after);
    };
    hooks.recordEditWithParameter = [safeThis](const juce::var& before, const juce::var& after,
                                               const juce::String& paramId, float oldValue, float newValue) {
        if (safeThis != nullptr && safeThis->undoManager != nullptr)
            safeThis->undoManager->recordNodeExtraStateAndParameterChange(safeThis->owner.getAudioEngine().getGraph(),
                                                                          safeThis->nodeId, before, after, paramId,
                                                                          oldValue, newValue);
    };
    hooks.layoutChanged = [safeThis] {
        if (safeThis != nullptr)
            safeThis->updateLayout();
    };
    hooks.makeRoom = [safeThis] {
        if (safeThis != nullptr)
            safeThis->owner.handleModuleResized(safeThis.getComponent());
    };
    hooks.turnPolyOn = [safeThis] {
        if (safeThis == nullptr)
            return;
        auto& polyChain = safeThis->owner.getPolyChain();
        if (const auto next = polyChain.monoNoteDestination(safeThis->nodeId))
            polyChain.turnPolyOn(next->node);
    };
    hooks.putInSong = [safeThis](juce::Component& button) {
        if (safeThis != nullptr && safeThis->owner.drumKit.putPatternInSong)
            safeThis->owner.drumKit.putPatternInSong(safeThis->nodeId, button);
    };
    hooks.songDragPayload = [uid = nodeId.uid] { return juce::var(synth::ui::makePatternPayload(uid)); };
    hooks.settings = owner.getModDot().host.appProperties;
    grid->setHooks(std::move(hooks));
}

// The card body can be rebuilt under a new layout, which makes a new grid and key field: wire each again the first
// tick it exists. A Poly Sequencer whose notes reach a one-note module says so (the grid's hint), checked on this tick
// so a cable, a Poly click or an undo shows or clears it within a frame. The key field's pick is one graph snapshot
// around all of its writes. The grid reads the song key from the same transport, so a key change repaints both on the
// same tick.
void ModuleComponent::pollSequencerCard() {
    pollDrumSequencerCard();
    auto& transport = owner.getAudioEngine().getTransport();
    if (auto* key = keyFieldOf(cardBody_.get())) {
        if (!key->hasRecordEdit()) {
            juce::Component::SafePointer<ModuleComponent> safeThis(this);
            key->setTransport(&transport);
            wireSequencerKeyAudition(*key, safeThis, owner.getAudioEngine(), owner.getModDot().host.appProperties);
            key->setRecordEdit([safeThis](const std::function<void()>& edit) {
                if (safeThis == nullptr || safeThis->undoManager == nullptr) {
                    edit();
                    return;
                }
                auto& graph = safeThis->owner.getAudioEngine().getGraph();
                safeThis->undoManager->captureBeforeState(graph);
                edit();
                safeThis->undoManager->pushSnapshotFromCapture(graph);
            });
        }
        key->refresh();
    }
    auto* grid = gridOf(cardBody_.get());
    if (grid == nullptr)
        return;
    if (!grid->hasHooks())
        wireSequencerCard();
    grid->setSongKey(transport.getDocumentState().songKey);
    grid->poll();
    if (auto* sequencer = dynamic_cast<synth::SequencerModuleBase*>(module);
        sequencer != nullptr && sequencer->isPoly()) {
        const auto next = owner.getPolyChain().monoNoteDestination(nodeId);
        grid->setMonoDestination(next.has_value() ? next->name : juce::String());
    }
}
