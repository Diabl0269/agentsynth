// ModuleComponentCardView.cpp -- the optional panels a card can open (Show Scope, Show Response, Show
// Spectrum; on a Filter the last two are the icons on its picture): what a click on each toggle does, remembering the
// choice on the module, and reopening the panels when a card is built. ModuleComponent is declared in
// ModuleComponent.h; the rest of its implementation lives in the sibling ModuleComponent*.cpp units.
#include "ModuleComponent.h"
#include "ModuleComponentInternal.h"
#include "Modules/FilterModule.h"
#include "MorphShapesCard/MorphShapesCard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"

using namespace detail;

// The same address is not enough: an undo can build a new module where a removed one stood, and a card kept for it
// would later detach from the freed one's parameters. `live` must be a processor the graph holds right now.
bool ModuleComponent::isBoundTo(const juce::AudioProcessor* live) const {
    return live == module && serialOf(live) == moduleSerial_;
}

// The panel choices live on the module, not the card: a card is rebuilt on every graph reconcile, and
// the module is what the project saves (as the node's "cardView" key, see CardViewState).
void ModuleComponent::rememberCardView(const std::function<void(synth::CardViewState&)>& edit) {
    if (auto* modBase = dynamic_cast<ModuleBase*>(module)) {
        auto state = modBase->getCardViewState();
        edit(state);
        modBase->setCardViewState(state);
    }
}

// A panel that fades in and out (docs/layout/animation.md#fading-things-in-and-out): the card's height follows the
// fade (blockHeight), so the rows below it and the neighbours slide instead of jumping.
void ModuleComponent::attachBlockFade(synth::CardBlockFade& block, std::vector<juce::Component*> targets) {
    juce::Component::SafePointer<ModuleComponent> safeThis(this);
    block.attach(
        std::move(targets),
        [safeThis] {
            if (safeThis != nullptr)
                safeThis->updateLayout();
        },
        [safeThis] { // a fade-out has ended: the room the panel took goes back to the neighbours
            if (safeThis == nullptr)
                return;
            safeThis->updateLayout();
            safeThis->owner.handleModuleResized(safeThis.getComponent());
        });
}

int ModuleComponent::blockHeight(const synth::CardBlockFade& block, int full) const {
    return block.isAttached() ? block.height(full, settlingFootprint_) : full; // no fade: as tall as it is visible
}

// Neighbours make room once, for the final footprint, when a panel starts to open (the card is measured at that
// size for the call, then drops back to the fade's first frame), and again when a panel has closed.
void ModuleComponent::fadeBlock(synth::CardBlockFade& block, bool show) {
    block.setShown(show, settlingFootprint_, [this] { updateLayout(); }, [this] { owner.handleModuleResized(this); });
}

// The body of a click on the header's Show Scope chip, and of restoring it: one path, so a restored scope opens exactly
// as a clicked one does.
void ModuleComponent::setScopeShown(bool show) {
    rememberCardView([show](synth::CardViewState& state) { state.showScope = show; });
    fadeBlock(scopeFade_, show); // the card's height changed: neighbours make room (a restore is ignored)
}

// Hiding the response view also hides and clears its spectrum backdrop, which is back to the card default. The
// picture is shown unless the module remembers it hidden: showing it again forgets the choice (the default), hiding it
// saves an explicit false so a reloaded project keeps it folded.
void ModuleComponent::setResponseShown(bool show, bool remember) {
    if (spectrumToggle != nullptr && !show) {
        spectrumToggle->setToggleState(false, juce::dontSendNotification);
        freqResponseComponent->setShowSpectrum(false);
    }
    if (remember)
        rememberCardView([show](synth::CardViewState& state) {
            if (show)
                state.showResponse.reset();
            else
                state.showResponse = false;
            if (!show)
                state.showSpectrum.reset();
        });
    fadeBlock(responseFade_, show);
}

void ModuleComponent::setSpectrumShown(bool show) {
    if (freqResponseComponent != nullptr)
        freqResponseComponent->setShowSpectrum(show);
    else if (eqCurveComponent != nullptr)
        eqCurveComponent->setShowSpectrum(show);
    rememberCardView([show](synth::CardViewState& state) { state.showSpectrum = show; });
}

// Reopens whatever the module remembers, through the same setters the toggles use. Called once at the end of
// the constructor, after every panel exists and has had its first layout. Absent means the defaults the
// constructor already set up (everything closed; the EQ's spectrum on), so a project that never saved a view
// changes nothing.
void ModuleComponent::restoreCardView() {
    auto* modBase = dynamic_cast<ModuleBase*>(module);
    if (modBase == nullptr)
        return;
    const auto state = modBase->getCardViewState();

    if (state.showScope && scopeToggle != nullptr) {
        scopeToggle->setToggleState(true, juce::dontSendNotification);
        setScopeShown(true);
    }
    // The Filter's picture starts shown (createFilterPicture); a project that hid it keeps it folded, at once.
    if (!state.responseShown() && freqResponseToggle != nullptr) {
        freqResponseToggle->setToggleState(false, juce::dontSendNotification);
        responseFade_.get()->snapTo(false);
        updateLayout();
    }
    if (morphCard_ != nullptr)
        morphCard_->sync();
    if (state.showSpectrum.has_value() && spectrumToggle != nullptr) {
        const bool spectrumOn = *state.showSpectrum && (eqCurveComponent != nullptr || state.responseShown());
        spectrumToggle->setToggleState(spectrumOn, juce::dontSendNotification);
        setSpectrumShown(spectrumOn);
    }
}
