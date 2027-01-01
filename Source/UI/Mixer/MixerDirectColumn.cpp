// Concern: MixerDirectColumn's "Make channel" resolution and enablement.
#include "MixerDirectColumn.h"
#include "UI/Theme/CardDepth.h"
#include "UI/Theme/ControlEdge.h"

#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MasterSplice.h"
#include "Modules/MasterModule.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

void MixerDirectColumn::setHeaderContextMenu(std::function<void(const juce::MouseEvent&)> callback) {
    header_.onContextMenu = std::move(callback);
}

MixerDirectColumn::MixerDirectColumn() {
    // grabAccessibilityFocus() grabs focus on `this` (Direct has no fader to
    // target) -- without a title, its default unspecified-role AccessibilityHandler reads nothing.
    setTitle("Direct");
    addAndMakeVisible(header_);
    header_.setDisplayName("Direct");
    header_.setKindMark(MixerColumnHeader::KindMark::Direct);
    header_.setRenameEnabled(false);     // Direct has no node, so no strip/macro name to write a rename to
    header_.setEditOnCanvasShown(false); // ...and nothing on the canvas to edit
    addAndMakeVisible(makeChannelButton_);
    // Explicit, rather than relying on Button::getButtonText()'s fallback (the ctor's
    // "Make channel" argument already IS the button text, but a title makes the AX handler's
    // getTitle() resolve directly instead of falling through ButtonAccessibilityHandler's own
    // getButtonText() fallback).
    makeChannelButton_.setTitle("Make channel");
    makeChannelButton_.setTooltip("Turn this input into a mixer channel");
    // MixerPanelComponent is the single focusable leaf -- see
    // MixerColumnComponent.cpp's ctor comment for why every child control does this.
    makeChannelButton_.setWantsKeyboardFocus(false);
    makeChannelButton_.onClick = [this] {
        const auto source = resolveDirectFeeder();
        if (source != juce::AudioProcessorGraph::NodeID{} && onMakeChannelRequested)
            onMakeChannelRequested(source);
    };
}

void MixerDirectColumn::configure(juce::AudioProcessorGraph& graph) {
    graph_ = &graph;
    refreshEnablement();
}

juce::AudioProcessorGraph::NodeID MixerDirectColumn::resolveDirectFeeder() const {
    if (graph_ == nullptr)
        return {};
    auto* master = synth::findMasterNode(*graph_);
    if (master == nullptr)
        return {};
    for (const auto& c : graph_->getConnections())
        if (c.destination.nodeID == master->nodeID && c.destination.channelIndex == MasterModule::kDirectLeft)
            return synth::resolveChannelSource(*graph_, {c.source.nodeID});
    return {};
}

void MixerDirectColumn::refreshEnablement() {
    makeChannelButton_.setEnabled(resolveDirectFeeder() != juce::AudioProcessorGraph::NodeID{});
}

bool MixerDirectColumn::isKeyboardFocusRingShown() const { return keyboardFocused_ && focusMarksShown(); }

void MixerDirectColumn::setKeyboardFocused(bool focused) {
    if (keyboardFocused_ == focused)
        return;
    keyboardFocused_ = focused;
    repaint();
}

void MixerDirectColumn::paint(juce::Graphics& g) {
    const auto bg = synth::theme::themeOf(*this).colors.surface;
    const auto border = synth::theme::controlEdge(synth::theme::themeOf(*this).colors, bg);
    g.setColour(bg);
    g.fillRect(getLocalBounds());
    g.setColour(border);
    g.drawRect(getLocalBounds(), 1);
    synth::theme::paintCardInnerShade(g, getLocalBounds().toFloat(), 0.0f, synth::theme::themeOf(*this)); // Rich only
}

void MixerDirectColumn::paintOverChildren(juce::Graphics& g) {
    if (isKeyboardFocusRingShown()) // the shared ring, as every strip draws it
        synth::ui::paintFocusRingAlways(g, getLocalBounds().toFloat(), *this);
}

void MixerDirectColumn::resized() {
    auto bounds = getLocalBounds().reduced(2);
    header_.setBounds(bounds.removeFromTop(24));
    makeChannelButton_.setBounds(bounds.removeFromTop(28).reduced(4, 2));
}

} // namespace synth::ui
