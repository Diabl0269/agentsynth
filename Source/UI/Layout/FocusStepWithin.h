#pragma once

#include <algorithm>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

// FocusStepWithin.h: arrow-key stepping inside a focus region whose root is a plain container (the timeline's routing
// pane, the piano roll's scale pane). Tab is the app's region cycle, so the controls inside such a region are reached
// with Up/Down from the root and left with Escape. Message thread only.
namespace synth::ui {

/** Option+arrow (Alt off the Mac) is the step to the neighbouring control, so a control that keeps its own arrows is
 *  never a trap: -1 for Up or Left, +1 for Down or Right, 0 for any other key. Exactly Option: a chord with Cmd, Ctrl
 *  or Shift is somebody else's. A text field keeps Option+Left and Option+Right, its word steps. A control that reads
 *  arrow key codes itself must let these through (return false), and an item in a collection (card, clip, point, mixer
 *  strip or row, lane) takes them first to move itself. */
inline int optionStepDirection(const juce::KeyPress& key, const juce::Component* focused) {
    if (key.getModifiers().withoutMouseButtons() != juce::ModifierKeys(juce::ModifierKeys::altModifier))
        return 0;
    const bool inText = dynamic_cast<const juce::TextEditor*>(focused) != nullptr;
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::upKey || (!inText && code == juce::KeyPress::leftKey))
        return -1;
    if (code == juce::KeyPress::downKey || (!inText && code == juce::KeyPress::rightKey))
        return 1;
    return 0;
}

/** The controls Tab walks under `root`, in that order, less those with no size and a slider's own parts (its text
 *  box): stepping into one would be a step onto the same control. */
inline std::vector<juce::Component*> tabStopsOf(juce::Component& root) {
    std::vector<juce::Component*> stops;
    juce::KeyboardFocusTraverser traverser;
    for (auto* c : traverser.getAllComponents(&root))
        if (c->isVisible() && c->isEnabled() && !c->getLocalBounds().isEmpty() &&
            c->findParentComponentOfClass<juce::Slider>() == nullptr)
            stops.push_back(c);
    return stops;
}

/** Option+arrow over a window's or popover's Tab stops: from the focused control to its neighbour, stopping at the
 *  ends. False (key not used) for another key or when focus is on no stop under `root`. */
inline bool optionStepWithin(juce::Component& root, const juce::KeyPress& key) {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    const int direction = optionStepDirection(key, focused);
    if (direction == 0)
        return false;
    const auto stops = tabStopsOf(root);
    for (auto* c = focused; c != nullptr && c != &root; c = c->getParentComponent()) {
        const auto it = std::find(stops.begin(), stops.end(), c);
        if (it == stops.end())
            continue;
        const int next = static_cast<int>(it - stops.begin()) + direction;
        if (next >= 0 && next < static_cast<int>(stops.size()))
            stops[static_cast<size_t>(next)]->grabKeyboardFocus();
        return true;
    }
    return false;
}

/** Every visible, enabled component under `root` that takes keyboard focus, in on-screen order (children in their own
 *  order, depth first). The root itself is not included, and a slider's own parts (its text box) never are. */
inline std::vector<juce::Component*> focusableDescendants(juce::Component& root) {
    std::vector<juce::Component*> stops;
    for (auto* child : root.getChildren()) {
        if (!child->isVisible())
            continue;
        // A viewport and its scroll bars take focus by default but are not controls.
        const bool chrome =
            dynamic_cast<juce::Viewport*>(child) != nullptr || dynamic_cast<juce::ScrollBar*>(child) != nullptr;
        if (!chrome && child->isEnabled() && child->getWantsKeyboardFocus())
            stops.push_back(child);
        // A slider's text box takes focus but is not the control: focus there hides the slider from a screen reader.
        if (dynamic_cast<juce::Slider*>(child) != nullptr)
            continue;
        for (auto* inner : focusableDescendants(*child))
            stops.push_back(inner);
    }
    return stops;
}

/** focusableDescendants(root) less the controls laid out to an empty rectangle, which show nothing: the stops Up and
 *  Down step through. `keep` stays in even when empty, so a step from it still knows where it is. */
inline std::vector<juce::Component*> shownFocusableDescendants(juce::Component& root, juce::Component* keep = nullptr) {
    auto stops = focusableDescendants(root);
    stops.erase(std::remove_if(stops.begin(), stops.end(),
                               [keep](juce::Component* c) { return c != keep && c->getBounds().isEmpty(); }),
                stops.end());
    return stops;
}

