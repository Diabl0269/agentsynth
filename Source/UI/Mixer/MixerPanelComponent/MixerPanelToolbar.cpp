// Concern: MixerPanelToolbar's buttons -- the section toggles' state mirroring and the row layout.
#include "MixerPanelToolbar.h"

#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kButtonGap = 4;
constexpr int kGroupGap = 12;
constexpr int kSideInset = 4;

MixerSection sectionAt(size_t index) { return (MixerSection)(int)index; }
constexpr synth::theme::Icon kSectionIcons[MixerSectionLayout::kSectionCount] = {
    synth::theme::Icon::MixerInserts, synth::theme::Icon::MixerSends, synth::theme::Icon::MixerEq};
} // namespace

// Every button is a ToolbarButton in its compact inline layout with the neutral look (one 20 px chip
// holding icon and name); the section toggles light in the accent. Every button is its own Tab stop that
// acts on Return and Space; the focused column's keys stay with the panel because a key a button does not use bubbles
// up to it.
MixerPanelToolbar::MixerPanelToolbar() {
    setWantsKeyboardFocus(false);
    for (size_t i = 0; i < toggles_.size(); ++i) {
        auto& toggle = toggles_[i];
        toggle.setLook(ToolbarButtonLook::Neutral);
        toggle.onWidthChanged = [this] { resized(); };
        toggle.setIcon(kSectionIcons[i], ToolbarGroup::View);
        toggle.setClickingTogglesState(false); // the layout is the source of truth, see refresh()
        toggle.setWantsKeyboardFocus(true);
        toggle.setComponentID(juce::String("mixerSection:") + MixerSectionLayout::nameOf(sectionAt(i)));
        toggle.onClick = [this, i] {
            if (layout_ != nullptr)
                layout_->toggleHidden(sectionAt(i));
        };
        addAndMakeVisible(toggle);
    }
    addAndMakeVisible(paneButton_);
    paneButton_.setLayout(ToolbarButtonLayout::InlineCompact);
    for (auto* button : {&allEqsButton_, &resetMetersButton_, &addBusButton_}) {
        button->setLook(ToolbarButtonLook::Neutral);
        button->onWidthChanged = [this] { resized(); };
        button->setClickingTogglesState(false);
        button->setWantsKeyboardFocus(true);
        addAndMakeVisible(*button);
    }
    allEqsButton_.setIcon(synth::theme::Icon::ActionDetachWindow, ToolbarGroup::View);
    allEqsButton_.setComponentID("mixerAllEqs");
    allEqsButton_.setTooltip("All EQs: every track's EQ in one window");
    allEqsButton_.onClick = [this] {
        if (onAllEqs)
            onAllEqs(allEqsButton_);
    };
    resetMetersButton_.setIcon(synth::theme::Icon::MixerResetMeters, ToolbarGroup::Housekeeping);
    resetMetersButton_.setTooltip("Reset Meters: clear every channel's peak readout and the whole-song loudness");
    addBusButton_.setIcon(synth::theme::Icon::MixerAddBus, ToolbarGroup::Edit);
    addBusButton_.setTooltip("Add Bus: a bus channel (a group or send target)");
    setLabelsShown(true);
    resetMetersButton_.onClick = [this] {
        if (onResetMeters)
            onResetMeters();
    };
    addBusButton_.onClick = [this] {
        if (onAddBus)
            onAddBus();
    };
}

void MixerPanelToolbar::setLabelsShown(bool shown) {
    labelsShown_ = shown;
    for (size_t i = 0; i < toggles_.size(); ++i) {
        toggles_[i].setLayout(ToolbarButtonLayout::InlineCompact);
        toggles_[i].setLabel(MixerSectionLayout::nameOf(sectionAt(i)), shown);
    }
    for (auto* button : {&allEqsButton_, &resetMetersButton_, &addBusButton_}) {
        button->setLayout(ToolbarButtonLayout::InlineCompact);
        button->setLabel(button->getName(), shown);
    }
    resized();
}

void MixerPanelToolbar::setLayout(MixerSectionLayout& layout) {
    layout_ = &layout;
    refresh();
}

void MixerPanelToolbar::bindSidePane(SidePane& pane) {
    paneButton_.bind(&pane);
    resized();
}

void MixerPanelToolbar::refresh() {
    for (size_t i = 0; i < toggles_.size(); ++i) {
        const bool hidden = layout_ != nullptr && layout_->isHidden(sectionAt(i));
        toggles_[i].setToggleState(!hidden, juce::dontSendNotification);
        const auto base = juce::String(hidden ? "Show " : "Hide ") + MixerSectionLayout::nameOf(sectionAt(i));
        toggles_[i].setTooltip(
            formatShortcutHint(base, shortcutTextFor ? shortcutTextFor(sectionAt(i)) : juce::String()));
    }
}

void MixerPanelToolbar::resized() {
    auto area = getLocalBounds().withTrimmedBottom(1).reduced(kSideInset, 0);
    if (paneButton_.isVisible()) {
        paneButton_.setBounds(area.removeFromLeft(paneButton_.getPreferredWidth()));
        area.removeFromLeft(kGroupGap);
    }
    for (size_t i = 0; i < toggles_.size(); ++i) {
        toggles_[i].setBounds(area.removeFromLeft(toggles_[i].getEasedWidth()));
        area.removeFromLeft(kButtonGap);
    }
    if (dockBack_ != nullptr) {
        dockBack_->setBounds(area.removeFromRight(DockBackSlot::kButtonWidth));
        area.removeFromRight(kGroupGap);
    }
    addBusButton_.setBounds(area.removeFromRight(addBusButton_.getEasedWidth()));
    area.removeFromRight(kButtonGap);
    resetMetersButton_.setBounds(area.removeFromRight(resetMetersButton_.getEasedWidth()));
    area.removeFromRight(kButtonGap);
    allEqsButton_.setBounds(area.removeFromRight(allEqsButton_.getEasedWidth()));
}

void MixerPanelToolbar::paint(juce::Graphics& g) {
    g.fillAll(synth::theme::themeOf(*this).colors.bg0);
    g.setColour(synth::theme::themeOf(*this).colors.border);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
}

} // namespace synth::ui
