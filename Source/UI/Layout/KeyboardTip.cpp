#include "UI/Layout/KeyboardTip.h"
#include "UI/Layout/AppTooltipWindow.h"

namespace synth::ui {

namespace {

// Each app window owns one tooltip window, a child of the window it serves.
AppTooltipWindow* tooltipWindowOf(juce::Component& c) {
    for (auto* parent = c.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
        for (auto* child : parent->getChildren())
            if (auto* window = dynamic_cast<AppTooltipWindow*>(child))
                return window;
    return nullptr;
}

} // namespace

KeyboardTip::KeyboardTip(juce::Component& row)
    : juce::ComponentMovementWatcher(&row)
    , row_(row) {}

KeyboardTip::~KeyboardTip() { hide(); }

void KeyboardTip::show(juce::Component& mark) {
    auto* window = tooltipWindowOf(row_);
    auto* client = dynamic_cast<juce::TooltipClient*>(&mark);
    if (window == nullptr || client == nullptr)
        return;
    if (window != window_.getComponent())
        hide(); // the row moved to another window
    window_ = window;
    mark_ = window->showFocusTip(row_, mark, client->getTooltip()) ? &mark : nullptr;
}

bool KeyboardTip::hide() {
    mark_ = nullptr;
    auto* window = dynamic_cast<AppTooltipWindow*>(window_.getComponent());
    return window != nullptr && window->hideFocusTip(row_);
}

// A chat that scrolls the row into view, or a resized panel, takes the tip along.
void KeyboardTip::componentMovedOrResized(bool, bool) {
    if (auto* mark = mark_.getComponent())
        show(*mark);
}

void KeyboardTip::componentPeerChanged() { hide(); }

void KeyboardTip::componentVisibilityChanged() {
    if (!row_.isVisible())
        hide();
}

} // namespace synth::ui
