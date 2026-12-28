#include "UI/Layout/EditorTabWalk.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/RingStep.h"
#include <algorithm>

namespace synth::ui {

EditorTabWalk::EditorTabWalk(juce::Component& home)
    : home_(home) {
    home_.addKeyListener(this);
}

EditorTabWalk::~EditorTabWalk() {
    home_.removeKeyListener(this);
    for (auto& stop : watched_)
        if (stop != nullptr)
            stop->removeKeyListener(this);
}

void EditorTabWalk::watch(juce::Component& stop) {
    stop.addKeyListener(this);
    watched_.emplace_back(&stop);
}

bool EditorTabWalk::isWatching(const juce::Component& stop) const {
    return std::any_of(watched_.begin(), watched_.end(), [&stop](const auto& w) { return w.getComponent() == &stop; });
}

// The region cycle's own keys, so a rebind of Focus Next Region moves this walk too.
std::optional<bool> EditorTabWalk::cycleDirection(const juce::KeyPress& key) const {
    return focusCycleDirection(key, shortcuts_ ? shortcuts_() : nullptr);
}

juce::Component* EditorTabWalk::focused() const {
    return hooks_.focused ? hooks_.focused() : juce::Component::getCurrentlyFocusedComponent();
}

// A control that cannot take focus now (hidden, greyed, laid out to nothing) is no stop: JUCE would refuse the grab.
std::vector<juce::Component*> EditorTabWalk::getStops() const {
    std::vector<juce::Component*> shown;
    if (!stops_)
        return shown;
    for (auto* stop : stops_())
        if (stop != nullptr && stop->isVisible() && stop->isEnabled() && stop->getWantsKeyboardFocus() &&
            !stop->getLocalBounds().isEmpty())
            shown.push_back(stop);
    return shown;
}

juce::Component* EditorTabWalk::focusedStop() const {
    auto* now = focused();
    const auto stops = getStops();
    return now != nullptr && std::find(stops.begin(), stops.end(), now) != stops.end() ? now : nullptr;
}

void EditorTabWalk::land(juce::Component& target, bool forward) {
    if (hooks_.moveFocusTo)
        hooks_.moveFocusTo(target);
    else
        target.grabKeyboardFocus();
    // Set after the grab: the grid's focusLost (a stop taking focus) resets the walk.
    if (&target == &home_)
        walkedRound_ = forward;
    else
        walkedRound_.reset();
    if (onLanded_)
        onLanded_(target);
}

// A stop of the arrow ring: the same keys as stepAlongStops below (plain from a stop that did not use them, Alt from
// one that did), but they never leave the ring; Down does, to the grid.
bool EditorTabWalk::stepRoundRing(const juce::KeyPress& key, juce::Component* originatingComponent) {
    const auto mods = key.getModifiers();
    if (!ring_ || mods.isShiftDown() || mods.isCommandDown() || mods.isCtrlDown())
        return false;
    if (originatingComponent != &home_ && !mods.isAltDown())
        return false;
    const auto stops = getStops();
    std::vector<juce::Component*> ring;
    for (auto* member : ring_())
        if (std::find(stops.begin(), stops.end(), member) != stops.end())
            ring.push_back(member);
    const auto found = std::find(ring.begin(), ring.end(), focused());
    if (found == ring.end())
        return false;
    const int count = (int)ring.size();
    const int at = (int)(found - ring.begin());
    const auto all = [](int) { return true; };
    int next = -1;
    if (key.isKeyCode(juce::KeyPress::leftKey))
        next = ringStep(count, at, -1, all);
    else if (key.isKeyCode(juce::KeyPress::rightKey))
        next = ringStep(count, at, 1, all);
    else if (key.isKeyCode(juce::KeyPress::homeKey))
        next = 0;
    else if (key.isKeyCode(juce::KeyPress::endKey))
        next = count - 1;
    else if (key.isKeyCode(juce::KeyPress::downKey)) {
        land(home_, true);
        walkedRound_.reset();
        return true;
    } else {
        return false;
    }
    if (next != at)
        land(*ring[(size_t)next], true);
    return true;
}

// Left/Right on a focused stop: the neighbour on that side, and past either end the grid. A plain arrow reaches here
// only when the stop did not use it; Alt+arrow is the chord for a stop that does. Nothing happens off the stops, so the
// grid keeps its own arrows. The Shift, Command and Control chords are other actions'.
bool EditorTabWalk::stepAlongStops(const juce::KeyPress& key, juce::Component* originatingComponent) {
    const bool left = key.isKeyCode(juce::KeyPress::leftKey);
    if (!left && !key.isKeyCode(juce::KeyPress::rightKey))
        return false;
    const auto mods = key.getModifiers();
    if (mods.isShiftDown() || mods.isCommandDown() || mods.isCtrlDown())
        return false;
    if (originatingComponent != &home_ && !mods.isAltDown())
        return false;
    const auto stops = getStops();
    const auto at = std::find(stops.begin(), stops.end(), focused());
    if (at == stops.end() || (keeps_ && keeps_(key, **at)))
        return false;
    const int next = (int)(at - stops.begin()) + (left ? -1 : 1);
    if (next < 0 || next >= (int)stops.size()) {
        land(home_, !left);
        walkedRound_.reset(); // an arrow back to the grid is not a finished walk: the next Tab enters the header again
    } else {
        land(*stops[(size_t)next], !left);
    }
    return true;
}

// The listener sits on the grid, so a key reaches it from the grid and from every child the key bubbles through; the
// focused component says which one sent it. A child that is not a stop keeps the region cycle.
bool EditorTabWalk::keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) {
    if (passive_)
        return false;
    if (stepRoundRing(key, originatingComponent) || stepAlongStops(key, originatingComponent))
        return true;
    if (originatingComponent != &home_)
        return false; // a watched stop's own listener claims only its Alt+arrows
    const auto direction = cycleDirection(key);
    if (!direction.has_value())
        return false;
    const bool forward = *direction;
    const auto stops = getStops();
    auto* now = focused();
    const auto at = std::find(stops.begin(), stops.end(), now);
    if (at != stops.end()) {
        const int next = (int)(at - stops.begin()) + (forward ? 1 : -1);
        if (next < 0 || next >= (int)stops.size())
            land(home_, forward); // past either end: back to the grid
        else
            land(*stops[(size_t)next], forward);
        return true;
    }
    if (now != nullptr && now != &home_)
        return false;
    // On the grid: the first Tab enters the header; one more in the direction a full walk just came round in leaves,
    // while the other direction walks the header back.
    if (stops.empty() || walkedRound_ == forward) {
        walkedRound_.reset();
        return false;
    }
    land(forward ? *stops.front() : *stops.back(), forward);
    return true;
}

} // namespace synth::ui