/** The control that follows (`direction` > 0) or precedes `current` in `root`; `current` null or not in the list means
 *  the root itself is where focus sits, so Down gives the first control and Up gives none. Never wraps. Null at an end.
 */
inline juce::Component* neighbourStop(juce::Component& root, juce::Component* current, int direction) {
    // Filtered here, not in focusableDescendants: PaneKeys attaches to every control before the first layout.
    const auto stops = shownFocusableDescendants(root, current);
    int index = -1;
    for (int i = 0; i < (int)stops.size(); ++i)
        if (stops[(size_t)i] == current)
            index = i;
    const int next = index + (direction > 0 ? 1 : -1);
    return next >= 0 && next < (int)stops.size() ? stops[(size_t)next] : nullptr;
}

/** Up/Down on the root (or bubbling from a control that ignores them): focus moves to the neighbouring control, and Up
 * off the first control returns it to the root. Always consumes the two keys. */
inline bool stepFocusWithin(juce::Component& root, int direction, juce::Component* current) {
    if (auto* next = neighbourStop(root, current, direction))
        next->grabKeyboardFocus();
    else if (direction < 0 && current != nullptr && current != &root)
        root.grabKeyboardFocus();
    return true;
}

/** Option+arrow from inside a pane, for the pane root's own keyPressed (controls PaneKeys is not attached to): the same
 *  step as Up and Down. False for another key or when focus is not inside the pane. */
inline bool optionStepPane(juce::Component& root, const juce::KeyPress& key) {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused == nullptr || focused == &root || !root.isParentOf(focused))
        return false;
    const int direction = optionStepDirection(key, focused);
    return direction != 0 && stepFocusWithin(root, direction, focused);
}

/** The keys of a pane whose root is a plain container: bare Up/Down step to the neighbouring control (Option+arrows do
 *  the same, even from a control that uses the arrows) and Escape returns focus to the root. Only a text field keeps
 * its own Up/Down (it uses them), so only Escape leaves one. A combo box opens on Return (Space stays the app's play
 * key) and a slider moves with Left and Right. Attach it to every control with attachToDescendants() once they exist; a
 * control added later needs attach() too. */
class PaneKeys : public juce::KeyListener {
public:
    explicit PaneKeys(juce::Component& root)
        : root_(root) {}

    bool keyPressed(const juce::KeyPress& key, juce::Component* origin) override {
        if (origin == nullptr)
            return false;
        if (key == juce::KeyPress::escapeKey && origin != &root_) {
            root_.grabKeyboardFocus();
            return true;
        }
        if (const int step = optionStepDirection(key, origin); step != 0)
            return stepTo(*origin, step);
        if (usesArrows(*origin))
            return false;
        const bool plain = !key.getModifiers().isAnyModifierKeyDown();
        const bool up = plain && key.isKeyCode(juce::KeyPress::upKey);
        if (!up && !(plain && key.isKeyCode(juce::KeyPress::downKey)))
            return false;
        return stepTo(*origin, up ? -1 : +1);
    }

    void attach(juce::Component& control) {
        control.addKeyListener(this);
        if (!isAttachedTo(control))
            attached_.push_back(&control);
    }
    /** Where the last Up or Down asked focus to go (null: nowhere, the end of the pane). Focus calls do nothing without
     *  a native window, so this is what a test reads. */
    juce::Component* getLastStepForTest() const noexcept { return lastStep_; }
    bool isAttachedTo(const juce::Component& control) const {
        return std::find(attached_.begin(), attached_.end(), &control) != attached_.end();
    }
    void attachToDescendants() {
        for (auto* stop : focusableDescendants(root_))
            attach(*stop);
    }

private:
    bool stepTo(juce::Component& origin, int direction) {
        lastStep_ = neighbourStop(root_, &origin, direction);
        if (lastStep_ == nullptr && direction < 0)
            lastStep_ = &root_;
        return stepFocusWithin(root_, direction, &origin);
    }

    // A line editor has no use for Up and Down, and keeping them would trap focus in it: only a multi-line editor does.
    static bool usesArrows(const juce::Component& c) {
        const auto* editor = dynamic_cast<const juce::TextEditor*>(&c);
        return editor != nullptr && editor->isMultiLine();
    }

    juce::Component& root_;
    std::vector<const juce::Component*> attached_;
    juce::Component* lastStep_ = nullptr;
};

} // namespace synth::ui
