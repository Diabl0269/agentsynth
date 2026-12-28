// AppShortcutRelay.cpp -- which keys a tool window passes on to the app, and how.
#include "AppShortcutRelay.h"
#include "ShortcutManager/AppCommands.h"
#include "ShortcutManager/ShortcutManager.h"
#include "ShortcutManager/ShortcutScope.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Layout/UIAnimation.h"

namespace synth::ui {

namespace {
/** Commands that act on the canvas selection or the main window's own regions: with a tool window in front they would
    change something the user cannot see, or steal Tab from the window. */
bool actsOnTheMainWindowOnly(juce::CommandID command) {
    using namespace AppCommands;
    switch (command) {
    case copySelection:
    case pasteSelection:
    case pasteGrowSection:
    case cutSelection:
    case duplicateSelection:
    case selectAllModules:
    case repeatSelection:
    case groupSelection:
    case ungroupSelection:
    case collapseMacro:
    case foldAndPackMacros:
    case autoArrange:
    case saveSnippet:
    case renameSelectedModule:
    case replaceSelectedModule:
    case selectNextModule:
    case selectPreviousModule:
    case selectNextTrack:
    case selectPreviousTrack:
    case zoomInHorizontal:
    case zoomOutHorizontal:
    case zoomInVertical:
    case zoomOutVertical:
    case focusNextRegion:
    case focusPrevRegion:
    case focusTimeline:
    case focusLibrary:
    case focusLibrarySearch:
    case openContextMenu:
    case recolourFocusedItem:
    case locateMaster:
        return true;
    default:
        return false;
    }
}
} // namespace

GraphEditor* findCanvasBelow(juce::Component& root) {
    for (auto* child : root.getChildren()) {
        if (auto* canvas = dynamic_cast<GraphEditor*>(child))
            return canvas;
        if (auto* deeper = findCanvasBelow(*child))
            return deeper;
    }
    return nullptr;
}

const ShortcutManager* shortcutsReachableFrom(juce::Component* anchor) {
    if (anchor == nullptr)
        return nullptr;
    auto* canvas = dynamic_cast<GraphEditor*>(anchor);
    if (canvas == nullptr)
        canvas = anchor->findParentComponentOfClass<GraphEditor>();
    if (canvas == nullptr)
        if (auto* target =
                dynamic_cast<juce::Component*>(anchor->findParentComponentOfClass<juce::ApplicationCommandTarget>()))
            canvas = findCanvasBelow(*target);
    return canvas != nullptr ? canvas->getCardKeyboard().getShortcutManager() : nullptr;
}

namespace {
const juce::KeyPress kDefaultSnapKey('j', juce::ModifierKeys::noModifiers, 0);
}

bool isMenuKeyFrom(juce::Component* anchor, const juce::KeyPress& key) {
    const auto* shortcuts = shortcutsReachableFrom(anchor);
    return shortcuts != nullptr ? isOpenContextMenuKeyPress(key, *shortcuts)
                                : key == juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0);
}

bool WindowSnapKey::matches(const juce::KeyPress& key) const {
    const auto* shortcuts = shortcutsReachableFrom(anchor_.getComponent());
    if (shortcuts == nullptr)
        return key == kDefaultSnapKey;
    const auto binding = shortcuts->getBinding("timelineSnapToggle");
    return binding.isValid() && ShortcutManager::keyPressMatches(binding, key);
}

juce::String WindowSnapKey::tooltip(const juce::String& text) const {
    return formatShortcutHint(
        text, shortcutHintFor(shortcutsReachableFrom(anchor_.getComponent()), "timelineSnapToggle", kDefaultSnapKey));
}

// The same resolution isWindowForwardableShortcut uses.
std::optional<HistoryKey> historyKeyFor(const ShortcutManager* shortcuts, const juce::KeyPress& key) {
    if (shortcuts == nullptr) {
        if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0))
            return HistoryKey::undo;
        if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
            return HistoryKey::redo;
        return std::nullopt;
    }
    for (const auto& action : shortcuts->getActionsForKeyPress(key)) {
        const auto command = AppCommands::getCommandForAction(action);
        if (command == AppCommands::kNoCommand)
            continue;
        if (command == AppCommands::undo)
            return HistoryKey::undo;
        return command == AppCommands::redo ? std::optional(HistoryKey::redo) : std::nullopt;
    }
    return std::nullopt;
}

/** The same resolution MainComponent::keyPressed uses: the first action bound to the key that has a command, else a
    global surface action (a timeline tool digit, J, P, F ...), which the main window runs on its owner from any focus,
    a tool window's included (docs/control/shortcuts-key-scope.md), else a key of the clip editor on screen. With that
    editor hidden the key is not relayed, so the window does not swallow it. A key the window uses itself (the shape
    window's digits, its Snap key, the sampler map's P) never gets here. */
bool isWindowForwardableShortcut(const ShortcutManager& shortcuts, const juce::KeyPress& key) {
    for (const auto& action : shortcuts.getActionsForKeyPress(key)) {
        const auto command = AppCommands::getCommandForAction(action);
        if (command == AppCommands::kNoCommand)
            continue;
        return !actsOnTheMainWindowOnly(command);
    }
    if (!synth::globalActionsForKey(shortcuts, key).isEmpty())
        return true;
    return shortcuts.visibleEditorTakesKey && shortcuts.visibleEditorTakesKey(key);
}

/** The target is the main component, found from the anchor when the key arrives (the card may have moved windows or
    been deleted since). A card's anchor reads the shortcut table from its canvas; a main-window panel's from the
    main window's canvas. The key is delivered asynchronously: an undo can rebuild the
    cards, which deletes the window whose key handler we are still inside. */
std::function<bool(const juce::KeyPress&)> makeAppShortcutRelay(juce::Component* anchor,
                                                                std::function<void(bool afterwards)> onUndoRedo) {
    return [safeAnchor = juce::Component::SafePointer<juce::Component>(anchor),
            onUndoRedo = std::move(onUndoRedo)](const juce::KeyPress& key) {
        if (safeAnchor == nullptr)
            return false;
        // A main-window panel is not on the canvas: its canvas is the main window's, found below the command target.
        auto* target =
            dynamic_cast<juce::Component*>(safeAnchor->findParentComponentOfClass<juce::ApplicationCommandTarget>());
        const ShortcutManager* shortcuts = shortcutsReachableFrom(safeAnchor.getComponent());
        if (shortcuts == nullptr || !isWindowForwardableShortcut(*shortcuts, key))
            return false;
        if (target == nullptr)
            return false;
        const bool undoRedo = onUndoRedo && historyKeyFor(shortcuts, key).has_value();
        if (undoRedo)
            onUndoRedo(false);
        juce::MessageManager::callAsync(
            [safeTarget = juce::Component::SafePointer<juce::Component>(target), key, undoRedo, onUndoRedo] {
                if (safeTarget == nullptr)
                    return;
                safeTarget->keyPressed(key);
                // The target queues its command, so the undo itself runs in a later message than this one.
                if (undoRedo)
                    juce::MessageManager::callAsync([onUndoRedo] { onUndoRedo(true); });
            });
        return true;
    };
}

} // namespace synth::ui
