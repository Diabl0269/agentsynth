// Concern: synthetic mouse and key input delivered through ComponentPeer.

#include "TestMode/TestModeInput.h"

#include "UI/Layout/PointerState.h"

namespace synth::testmode {

namespace {

juce::String normalisedKeyName(const juce::String& raw) {
    const auto name = raw.trim().toLowerCase();
    static const std::pair<const char*, const char*> aliases[] = {
        {"space", "spacebar"},   {"enter", "return"},       {"esc", "escape"},         {"up", "cursor up"},
        {"down", "cursor down"}, {"left", "cursor left"},   {"right", "cursor right"}, {"del", "delete"},
        {"pageup", "page up"},   {"pagedown", "page down"},
    };
    for (const auto& [from, to] : aliases)
        if (name == from)
            return to;
    return name;
}

std::optional<juce::Point<int>>& lastPointer() {
    static std::optional<juce::Point<int>> point;
    return point;
}

} // namespace

std::optional<juce::Point<int>> lastPointerScreenPoint() { return lastPointer(); }

juce::ModifierKeys modifiersFromNames(const juce::StringArray& names, juce::String& error) {
    int flags = 0;
    for (const auto& raw : names) {
        const auto name = raw.trim().toLowerCase();
        if (name == "cmd" || name == "command")
            flags |= juce::ModifierKeys::commandModifier;
        else if (name == "shift")
            flags |= juce::ModifierKeys::shiftModifier;
        else if (name == "alt" || name == "option")
            flags |= juce::ModifierKeys::altModifier;
        else if (name == "ctrl" || name == "control")
            flags |= juce::ModifierKeys::ctrlModifier;
        else
            error = "unknown modifier \"" + raw + "\"";
    }
    return juce::ModifierKeys(flags);
}

juce::KeyPress keyPressFromText(const juce::String& text, juce::String& error) {
    juce::StringArray parts;
    parts.addTokens(text, "+", "");
    parts.trim();
    if (parts.isEmpty() || parts[parts.size() - 1].isEmpty()) {
        // A lone "+" key arrives as "+" or "shift++": the last token is then empty.
        if (text.trim().endsWithChar('+')) {
            parts.removeEmptyStrings();
            parts.add("+");
        } else {
            error = "no key in \"" + text + "\"";
            return {};
        }
    }
    const auto keyName = parts[parts.size() - 1];
    parts.remove(parts.size() - 1);
    const auto mods = modifiersFromNames(parts, error);
    if (error.isNotEmpty())
        return {};

    // A single character is typed as itself, so a text field receives it; named keys go through JUCE's own table.
    if (keyName.length() == 1) {
        const auto c = keyName[0];
        return juce::KeyPress(static_cast<int>(juce::CharacterFunctions::toUpperCase(c)), mods,
                              mods.isCommandDown() || mods.isCtrlDown() ? 0 : c);
    }
    const auto name = normalisedKeyName(keyName);
    const auto key = juce::KeyPress::createFromDescription(name);
    // createFromDescription falls back to a character for a name it does not know; accept only a name it printed back.
    if (key.getKeyCode() == 0 || !key.getTextDescription().endsWithIgnoreCase(name)) {
        error = "unknown key \"" + keyName + "\"";
        return {};
    }
    // A real space bar types a space into a text field, as a single character does.
    const bool typesSpace = key.getKeyCode() == juce::KeyPress::spaceKey && !mods.isCommandDown() && !mods.isCtrlDown();
    return juce::KeyPress(key.getKeyCode(), mods, typesSpace ? ' ' : 0);
}

juce::Point<int> centreOf(const juce::Component& c) { return c.getLocalBounds().getCentre(); }

namespace {
// The window a held button went down in: the OS keeps sending the drag and the release there (implicit capture).
juce::Component::SafePointer<juce::Component>& pressWindow() {
    static juce::Component::SafePointer<juce::Component> window;
    return window;
}
} // namespace

bool sendMouse(const MouseStep& step, juce::String& error) {
    if (step.target == nullptr) {
        error = "no target component";
        return false;
    }
    auto* targetPeer = step.target->getPeer();
    if (targetPeer == nullptr) {
        error = "the component is not on a native window";
        return false;
    }
    int flags = step.keys.getRawFlags();
    if (step.buttonDown)
        flags |= step.button == Button::left ? juce::ModifierKeys::leftButtonModifier
                                             : juce::ModifierKeys::rightButtonModifier;
    const auto targetInPeer = targetPeer->getComponent().getLocalPoint(step.target, step.local);
    // Which window is in front is not asked here: the automation launch tells JUCE to ignore the window order.
    const bool capturedByPress = step.captured && pressWindow() != nullptr && pressWindow()->getPeer() != nullptr;
    auto* peer = capturedByPress ? pressWindow()->getPeer() : targetPeer;
    if (!capturedByPress && !peer->getComponent().getLocalBounds().contains(targetInPeer)) {
        error = "the point is outside the window";
        return false;
    }
    // JUCE places a tooltip at the OS cursor, which this input never moves: tell the tooltip where the pointer is.
    const auto screenPoint = targetPeer->getComponent().localPointToGlobal(targetInPeer);
    const auto inPeer = peer->getComponent().getLocalPoint(nullptr, screenPoint).toFloat();
    // Every pointer and modifier read in the app goes through PointerState (tooltips, popovers, menus, edge scroll):
    // this puts the pointer, the held keys and the button there, as a real hand does, on every synthetic event.
    synth::ui::setSyntheticPointer(screenPoint, juce::ModifierKeys(flags));
    lastPointer() = screenPoint;
    if (step.buttonDown && pressWindow() == nullptr)
        pressWindow() = &peer->getComponent();
    // JUCE reads the keyboard modifiers of a mouse event from this global, not from the event's own flags.
    const auto previous = juce::ModifierKeys::currentModifiers;
    juce::ModifierKeys::currentModifiers = step.keys.withoutMouseButtons();
    peer->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, inPeer, juce::ModifierKeys(flags),
                           juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                           juce::Time::currentTimeMillis());
    juce::ModifierKeys::currentModifiers = previous;
    if (!step.buttonDown)
        pressWindow() = nullptr;
    return true;
}

