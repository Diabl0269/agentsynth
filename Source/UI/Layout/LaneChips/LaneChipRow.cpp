// LaneChipRow.cpp -- the chips' sizes and look (the card's toggle pill), the roving focus the row keeps for its one
// Tab stop, and the accessibility tree (a group of toggle buttons).
#include "LaneChipRow.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Graph/CardWidgets/CardTogglePill.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/RingStep.h"
#include "UI/Layout/TooltipHelpHandler.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {

constexpr int kChipGap = 3;
constexpr int kChipSidePadding = 7;
constexpr float kChipFontHeight = 12.0f;

} // namespace

LaneChipRow::LaneChipRow() {
    setTitle("Lanes");
    setTooltip("Lanes: Left/Right move, Home/End jump, Return shows or hides, Down/Esc to grid");
    setDescription("Choose which lanes show under the grid");
    setWantsKeyboardFocus(true);
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) {
        const auto* chip = chips_[getFocusedChip()];
        into.setProperty("ringed", chip != nullptr ? chip->getTitle() : juce::String());
    });
}

bool LaneChipRow::isReachable(int index) const {
    const auto* chip = chips_[index];
    return chip != nullptr && chip->isVisible() && chip->isEnabled();
}

int LaneChipRow::getFocusedChip() const {
    if (isReachable(focused_))
        return focused_;
    for (int i = focused_ + 1; i < chips_.size(); ++i)
        if (isReachable(i))
            return i;
    for (int i = focused_ - 1; i >= 0; --i)
        if (isReachable(i))
            return i;
    return -1;
}

void LaneChipRow::moveTo(int index) {
    if (index < 0 || index == focused_)
        return;
    focused_ = index;
    repaint();
}

void LaneChipRow::setLanes(const juce::StringArray& labels) {
    chips_.clear();
    for (int i = 0; i < labels.size(); ++i) {
        auto* chip = chips_.add(new juce::ToggleButton(labels[i]));
        chip->setTitle(labels[i] + " lane");
        chip->setTooltip("Show the " + labels[i] + " lane");
        chip->setClickingTogglesState(true);
        chip->setWantsKeyboardFocus(false);
        setTogglePillStyle(*chip, true);
        chip->onClick = [this, i] { toggled(i); };
        chip->addMouseListener(this, false);
        addAndMakeVisible(chip);
    }
    focused_ = juce::jlimit(0, juce::jmax(0, chips_.size() - 1), focused_);
    resized();
}

void LaneChipRow::setShown(int index, bool shown) {
    if (auto* chip = chips_[index])
        chip->setToggleState(shown, juce::dontSendNotification);
}

bool LaneChipRow::isShown(int index) const {
    const auto* chip = chips_[index];
    return chip != nullptr && chip->getToggleState();
}

// The keys act on the pressed chip from the press on, with either button.
void LaneChipRow::mouseDown(const juce::MouseEvent& e) {
    for (int i = 0; i < chips_.size(); ++i)
        if (e.eventComponent == chips_[i]) {
            focused_ = i;
            repaint();
        }
}

void LaneChipRow::toggled(int index) {
    focused_ = index;
    if (onToggle)
        onToggle(index, isShown(index));
    repaint();
}

// Chips take their text's width plus a little padding, left to right; the row never wraps (it is as wide as the
// grid beneath it).
void LaneChipRow::resized() {
    int x = 0;
    for (auto* chip : chips_) {
        const int width =
            theme::AppLookAndFeel::uiTextWidth(chip->getButtonText(), kChipFontHeight) + 2 * kChipSidePadding;
        chip->setBounds(x, 0, width, getHeight());
        x += width + kChipGap;
    }
}

void LaneChipRow::paintOverChildren(juce::Graphics& g) {
    if (!hasKeyboardFocus(false) || !focusMarksShown())
        return;
    if (const auto* chip = chips_[getFocusedChip()])
        paintFocusRingAlways(g, chip->getBounds().toFloat(), *this, (float)chip->getHeight() * 0.5f);
}

bool LaneChipRow::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown() || chips_.isEmpty())
        return false;
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::downKey || code == juce::KeyPress::escapeKey) {
        if (onLeave == nullptr)
            return false;
        onLeave();
        return true;
    }
    const int count = chips_.size();
    const auto reachable = [this](int i) { return isReachable(i); };
    const auto step = [&](int from, int direction) { moveTo(ringStep(count, from, direction, reachable)); };
    if (code == juce::KeyPress::leftKey)
        step(getFocusedChip(), -1);
    else if (code == juce::KeyPress::rightKey)
        step(getFocusedChip(), 1);
    else if (code == juce::KeyPress::homeKey)
        step(-1, 1);
    else if (code == juce::KeyPress::endKey)
        step(count, -1);
    else if (code == juce::KeyPress::returnKey) { // Space stays the song's play key
        const int index = getFocusedChip();
        if (index < 0)
            return true;
        chips_[index]->setToggleState(!chips_[index]->getToggleState(), juce::dontSendNotification);
        toggled(index);
    } else {
        return false;
    }
    return true;
}

void LaneChipRow::focusGained(FocusChangeType) { repaint(); }
void LaneChipRow::focusLost(FocusChangeType) { repaint(); }

std::unique_ptr<juce::AccessibilityHandler> LaneChipRow::createAccessibilityHandler() {
    return std::make_unique<TooltipHelpHandler>(*this, juce::AccessibilityRole::group);
}

} // namespace synth::ui
