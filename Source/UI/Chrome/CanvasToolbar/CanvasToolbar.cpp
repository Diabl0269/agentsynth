#include "CanvasToolbar.h"
#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/DetachablePanelHost/DockBackSlot.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReadOnlyTextValue.h"
#include "UI/Layout/RingStep.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
// A captioned button is wide enough for "Auto Arrange" at the caption size; an icon-only one is the chip.
constexpr int kLabelledWidth = 84;
constexpr int kIconOnlyWidth = 32;
constexpr int kButtonGap = 2;
constexpr int kEdgeInset = 6;
constexpr int kButtonInset = 0;
constexpr int kRingOutset = 1;
constexpr int kStripChipWidth = 35;  // ToolbarButton::getPreferredWidth() of an InlineStrip button with no caption
constexpr int kStripChipHeight = 28; // the 17 px chip plus its ring room (kChipRingPad); the strip's row is as tall
} // namespace

CanvasToolbar::CanvasToolbar() {
    // Makes grabKeyboardFocus() on THIS component (its focus region's root) succeed deterministically; the
    // buttons below give up focus of their own so the roving ring is the only indicator.
    setWantsKeyboardFocus(true);
    setTitle("Canvas toolbar");
    synth::testmode::setStateProvider(
        *this, [this](juce::DynamicObject& into) { into.setProperty("ringed", getFocusedButtonName()); });
    for (auto* b : {&add_, &autoArrange_, &minimap_, &matrix_}) {
        addAndMakeVisible(*b);
        b->setWantsKeyboardFocus(false);
        b->addMouseListener(this, false);
    }
    add_.setComponentID("canvasToolbar:add");
    autoArrange_.setComponentID("autoArrangeButton");
    minimap_.setComponentID("toggleMinimap");
    matrix_.setComponentID("toggleModMatrix");
}

ToolbarButton& CanvasToolbar::buttonAt(Slot slot) noexcept {
    switch (slot) {
    case Add:
        return add_;
    case AutoArrange:
        return autoArrange_;
    case Minimap:
        return minimap_;
    case Matrix:
    case NumSlots:
        break;
    }
    return matrix_;
}

const ToolbarButton& CanvasToolbar::buttonAt(Slot slot) const noexcept {
    return const_cast<CanvasToolbar*>(this)->buttonAt(slot);
}

void CanvasToolbar::setIconOnly(bool iconOnly) {
    if (iconOnly_ == iconOnly)
        return;
    iconOnly_ = iconOnly;
    resized();
}

bool CanvasToolbar::setInStrip(bool inStrip) {
    if (inStrip_ == inStrip)
        return false;
    inStrip_ = inStrip;
    for (auto* b : {&add_, &autoArrange_, &minimap_, &matrix_})
        b->setLayout(inStrip ? ToolbarButtonLayout::InlineStrip : ToolbarButtonLayout::Stacked);
    resized();
    repaint();
    return true;
}

int CanvasToolbar::stripWidth() noexcept {
    return NumSlots * kStripChipWidth + (NumSlots - 1) * kButtonGap + kEdgeInset;
}

void CanvasToolbar::setDockBackButton(juce::Button* button) {
    DockBackSlot::adopt(*this, dockBack_, button);
    resized();
}

// Left-aligned in a row of fixed-width buttons. The width follows the caption mode, not the button text, so a
// layout pass before the owner has set any text still lands where the final one will. In the dock's tab strip the
// chips sit centred in the row (as tall as it, up to kStripChipHeight) and the strip's own right edge inset trails
// them.
void CanvasToolbar::resized() {
    if (inStrip_) {
        int sx = 0;
        for (int slot = 0; slot < NumSlots; ++slot) {
            auto& b = buttonAt((Slot)slot);
            if (!b.isVisible())
                continue;
            const int h = juce::jmin(kStripChipHeight, getHeight());
            b.setBounds(sx, (getHeight() - h) / 2, kStripChipWidth, h);
            sx += kStripChipWidth + kButtonGap;
        }
        return;
    }
    // The canvas window's Dock back button takes the right end, a square centred in the row like the siblings'.
    if (dockBack_ != nullptr)
        dockBack_->setBounds(getLocalBounds()
                                 .withTrimmedRight(kEdgeInset)
                                 .removeFromRight(DockBackSlot::kButtonWidth)
                                 .withSizeKeepingCentre(DockBackSlot::kButtonWidth, DockBackSlot::kButtonWidth));
    const int width = iconOnly_ ? kIconOnlyWidth : kLabelledWidth;
    int x = kEdgeInset;
    for (int slot = 0; slot < NumSlots; ++slot) {
        auto& b = buttonAt((Slot)slot);
        if (!b.isVisible())
            continue;
        b.setBounds(x, kButtonInset, width, juce::jmax(0, getHeight() - 2 * kButtonInset));
        x += width + kButtonGap;
    }
}

