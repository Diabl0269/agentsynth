#include "AppUndoManager.h"
#include "MixerColumnComponent.h"
#include "Modules/ChannelStripModule.h"
#include "UI/Layout/UIAnimation.h"

// A Stereo strip's pan mode (docs/mixer/mixer.md#stereo-pan-mode): two ticked items on the pan knob's right-click menu
// and on the channel menu the strip's Shift+F10 opens, one undo step per change, and the knob's tooltip and
// screen-reader description naming the mode. A Mono strip has no mode, so it shows neither.

namespace synth::ui {

ChannelStripModule* MixerColumnComponent::stereoStrip() const {
    if (graph_ == nullptr)
        return nullptr;
    auto* node = graph_->getNodeForId(nodeId_);
    auto* strip = node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
    return strip != nullptr && strip->getShape() == ChannelStripModule::Shape::Stereo ? strip : nullptr;
}

void MixerColumnComponent::appendStereoPanModeItems(juce::PopupMenu& menu) {
    const auto* strip = stereoStrip();
    if (strip == nullptr)
        return;
    const auto mode = strip->getStereoPanMode();
    // The column can be rebuilt (and freed) between the click and the choice, so the action re-checks it.
    juce::Component::SafePointer<MixerColumnComponent> safeThis(this);
    const auto choose = [safeThis](synth::StereoPanMode chosen) {
        return [safeThis, chosen] {
            if (safeThis != nullptr)
                safeThis->setStereoPanMode(chosen);
        };
    };
    menu.addSectionHeader("Stereo pan");
    menu.addItem("Move the whole sound", true, mode == synth::StereoPanMode::Whole,
                 choose(synth::StereoPanMode::Whole));
    menu.addItem("Balance (turn the other side down)", true, mode == synth::StereoPanMode::Balance,
                 choose(synth::StereoPanMode::Balance));
}

// Recorded like a rename: the strip's whole extra state before and after, so undo restores the mode and the audio
// thread glides to it through the matrix smoothers (ChannelStripModule::applyGainAndPan).
bool MixerColumnComponent::setStereoPanMode(synth::StereoPanMode mode) {
    auto* strip = stereoStrip();
    if (strip == nullptr || undoManager_ == nullptr || strip->getStereoPanMode() == mode)
        return false;
    const auto before = strip->getExtraState();
    strip->setStereoPanMode(mode);
    const auto after = strip->getExtraState();
    undoManager_->recordNodeExtraStateChange(*graph_, nodeId_, before, after);
    refreshPanTooltip();
    if (onMutated)
        onMutated();
    return true;
}

// The tooltip names the mode on a Stereo strip, so a user who hears a hard pan sum both sides can see why; the same
// words go to the screen reader as the knob's description.
void MixerColumnComponent::refreshPanTooltip() {
    juce::String lead = "Pan";
    juce::String description;
    if (const auto* strip = stereoStrip()) {
        const bool whole = strip->getStereoPanMode() == synth::StereoPanMode::Whole;
        lead = whole ? "Pan (moves the whole sound)" : "Pan (balance)";
        description = whole ? "Moves the whole sound" : "Balance: turns the other side down";
    }
    panSlider_->setTooltip(formatShortcutHint(lead + ": drag to change (Shift for fine)", panShortcutText_));
    panSlider_->setDescription(description);
}

} // namespace synth::ui
