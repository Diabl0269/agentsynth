// ModDotTabPanel.cpp -- docs/layout/cables.md#the-dot-on-a-closed-tab.

#include "ModDotTabPanel.h"

#include "KnobModSources.h"
#include "ModDotButton.h"
#include "ModDotController.h"
#include "ModDotPalette.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/ModuleViews/ModCurve/ModCurvePopover.h"
#include <algorithm>

namespace synth::ui {

ModDotTabPanel::ModDotTabPanel(GraphEditor& editor, ModDotController& controller,
                               juce::AudioProcessorGraph::NodeID card, int slot, juce::Component& anchor)
    : editor_(editor)
    , controller_(&controller)
    , card_(card)
    , slot_(slot)
    , anchor_(&anchor) {
    setComponentID("modDotTabPanel");
    setWantsKeyboardFocus(true); // a fallback target when a row it held goes away
    viewport_.setViewedComponent(&column_, false);
    viewport_.setScrollBarsShown(true, false);
    addAndMakeVisible(viewport_);
    if (auto* dot = dynamic_cast<ModDotButton*>(&anchor))
        dot->setMenuOpen(true);
    if (auto* component = cardComponent()) {
        name_ = component->parkedName(slot_);
        fallbackFocus_ = component->parkedFocusFallback(slot_);
        addGroups(component->parkedChannels(slot_));
    } else if (auto* snapshots = macroSnapshots()) {
        name_ = snapshots->button().getTitle();
        fallbackFocus_ = &snapshots->button();
        addGroups(snapshots->parkedChannels());
    }
    setTitle(titleText());
    layoutGroups();
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

ModDotTabPanel::~ModDotTabPanel() {
    juce::Desktop::getInstance().removeFocusChangeListener(this);
    // A panel reopened on the same dot is already up: leave the dot's ring and the focus to it.
    if (controller_ != nullptr && controller_->getTabPanel() != nullptr && controller_->getTabPanel() != this)
        return;
    if (auto* dot = dynamic_cast<ModDotButton*>(anchor_.getComponent()))
        dot->setMenuOpen(false);
    auto target = returnFocus_ != nullptr                      ? returnFocus_
                  : anchor_ != nullptr && anchor_->isVisible() ? anchor_
                                                               : fallbackFocus_;
    juce::MessageManager::callAsync([target] {
        if (target != nullptr && target->isShowing())
            target->grabKeyboardFocus();
    });
}

ModuleComponent* ModDotTabPanel::cardComponent() const {
    for (auto* component : editor_.getModuleComponents())
        if (component->getNodeId() == card_)
            return component;
    return nullptr;
}

SnapshotsCard* ModDotTabPanel::macroSnapshots() const {
    auto* panels = SnapshotPanels::of(editor_);
    return panels != nullptr && cardComponent() == nullptr ? panels->cardFor(card_) : nullptr;
}

std::vector<int> ModDotTabPanel::parkedChannels() const {
    if (const auto* component = cardComponent())
        return component->parkedChannels(slot_);
    const auto* snapshots = macroSnapshots();
    return snapshots != nullptr ? snapshots->parkedChannels() : std::vector<int>();
}

// One group per knob in `channels` that has a source and no group yet, kept in channel order.
void ModDotTabPanel::addGroups(const std::vector<int>& channels) {
    if (controller_ == nullptr)
        return;
    for (const int channel : channels) {
        const bool known =
            std::any_of(groups_.begin(), groups_.end(), [channel](const Group& g) { return g.channel == channel; });
        const auto target = knobModTarget(editor_, card_, channel);
        if (known || !target.valid() || knobModSources(editor_, card_, channel, true).empty())
            continue;
        Group group;
        group.channel = channel;
        group.page = std::make_unique<ModDotSourcesPage>(editor_, *controller_, card_, channel, target);
        auto* page = group.page.get();
        page->useAsGroup([this, channel] { openKnob(channel); });
        page->onHeightChanged = [this] { layoutGroups(); };
        page->onNavigateOut = [this, page](int direction) { step(*page, direction); };
        column_.addAndMakeVisible(*page);
        const auto at =
            std::find_if(groups_.begin(), groups_.end(), [channel](const Group& g) { return g.channel > channel; });
        groups_.insert(at, std::move(group));
    }
}

void ModDotTabPanel::syncFromGraph() {
    if (cardComponent() == nullptr && macroSnapshots() == nullptr) {
        dismiss();
        return;
    }
    for (auto& group : groups_)
        group.page->sync(/*fresh=*/false);
    const auto before = groups_.size();
    groups_.erase(std::remove_if(groups_.begin(), groups_.end(),
                                 [](const Group& g) { return g.page->rowCount() == 0 && !g.page->isAnimating(); }),
                  groups_.end());
    const auto channels = parkedChannels();
    addGroups(channels); // an undo can bring a knob's whole group back
    if (before != groups_.size())
        layoutGroups();
    if (groups_.empty() || channels.empty()) { // nothing left, or the tab came into view and took its dot
        dismiss();
        return;
    }
    repaint(); // the title's count
    if (auto* window = getTopLevelComponent();
        getPeer() != nullptr && getPeer()->isFocused() && !isModCurvePopoverOpen())
        if (auto* focused = juce::Component::getCurrentlyFocusedComponent();
            focused == nullptr || (focused != window && !window->isParentOf(focused)))
            focusFirstRow();
}

void ModDotTabPanel::setMaxHeight(int height) {
    maxHeight_ = height;
    layoutGroups();
}

void ModDotTabPanel::layoutGroups() {
    int total = 0;
    for (const auto& group : groups_)
        total += group.page->preferredHeight();
    total += kBottomPadding;
    const int wanted = kTitleHeight + total;
    const int height = maxHeight_ > 0 ? juce::jmin(wanted, maxHeight_) : wanted;
    setSize(kWidth, height);
    viewport_.setBounds(0, kTitleHeight, kWidth, juce::jmax(0, height - kTitleHeight));
    const int width = height < wanted ? kWidth - viewport_.getScrollBarThickness() : kWidth;
    column_.setSize(width, total);
    int y = 0;
    for (auto& group : groups_) {
        group.page->setBounds(0, y, width, group.page->preferredHeight());
        y += group.page->getHeight();
    }
    repaint();
}

void ModDotTabPanel::resized() { viewport_.setBounds(0, kTitleHeight, getWidth(), getHeight() - kTitleHeight); }

juce::String ModDotTabPanel::titleText() const {
    int rows = 0;
    for (const auto& group : groups_)
        rows += group.page->rowCount();
    return name_ + ": " + juce::String(rows) + (rows == 1 ? " modulation" : " modulations");
}

void ModDotTabPanel::paint(juce::Graphics& g) {
    g.setColour(modDotPaletteFor(*this).text);
    g.setFont(juce::Font(juce::FontOptions(13.0f, juce::Font::bold)));
    g.drawText(titleText(), juce::Rectangle<int>(0, 0, getWidth(), kTitleHeight).reduced(12, 0),
               juce::Justification::centredLeft, true);
}

// A heading: the knob's tab (or pad) comes into view and the knob takes the keys.
void ModDotTabPanel::openKnob(int channel) {
    auto* component = cardComponent();
    auto* snapshots = macroSnapshots();
    if (component == nullptr && snapshots == nullptr)
        return;
    if (snapshots != nullptr)
        snapshots->open(true, false);
    returnFocus_ = component != nullptr ? component->revealParkedKnob(channel) : snapshots->knobForChannel(channel);
    dismiss();
}

// Up past a heading goes to the group above's last row, Down past a last row to the next heading.
void ModDotTabPanel::step(const ModDotSourcesPage& from, int direction) {
    for (size_t i = 0; i < groups_.size(); ++i) {
        if (groups_[i].page.get() != &from)
            continue;
        if (direction > 0 && i + 1 < groups_.size())
            groups_[i + 1].page->focusFirst();
        else if (direction < 0 && i > 0)
            groups_[i - 1].page->focusLast();
        return;
    }
}

void ModDotTabPanel::focusFirstRow() {
    if (!groups_.empty())
        groups_.front().page->focusEntry();
}

void ModDotTabPanel::dismiss() {
    stopTimer();
    if (onDismiss)
        onDismiss();
}

bool ModDotTabPanel::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress::escapeKey)
        return false;
    if (isModCurvePopoverOpen()) {
        closeModCurvePopover();
        return true;
    }
    dismiss();
    return true;
}

// The panel's window becomes the key window a moment after it is shown, so focus is taken as soon as it can give it.
void ModDotTabPanel::parentHierarchyChanged() {
    if (getParentComponent() != nullptr) {
        focusTries_ = 0;
        startTimerHz(30);
    }
}

void ModDotTabPanel::timerCallback() {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if ((focused != nullptr && column_.isParentOf(focused)) || ++focusTries_ > 60) {
        stopTimer();
        return;
    }
    if (auto* peer = getPeer()) {
        if (!peer->isFocused())
            getTopLevelComponent()->toFront(true);
        else
            focusFirstRow();
    }
}

// The focused row is scrolled into view.
void ModDotTabPanel::globalFocusChanged(juce::Component* focused) {
    if (focused == nullptr || !column_.isParentOf(focused))
        return;
    const auto area = column_.getLocalArea(focused, focused->getLocalBounds());
    const int top = viewport_.getViewPositionY();
    if (area.getY() < top)
        viewport_.setViewPosition(0, area.getY());
    else if (area.getBottom() > top + viewport_.getViewHeight())
        viewport_.setViewPosition(0, area.getBottom() - viewport_.getViewHeight());
}

} // namespace synth::ui
