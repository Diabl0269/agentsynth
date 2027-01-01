// SnapshotsCardModuleHost.cpp -- a module card as the host of its Snapshots button and panel. Nested in SnapshotsCard,
// which the card lets at its controls and its menus.
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/HostedSnapshots.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "SnapshotPanels.h"
#include "SnapshotsCard.h"
#include "SnapshotsHost.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/MidiRemote/MidiLearnableRegistry.h"

namespace synth::ui {

class SnapshotsCard::ModuleHost final : public SnapshotsHost {
public:
    ModuleHost(ModuleComponent& card, ModuleBase& module, ModuleSnapshots& snapshots)
        : card_(card)
        , module_(module)
        , snapshots_(snapshots) {}

    juce::Component& card() const override { return card_; }
    GraphEditor& editor() const override { return card_.owner; }
    AppUndoManager* undo() const override { return card_.undoManager; }
    Map map() override { return {card_.getNodeId(), &module_, &snapshots_, nullptr}; }
    juce::String title() const override { return card_.cardTitle(); }
    ModuleComponent* moduleCard() const override { return &card_; }

    juce::String key() const override {
        const auto id = card_.getNodeId();
        if (auto* node = SnapshotPanels::graphOf(editor()).getNodeForId(id))
            if (const auto uuid = node->properties["uuid"].toString(); uuid.isNotEmpty())
                return uuid;
        return "node:" + juce::String(id.uid);
    }

    std::vector<SnapshotKnobDisplay::Control> controls() const override {
        std::vector<SnapshotKnobDisplay::Control> controls;
        for (const auto& entry : card_.midiLearnableRegistry_->entries())
            if (entry.param != nullptr)
                controls.push_back({entry.component, entry.param, entry.paramId, entry.hosted, card_.getNodeId()});
        return controls;
    }

    // A blend's own writes reach no parameter listener, so what the card draws from a choice or a switch follows here.
    void relayOut() override {
        card_.refreshCardConditions();
        card_.syncLfoCustomSectionVisibility();
        if (!card_.updateLayoutGliding())
            editor().handleModuleResized(&card_);
    }

    juce::Point<float> glideOffset() const override { return editor().getCardGlide().offsetFor(card_.getNodeId().uid); }

    void focus(juce::Component* target) override { card_.focusForKeyboard(target != nullptr ? target : &card_); }

    bool canSave() const override {
        const auto* hosted = snapshots_.hosted();
        return hosted == nullptr || hosted->isBound();
    }
    const char* saveTip() const override { return actiontext::kSnapshotsTip; }
    const char* cannotSaveTip() const override { return actiontext::kSnapshotsNoPluginTip; }

    LeftOut leftOut() const override {
        const int count = snapshots_.hosted() != nullptr ? snapshots_.hosted()->numLeftOut() : 0;
        if (count == 0)
            return {};
        return {juce::String(count) + (count == 1 ? " setting does" : " settings do") + " not move with the ring",
                "The ring moves at most " + juce::String(HostedSnapshots::kMaxDriven) +
                    " of a plugin's settings. The rest stay where the plugin has them."};
    }

    void removeAll() override {
        if (auto* panels = SnapshotPanels::of(editor()))
            panels->removeSnapshots(card_.getNodeId());
    }

    void wireKnob(juce::Slider& knob, CardControlGestures& gestures, juce::RangedAudioParameter* param) override {
        card_.wireCardControlGestures(knob, gestures, param);
    }
    void showParamMenu(juce::RangedAudioParameter* param, std::optional<juce::Rectangle<int>> screenArea) override {
        card_.showAutomateMenuForSlider(param, screenArea);
    }
    void showMenu(juce::PopupMenu& menu, std::optional<juce::Rectangle<int>> screenArea) override {
        card_.menuAnchor_ = screenArea;
        card_.showContextMenuHook_(menu);
        card_.menuAnchor_.reset();
    }
    bool openModMenu(const juce::KeyPress& key, juce::Component& focused) override {
        return card_.openModMenuFromKey(key, focused);
    }
    juce::String armedParamId() const override { return card_.midiLearnArmedParamId_; }
    double armedSinceMs() const override { return card_.midiLearnArmedSinceMs_; }

    void glideCableEnds() override { card_.glideCableEnds(); }
    void syncParkedDots() override { card_.syncParkedDotButtons(); }

private:
    ModuleComponent& card_;
    ModuleBase& module_;
    ModuleSnapshots& snapshots_;
};

std::unique_ptr<SnapshotsCard> SnapshotsCard::createFor(ModuleComponent& card) {
    auto* module = dynamic_cast<ModuleBase*>(card.getModule());
    auto* snapshots = module != nullptr ? module->getSnapshots() : nullptr;
    if (snapshots == nullptr)
        return nullptr;
    return std::make_unique<SnapshotsCard>(std::make_unique<ModuleHost>(card, *module, *snapshots));
}

} // namespace synth::ui
