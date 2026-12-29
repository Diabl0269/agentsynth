// ModuleComponentDrumSequencerCard.cpp -- the Drum Sequencer card's tie to its view: the undo record, the height hooks
// and the Drum Kit its Midi Out reaches, whose pads name the rows and sound a click. Fed by the card's 15 Hz timer.
// docs/modules/drum-sequencer.md#the-card.
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponent.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/Graph/DrumSequencerLink.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadColour.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadShown.h"
#include "UI/Layout/PatternDrag.h"
#include "UI/ModuleViews/DrumSequencer/DrumSequencerCardView.h"

namespace {

// The kit's pads as rows, with the colour edits the drum machine's row menu offers.
bool fillKitRows(DrumKitModule* kit, synth::ui::KitRows& rows, AppUndoManager* undo, juce::AudioProcessorGraph& graph,
                 juce::ApplicationProperties* props) {
    if (kit == nullptr)
        return false;
    rows = synth::ui::kitRowsFor(*kit);
    synth::ui::addColourEdits(
        rows, [weak = juce::WeakReference<DrumKitModule>(kit)] { return weak.get(); }, undo, &graph,
        props != nullptr ? props->getUserSettings() : nullptr);
    return true;
}

// A clicked step sounds the shown pad on that note; with no kit there is nothing to hear it.
void auditionPad(DrumKitModule* kit, int pitch, bool on) {
    if (kit == nullptr || !on)
        return;
    if (const auto pads = synth::ui::kitRowsFor(*kit).shownPadsOn(pitch); !pads.empty())
        kit->auditionPad(pads.front());
}

} // namespace

// The kit is found again at every use: the cable, the kit or this card's own module may be gone by then. The body can
// be rebuilt under a new layout, which makes a new view: it is wired on the first tick it exists.
void ModuleComponent::pollDrumSequencerCard() {
    auto* view = synth::ui::drumSequencerViewOf(*this);
    if (view == nullptr)
        return;
    if (view->hasHooks()) {
        view->poll();
        return;
    }
    using Self = juce::Component::SafePointer<ModuleComponent>;
    const Self card(this);
    const auto kitNode = [card] {
        return card != nullptr ? synth::ui::kitPlayedBy(card->owner.getAudioEngine().getGraph(), card->nodeId)
                               : juce::AudioProcessorGraph::NodeID{};
    };
    const auto kitOf = [card, kitNode]() -> DrumKitModule* {
        auto* node = card != nullptr ? card->owner.getAudioEngine().getGraph().getNodeForId(kitNode()) : nullptr;
        return node != nullptr ? dynamic_cast<DrumKitModule*>(node->getProcessor()) : nullptr;
    };
    synth::ui::DrumSequencerCardHooks hooks;
    hooks.recordEdit = [card](const juce::var& before, const juce::var& after) {
        if (card != nullptr && card->undoManager != nullptr)
            card->undoManager->recordNodeExtraStateChange(card->owner.getAudioEngine().getGraph(), card->nodeId, before,
                                                          after);
    };
    hooks.layoutChanged = [card] {
        if (card != nullptr)
            card->updateLayout();
    };
    hooks.makeRoom = [card] {
        if (card != nullptr)
            card->owner.handleModuleResized(card.getComponent());
    };
    hooks.kitRows = [card, kitOf](synth::ui::KitRows& rows) {
        return card != nullptr && fillKitRows(kitOf(), rows, card->undoManager, card->owner.getAudioEngine().getGraph(),
                                              card->owner.getModDot().host.appProperties);
    };
    hooks.toggleShowAllPads = [card, kitOf] {
        if (auto* kit = kitOf())
            synth::ui::toggleShowAllPadsUndoably(card->undoManager, &card->owner.getAudioEngine().getGraph(), *kit);
    };
    hooks.setPadsShown = [card, kitNode, kitOf](const std::vector<int>& pads, bool shown) {
        auto* kit = kitOf();
        if (kit == nullptr || pads.empty())
            return;
        const auto apply = [card, kitOf, pads, shown] {
            if (auto* live = kitOf())
                synth::ui::setPadsShownUndoably(card->undoManager, &card->owner.getAudioEngine().getGraph(), *live,
                                                pads, shown);
        };
        const auto& first = kit->pad(pads.front());
        if (!shown && card->owner.drumKit.confirmHidePad)
            card->owner.drumKit.confirmHidePad(kitNode(), first.note, first.name, apply);
        else
            apply();
    };
    hooks.audition = [kitOf](int pitch, float, bool on) { auditionPad(kitOf(), pitch, on); };
    hooks.moduleIsLive = [card] {
        const auto* node =
            card != nullptr ? card->owner.getAudioEngine().getGraph().getNodeForId(card->nodeId) : nullptr;
        return node != nullptr && card->isBoundTo(node->getProcessor());
    };
    hooks.putInSong = [card](juce::Component& button) {
        if (card != nullptr && card->owner.drumKit.putPatternInSong)
            card->owner.drumKit.putPatternInSong(card->nodeId, button);
    };
    hooks.songDragPayload = [uid = nodeId.uid] { return juce::var(synth::ui::makePatternPayload(uid)); };
    hooks.undoManager = undoManager;
    hooks.settings = owner.getModDot().host.appProperties;
    view->setHooks(std::move(hooks));
}
