// MacroCardSnapshots.cpp -- the folded card's Snapshots button and panel: the shared ones every card has
// (UI/Graph/Snapshots/SnapshotsCard.h), over MacroSnapshotsHost. docs/modules/snapshots.md#on-a-macros-card.
#include "MacroCardComponent.h"
#include "MacroCardHeader.h"
#include "MacroFaceBodyHost.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/Snapshots/MacroSnapshotsHost.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"

namespace {
// A right press on the button is the card's, as on the chips beside it.
class MenuPress final : public juce::MouseListener {
public:
    explicit MenuPress(MacroCardComponent& card)
        : card_(card) {}
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isRightButtonDown())
            card_.mouseDown(e.getEventRelativeTo(&card_));
    }

private:
    MacroCardComponent& card_;
};
} // namespace

namespace synth::ui {

juce::Component& MacroSnapshotsHost::card() const { return card_; }

std::vector<SnapshotControl> MacroSnapshotsHost::controls() const { return card_.faceSnapshotControls(); }

void MacroSnapshotsHost::relayOut() { card_.faceContentChanged(); }

void MacroSnapshotsHost::focus(juce::Component* target) {
    card_.focusForKeyboard(target != nullptr ? *target : static_cast<juce::Component&>(editor_));
}

bool MacroSnapshotsHost::refusesEdit() const { return card_.faceRefusesEdit(); }

void MacroSnapshotsHost::showMenu(juce::PopupMenu& menu, std::optional<juce::Rectangle<int>> screenArea) {
    card_.showFaceMenu(menu, screenArea);
}

juce::String MacroSnapshotsHost::armedParamId() const {
    return nodeId() != NodeID() && card_.armedNode() == nodeId() ? card_.armedParamId() : juce::String();
}

double MacroSnapshotsHost::armedSinceMs() const { return card_.armedSinceMs(); }

SnapshotsCard* MacroSnapshotsHost::snapshotsOfMacro(GraphEditor& editor, const juce::String& macroId) {
    auto* card = editor.getMacroController().getMacroCard(macroId);
    return card != nullptr ? &card->getSnapshotsCard() : nullptr;
}

SnapshotsCard* MacroSnapshotsHost::snapshotsOn(juce::Component& component) {
    auto* card = dynamic_cast<MacroCardComponent*>(&component);
    return card != nullptr ? &card->getSnapshotsCard() : nullptr;
}

} // namespace synth::ui

void MacroCardComponent::makeSnapshots() {
    auto host = std::make_unique<synth::ui::MacroSnapshotsHost>(*this, owner, macroId);
    snapshotsHost_ = host.get();
    snapshots_ = std::make_unique<synth::ui::SnapshotsCard>(std::move(host));
    snapshotsHost_->attach(*snapshots_);
    snapshotsMenuPress_ = std::make_unique<MenuPress>(*this);
    snapshots_->button().addMouseListener(snapshotsMenuPress_.get(), false);
}

void MacroCardComponent::syncSnapshots() {
    snapshotsHost_->macrosChanged();
    const auto* macro = owner.getMacros().find(macroId);
    snapshots_->button().setTitle((macro != nullptr && macro->name.isNotEmpty() ? macro->name + " " : juce::String()) +
                                  "Snapshots");
    if (snapshots_->rebind())
        owner.notifyModuleContentChanged(); // its cables' ends
    snapshots_->syncPanel();
}

std::vector<synth::ui::SnapshotControl> MacroCardComponent::faceSnapshotControls() const {
    return faceHost_ != nullptr ? faceHost_->snapshotControls() : std::vector<synth::ui::SnapshotControl>();
}

void MacroCardComponent::focusForKeyboard(juce::Component& target) {
    if (focusForTest_ != nullptr)
        focusForTest_ = &target;
    else
        target.grabKeyboardFocus();
}

void MacroCardComponent::placeSnapshotsButton() {
    if (snapshots_ == nullptr)
        return;
    snapshots_->button().setBounds(synth::ui::cardHeaderChipBounds(getWidth(), snapshotsSlot(), headerCentreY()));
    snapshotsHost_->syncParkedDots();
}

int MacroCardComponent::snapshotsSlot() const {
    return editButton_ != nullptr ? macro_card::kEditSlot + 1 : macro_card::kEditSlot;
}

bool MacroCardComponent::pressSnapshotsDot(const juce::MouseEvent& e) {
    return e.mods.isLeftButtonDown() && !e.mods.isCommandDown() && snapshotsHost_->pressDot(e);
}