bool wheel(juce::Component& target, juce::Point<int> local, float dx, float dy, juce::ModifierKeys keys,
           juce::String& error, bool smooth, bool inertial) {
    // The window is addressed, not `target`: the move or the wheel event may destroy it.
    auto* window = target.getTopLevelComponent();
    const auto inWindow = window->getLocalPoint(&target, local);
    const juce::Component::SafePointer<juce::Component> alive(window);
    if (!sendMouse({window, inWindow, keys, false, Button::left}, error))
        return false; // also puts the pointer over `local`, which is where the wheel event lands
    if (alive == nullptr)
        return true;
    juce::MouseWheelDetails details;
    details.deltaX = dx;
    details.deltaY = dy;
    details.isReversed = false;
    details.isSmooth = smooth || inertial;
    details.isInertial = inertial;
    const auto previous = juce::ModifierKeys::currentModifiers;
    juce::ModifierKeys::currentModifiers = keys.withoutMouseButtons();
    window->getPeer()->handleMouseWheel(juce::MouseInputSource::InputSourceType::mouse,
                                        window->getPeer()->getComponent().getLocalPoint(window, inWindow).toFloat(),
                                        juce::Time::currentTimeMillis(), details);
    juce::ModifierKeys::currentModifiers = previous;
    return true;
}

bool magnify(juce::Component& target, juce::Point<int> local, float scale, juce::ModifierKeys keys,
             juce::String& error) {
    auto* window = target.getTopLevelComponent();
    const auto inWindow = window->getLocalPoint(&target, local);
    const juce::Component::SafePointer<juce::Component> alive(window);
    if (!sendMouse({window, inWindow, keys, false, Button::left}, error))
        return false;
    if (alive == nullptr)
        return true;
    const auto previous = juce::ModifierKeys::currentModifiers;
    juce::ModifierKeys::currentModifiers = keys.withoutMouseButtons();
    window->getPeer()->handleMagnifyGesture(juce::MouseInputSource::InputSourceType::mouse,
                                            window->getPeer()->getComponent().getLocalPoint(window, inWindow).toFloat(),
                                            juce::Time::currentTimeMillis(), scale);
    juce::ModifierKeys::currentModifiers = previous;
    return true;
}

bool click(juce::Component& target, juce::Point<int> local, Button button, int clicks, juce::ModifierKeys keys,
           juce::String& error) {
    // The press and the release go to the window at one point, as the OS sends them: a press or a release may destroy
    // `target` (a chip's x), or close the window.
    auto* window = target.getTopLevelComponent();
    const juce::Component::SafePointer<juce::Component> alive(window);
    MouseStep step{window, window->getLocalPoint(&target, local), keys, false, button};
    if (!sendMouse(step, error))
        return false;
    for (int i = 0; i < juce::jlimit(1, 3, clicks) && alive != nullptr; ++i) {
        step.buttonDown = true;
        if (!sendMouse(step, error))
            return false;
        step.buttonDown = false;
        if (alive != nullptr && !sendMouse(step, error))
            return false;
    }
    return true;
}

bool pressKey(juce::Component& target, const juce::KeyPress& key, bool& handled, juce::String& error) {
    auto* peer = target.getPeer();
    if (peer == nullptr) {
        error = "the component is not on a native window";
        return false;
    }
    // The key's own modifiers are the ones held while it is handled.
    const synth::ui::ScopedSyntheticModifiers held(key.getModifiers());
    handled = peer->handleKeyPress(key);
    return true;
}

} // namespace synth::testmode
