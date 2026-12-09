#pragma once

// ShortcutScope.h -- where each rebindable key acts once the focused component has passed it on.
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

class ShortcutManager;

namespace synth {

/** The scope of a rebindable action (docs/control/shortcuts-key-scope.md). */
enum class KeyScope {
    command, // an app command: MainComponent dispatches it from any focus, its own active state decides
    global,  // a surface action that runs on its owner from any focus that passed the key on
    panel    // a surface action that acts only where its own area holds the keyboard; the scope says why
};

/** The area a global surface action runs on. */
enum class KeyOwner { none, timeline, pianoRoll, mixer, aiPanel, soundBrowser };

struct ShortcutScope {
    KeyScope scope = KeyScope::panel;
    KeyOwner owner = KeyOwner::none;
    const char* reason = nullptr; // set for a panel action
    bool needsView = true;        // global: false when it only moves the play cursor, so it works with its owner closed
};

/** The scope of `actionId`; empty for a surface action nobody has tagged yet. */
std::optional<ShortcutScope> shortcutScopeOf(const juce::String& actionId);

/** True for a global action that acts on its owner's view (a tool, a shape, snap), so a closed owner only says so. */
bool globalKeyNeedsView(const juce::String& actionId);

/** Every surface action the scope table tags, in table order. */
const juce::StringArray& taggedSurfaceActions();

/** The global surface actions bound to `key` in `shortcuts`, in the shortcut table's order. */
juce::StringArray globalActionsForKey(const ShortcutManager& shortcuts, const juce::KeyPress& key);

/** The name of `owner` as findings and docs print it ("timeline", "AI panel"). */
juce::String keyOwnerName(KeyOwner owner);

} // namespace synth