void CanvasToolbar::paint(juce::Graphics& g) {
    if (inStrip_)
        return; // the dock's tab strip is the ground
    auto* lnf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    if (lnf == nullptr) {
        g.fillAll(juce::Colour(0xff0B0D10));
        return;
    }
    const auto& colors = lnf->getTheme().colors;
    g.fillAll(colors.bg0);
    // A quiet hairline between the strip and the canvas under it, the same weight the top bar's group rules use.
    g.setColour(colors.border.withAlpha(0.45f));
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
}

void CanvasToolbar::paintOverChildren(juce::Graphics& g) {
    // One ring at one weight: the region outline only stands in while no button is ringed, so the bar never shows a
    // thin outline round the whole strip beside the bolder ring on one button.
    const int slot = getFocusedSlot();
    if (slot < 0) {
        paintFocusRegionOutline(*this, g);
        return;
    }
    const auto area = buttonAt((Slot)slot).getBounds().expanded(kRingOutset);
    paintFocusRing(g, area.toFloat(), *this, 4.0f);
}

// ---------------------------------------------------------------------------
// Roving focus, the same keys as the top bar.
bool CanvasToolbar::isNavigable(int slot) const {
    if (slot < 0 || slot >= NumSlots)
        return false;
    const auto& b = buttonAt((Slot)slot);
    return b.isVisible() && b.isEnabled();
}

int CanvasToolbar::navigableSlotFrom(int from, int step) const {
    for (int slot = from + step; slot >= 0 && slot < NumSlots; slot += step)
        if (isNavigable(slot))
            return slot;
    return -1;
}

// A last-used button that has since been disabled (the Minimap while the canvas is too short) hands the ring to
// its nearest navigable neighbour.
int CanvasToolbar::getFocusedSlot() const {
    if (isNavigable(focusedSlot_))
        return focusedSlot_;
    if (focusedSlot_ < 0)
        return navigableSlotFrom(-1, 1);
    const int after = navigableSlotFrom(focusedSlot_, 1);
    return after >= 0 ? after : navigableSlotFrom(focusedSlot_, -1);
}

juce::String CanvasToolbar::getFocusedButtonName() const {
    const int slot = getFocusedSlot();
    if (slot < 0)
        return {};
    const auto& b = buttonAt((Slot)slot);
    return b.getTitle().isNotEmpty() ? b.getTitle() : b.getButtonText();
}

void CanvasToolbar::focusSlot(Slot slot) {
    if (isNavigable(slot))
        setFocusedSlot(slot);
    grabKeyboardFocus();
}

void CanvasToolbar::setFocusedSlot(int slot) {
    if (slot < 0)
        return;
    const bool changed = slot != getFocusedSlot();
    focusedSlot_ = slot;
    if (!changed)
        return;
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

// A press on a button puts the ring's place there, so Return presses the button last used and not an older one. The
// button still leaves the keyboard where it was.
void CanvasToolbar::mouseDown(const juce::MouseEvent& e) {
    for (int slot = 0; slot < NumSlots; ++slot)
        if (e.eventComponent == &buttonAt((Slot)slot) && isNavigable(slot))
            setFocusedSlot(slot);
}

bool CanvasToolbar::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    const int current = getFocusedSlot();
    if (current < 0)
        return false;

    if (key.isKeyCode(juce::KeyPress::leftKey)) {
        setFocusedSlot(ringStep(NumSlots, current, -1, [this](int slot) { return isNavigable(slot); }));
    } else if (key.isKeyCode(juce::KeyPress::rightKey)) {
        setFocusedSlot(ringStep(NumSlots, current, 1, [this](int slot) { return isNavigable(slot); }));
    } else if (key.isKeyCode(juce::KeyPress::homeKey)) {
        setFocusedSlot(navigableSlotFrom(-1, 1));
    } else if (key.isKeyCode(juce::KeyPress::endKey)) {
        setFocusedSlot(navigableSlotFrom(NumSlots, -1));
    } else if (key.isKeyCode(juce::KeyPress::spaceKey) || key.isKeyCode(juce::KeyPress::returnKey)) {
        focusedSlot_ = current;
        auto& button = buttonAt((Slot)current);
        if (button.onClick)
            button.onClick();
        repaint();
    } else if (key.isKeyCode(juce::KeyPress::downKey) || key.isKeyCode(juce::KeyPress::escapeKey)) {
        return onLeave != nullptr && onLeave();
    } else {
        return false;
    }
    return true;
}

void CanvasToolbar::focusGained(FocusChangeType) {
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void CanvasToolbar::focusLost(FocusChangeType) { repaint(); }

std::unique_ptr<juce::AccessibilityHandler> CanvasToolbar::createAccessibilityHandler() {
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::group, juce::AccessibilityActions{},
        juce::AccessibilityHandler::Interfaces{
            std::make_unique<ReadOnlyTextValue>([this] { return getFocusedButtonName(); })});
}

} // namespace synth::ui
