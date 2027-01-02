#pragma once

// ShortcutScope.h -- where each rebindable key acts once the focused component has passed it on.
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

class ShortcutManager;

namespace synth {

/** The scope of a rebindable action (docs/control/shortcuts-key-scope.md). */
enum class KeyScope {
    command,       // an app command: MainComponent dispatches it from any focus, its own active state decides
    global,        // a surface action that runs on its owner from any focus that passed the key on
    visibleEditor, // an edit of the open clip editor: runs from any focus while that editor is on screen, else is let
                   // go
    panel          // a surface action that acts only where its own area holds the keyboard; the scope says why
};

/** The area a global or visible-editor action runs on. */
enum class KeyOwner { none, timeline, pianoRoll, audioClipEditor, mixer, aiPanel, soundBrowser };

/** What a global key does when its owner is not on screen: act on the hidden owner, or open the owner first. */
enum class WhenOwnerClosed { acts, opensOwner };

struct ShortcutScope {
    KeyScope scope = KeyScope::panel;
    KeyOwner owner = KeyOwner::none;
    const char* reason = nullptr;                       // set for a panel or visible-editor action
    WhenOwnerClosed whenClosed = WhenOwnerClosed::acts; // global: what the key does while its owner is closed
};

/** The scope of `actionId`; empty for a surface action nobody has tagged yet. */
std::optional<ShortcutScope> shortcutScopeOf(const juce::String& actionId);

/** What the global action `actionId` does with its owner closed (acts for an action nobody has tagged). */
WhenOwnerClosed whenOwnerClosed(const juce::String& actionId);

/** Every surface action the scope table tags, in table order. */
const juce::StringArray& taggedSurfaceActions();

/** The global surface actions bound to `key` in `shortcuts`, in the shortcut table's order. */
juce::StringArray globalActionsForKey(const ShortcutManager& shortcuts, const juce::KeyPress& key);

/** The visible-editor actions bound to `key` in `shortcuts`, in the shortcut table's order. */
juce::StringArray visibleEditorActionsForKey(const ShortcutManager& shortcuts, const juce::KeyPress& key);

/** The name of `owner` as findings and docs print it ("timeline", "AI panel"). */
juce::String keyOwnerName(KeyOwner owner);

} // namespace synth
