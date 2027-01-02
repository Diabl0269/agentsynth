// DrumMachineKit.cpp -- when the open clip plays a Drum Kit, its pads decide the rows: a pad that is switched off has
// no row (its hits still play), and the "Show all" toggle switches the hidden pads back on and, pressed again, hides
// the same pads again.
// docs/timeline/drum-machine.md#a-drum-kits-pads-as-rows.

#include "DrumMachineComponent.h"
#include "UI/Chrome/ColourPickerPopup.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadShown.h"

namespace synth::ui {

// Re-reads the owner's answer. True when it changed what the rows should be.
bool DrumMachineComponent::pullKitRows() {
    KitRows fresh;
    const bool has = kitRowsProvider && kitRowsProvider(fresh);
    const bool changed = has != hasKit_ || (has && fresh != kitRows_);
    noteRowColours(has && hasKit_ ? fresh : KitRows());
    hasKit_ = has;
    kitRows_ = has ? std::move(fresh) : KitRows();
    labels_.setKit(has ? &kitRows_ : nullptr); // the row names light with the kit's hits
    refreshShowAllButton();
    return changed;
}

// A closed grid takes the clip's kit before it answers: the kit words Show all, whose width moves the switch.
juce::Rectangle<int> DrumMachineComponent::viewSwitchBoundsFor(synth::ClipId id) {
    if (!isOpen()) {
        clipId_ = id; // kitRowsProvider answers for the grid's clip
        pullKitRows();
        clipId_ = {};
    }
    layoutToolbar();
    return viewSwitch_.getBounds();
}

void DrumMachineComponent::refreshKitRows() {
    if (!isOpen())
        return;
    if (!pullKitRows()) {
        refreshPassMarks(false); // the kit's Density and Variation, a cable on them, and the pass
        return;
    }
    syncLanes(true);
    layoutRows();
    refreshClipExtras();
    refreshLane();
    repaint();
}

// A frame of a colour glide: everything that shows a row's colour is redrawn, the hit values untouched.
void DrumMachineComponent::recolourRows() {
    pushRowsToLabels();
    for (auto& band : bands_)
        band.lane->setColour(drawnRowColour(selectedPitch_));
    repaint();
}

// The picker writes to the kit only; the timer brings the rows, like a change made on the card.
void DrumMachineComponent::openRowColourPicker(int pitch, std::optional<juce::Rectangle<int>> screenAnchor) {
    const auto pads = kitRows_.shownPadsOn(pitch);
    if (!hasKit_ || pads.empty() || !kitRows_.makeColourPicker)
        return;
    ColourPickerPopup::show(kitRows_.makeColourPicker(pads), screenAnchor.value_or(getScreenBounds()), *this);
}

juce::String DrumMachineComponent::kitRowsCaption() const {
    if (!hasKit_)
        return {};
    const int shown = kitRows_.total - kitRows_.hiddenCount;
    auto text = juce::String(shown) + " of " + juce::String(kitRows_.total) + " drums";
    if (const auto more = showAllText(kitRows_.hiddenCount, kitRows_.revealedCount).caption; more.isNotEmpty())
        text += juce::String::fromUTF8(" \xC2\xB7 ") + more;
    return text;
}

// With a kit the button is the kit's Show all toggle, in the card chip's words: it works while a pad is hidden, and
// lit, while Show all can hide the pads it brought back again. Without one it is the General MIDI table's own toggle.
// Its width follows its text (the toolbar is laid out again when that changes).
void DrumMachineComponent::refreshShowAllButton() {
    const auto oldText = showAllButton_.getButtonText();
    if (!hasKit_) {
        showAllButton_.setButtonText("Show all drums");
        showAllButton_.setTitle("Show all drums");
        showAllButton_.setEnabled(true);
        showAllButton_.setToggleState(showAll_, juce::dontSendNotification);
        showAllButton_.setTooltip("Show every General MIDI drum as a row, not only the common ones");
    } else {
        const auto text = showAllText(kitRows_.hiddenCount, kitRows_.revealedCount);
        showAllButton_.setButtonText("Show all");
        showAllButton_.setTitle(text.enabled ? "Show all, " + kitRowsCaption() : "Show all, none hidden");
        applyShowAllChip(showAllButton_, text);
        showAllButton_.setTooltip(kitRowsCaption() + ". " + text.tooltip);
    }
    if (showAllButton_.getButtonText() != oldText)
        layoutToolbar();
}

} // namespace synth::ui
