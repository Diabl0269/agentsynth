// Concern: guard for the bug kind "a key that clashes with nothing works only while one panel has focus" -- the static
// half. Every rebindable action has a scope (ShortcutScope.cpp): a command, a global surface action with the area it
// runs on, or a panel-scoped surface action with the reason it stays there. A global action may not share its chord
// with a command or another global action on either platform's defaults (a command is dispatched first and would make
// it dead; two globals would need a priority nobody chose), and no two commands share one. The behaviour half, real
// keys from every focus region, is Tests/UI/Layout/GlobalKeySweepTests.cpp.
#include "ShortcutManager/AppCommands.h"
#include "ShortcutManager/ShortcutManager.h"
#include "ShortcutManager/ShortcutScope.h"
#include <gtest/gtest.h>
#include <set>

namespace {

using synth::KeyScope;

// The actions in `ids` that have no scope.
std::vector<juce::String> untagged(const juce::StringArray& ids) {
    std::vector<juce::String> out;
    for (const auto& id : ids)
        if (!synth::shortcutScopeOf(id).has_value())
            out.push_back(id);
    return out;
}

// A chord as the platform's keyboard sees it: off the Mac JUCE's Cmd is Ctrl, so the two are one modifier there.
juce::KeyPress onPlatform(const juce::KeyPress& key, ShortcutManager::DefaultsPlatform platform) {
    if (!key.isValid() || platform == ShortcutManager::DefaultsPlatform::Mac)
        return key;
    auto flags = key.getModifiers().getRawFlags();
    if ((flags & juce::ModifierKeys::commandModifier) != 0)
        flags = (flags & ~juce::ModifierKeys::commandModifier) | juce::ModifierKeys::ctrlModifier;
    return juce::KeyPress(key.getKeyCode(), juce::ModifierKeys(flags), 0);
}

bool sameChord(const juce::KeyPress& a, const juce::KeyPress& b) {
    return a.isValid() && b.isValid() && ShortcutManager::keyPressMatches(a, b);
}

// Mac defaults tell Cmd from Ctrl; on a Windows/Linux host JUCE's commandModifier IS ctrlModifier, so the Mac table
// collapses (Cmd+F and Ctrl+F look like one chord) and a clash check on it is meaningless. The macOS shard runs it.
bool platformCanBeChecked(ShortcutManager::DefaultsPlatform platform) {
    return platform != ShortcutManager::DefaultsPlatform::Mac ||
           juce::ModifierKeys::commandModifier != juce::ModifierKeys::ctrlModifier;
}

const char* platformName(ShortcutManager::DefaultsPlatform platform) {
    return platform == ShortcutManager::DefaultsPlatform::Mac ? "Mac" : "Windows/Linux";
}

} // namespace

TEST(ShortcutScope, EveryRebindableActionHasAScope) {
    ShortcutManager manager;
    for (const auto& id : untagged(manager.getActionIds()))
        ADD_FAILURE() << "untagged action '" << id
                      << "': give it a scope in Source/ShortcutManager/ShortcutScope.cpp, global with the area it runs "
                         "on (it then works from every focus that passes the key on) or panel with the reason it must "
                         "stay where its area has the keyboard (docs/control/shortcuts-key-scope.md)";
}

TEST(ShortcutScope, APlantedActionWithNoScopeFailsTheGuard) {
    EXPECT_EQ(untagged({"timelineToolRange", "undo", "plantedNewSurfaceAction"}),
              std::vector<juce::String>{"plantedNewSurfaceAction"});
}

TEST(ShortcutScope, TheScopeTableTagsOnlyRealSurfaceActionsOnceEachWithAnOwnerOrAReason) {
    ShortcutManager manager;
    std::set<juce::String> seen;
    for (const auto& id : synth::taggedSurfaceActions()) {
        EXPECT_TRUE(seen.insert(id).second) << "'" << id << "' is tagged twice";
        EXPECT_TRUE(manager.getActionIds().contains(id)) << "'" << id << "' is not an action of the shortcut table";
        EXPECT_EQ(AppCommands::getCommandForAction(id), AppCommands::kNoCommand)
            << "'" << id << "' is a command: commands are dispatched from any focus already and are not tagged";
        const auto scope = synth::shortcutScopeOf(id);
        ASSERT_TRUE(scope.has_value()) << id;
        if (scope->scope != KeyScope::panel)
            EXPECT_NE(scope->owner, synth::KeyOwner::none) << "'" << id << "' names no area to run on";
        if (scope->scope != KeyScope::global)
            EXPECT_TRUE(scope->reason != nullptr && juce::String(scope->reason).isNotEmpty())
                << "'" << id << "' is panel-scoped or visible-editor with no reason";
        if (scope->scope == KeyScope::visibleEditor)
            EXPECT_TRUE(scope->owner == synth::KeyOwner::pianoRoll || scope->owner == synth::KeyOwner::audioClipEditor)
                << "'" << id << "' is a visible-editor key of an area that is no clip editor";
    }
}

TEST(ShortcutScope, NoForwardedActionSharesItsChordWithACommandOrAnotherForwardedOneOnEitherPlatform) {
    for (auto platform : {ShortcutManager::DefaultsPlatform::Mac, ShortcutManager::DefaultsPlatform::Other}) {
        if (!platformCanBeChecked(platform))
            continue;
        ShortcutManager manager;
        manager.setDefaultsPlatform(platform);
        const auto& ids = manager.getActionIds();
        for (const auto& id : ids) {
            const auto scope = synth::shortcutScopeOf(id);
            if (!scope || (scope->scope != KeyScope::global && scope->scope != KeyScope::visibleEditor))
                continue;
            const auto key = onPlatform(manager.getBinding(id), platform);
            for (const auto& other : ids) {
                const auto otherScope = synth::shortcutScopeOf(other);
                if (other == id || !otherScope || otherScope->scope == KeyScope::panel)
                    continue;
                // Only one clip editor is open at a time, so keys of two different editors never meet.
                if (scope->scope == KeyScope::visibleEditor && otherScope->scope == KeyScope::visibleEditor &&
                    scope->owner != otherScope->owner)
                    continue;
                EXPECT_FALSE(sameChord(key, onPlatform(manager.getBinding(other), platform)))
                    << platformName(platform) << ": forwarded '" << id << "' shares "
                    << ShortcutManager::keyPressToDisplayString(key) << " with "
                    << (otherScope->scope == KeyScope::command ? "the command '" : "the forwarded '") << other
                    << "': mark it panel-scoped with that clash as its reason, or move one of the two keys";
            }
        }
    }
}

TEST(ShortcutScope, NoTwoCommandsShareAChordOnEitherPlatform) {
    for (auto platform : {ShortcutManager::DefaultsPlatform::Mac, ShortcutManager::DefaultsPlatform::Other}) {
        if (!platformCanBeChecked(platform))
            continue;
        ShortcutManager manager;
        manager.setDefaultsPlatform(platform);
        const auto& ids = manager.getActionIds();
        for (int i = 0; i < ids.size(); ++i) {
            const auto command = AppCommands::getCommandForAction(ids[i]);
            if (command == AppCommands::kNoCommand)
                continue;
            const auto key = onPlatform(manager.getBinding(ids[i]), platform);
            for (int j = i + 1; j < ids.size(); ++j) {
                const auto other = AppCommands::getCommandForAction(ids[j]);
                if (other == AppCommands::kNoCommand || other == command)
                    continue;
                EXPECT_FALSE(sameChord(key, onPlatform(manager.getBinding(ids[j]), platform)))
                    << platformName(platform) << ": '" << ids[i] << "' and '" << ids[j] << "' share "
                    << ShortcutManager::keyPressToDisplayString(key) << "; the one listed later is never dispatched";
            }
        }
    }
}

TEST(ShortcutScope, TheGlobalKeysOfTheTimelineIncludeTheToolDigitsAndJPF) {
    for (const char* id : {"timelineToolSelect", "timelineToolRange", "timelineToolDraw", "timelineSnapToggle",
                           "timelineLoopSelection", "timelineFollowPlayheadToggle"}) {
        const auto scope = synth::shortcutScopeOf(id);
        ASSERT_TRUE(scope.has_value()) << id;
        EXPECT_EQ(scope->scope, KeyScope::global) << id;
        EXPECT_EQ(scope->owner, synth::KeyOwner::timeline) << id;
    }
    ShortcutManager manager;
    EXPECT_EQ(synth::globalActionsForKey(manager, juce::KeyPress('2', juce::ModifierKeys(), '2')),
              juce::StringArray("timelineToolRange"));
    EXPECT_TRUE(synth::globalActionsForKey(manager, juce::KeyPress('m', juce::ModifierKeys(), 'm')).isEmpty())
        << "Mute Focused Track acts on a focused row and stays in the timeline";
}

// Regression test for FRO3428: the clip editors' verbs acted only with the keyboard inside the editor.
TEST(ShortcutScope, TheClipEditorsVerbsBelongToTheEditorOnScreenAndAreNeverGlobal) {
    const auto expectOwner = [](std::initializer_list<const char*> ids, synth::KeyOwner owner) {
        for (const char* id : ids) {
            const auto scope = synth::shortcutScopeOf(id);
            ASSERT_TRUE(scope.has_value()) << id;
            EXPECT_EQ(scope->scope, KeyScope::visibleEditor) << id;
            EXPECT_EQ(scope->owner, owner) << id;
        }
    };
    expectOwner({"pianoRollQuantise", "pianoRollQuantiseLength", "pianoRollQuantisePitches", "pianoRollQuantiseGroove",
                 "pianoRollMidiFunctions", "pianoRollLegato", "pianoRollFixedLength", "pianoRollDeleteOverlaps",
                 "pianoRollDeleteDuplicates", "pianoRollVelocityUp", "pianoRollVelocityDown"},
                synth::KeyOwner::pianoRoll);
    expectOwner({"timelineClipReverse", "timelineClipNormalize", "timelineClipNormalizeTo", "timelineClipKeepSelection",
                 "timelineClipFadeInShorter", "timelineClipFadeInLonger", "timelineClipFadeOutLonger",
                 "timelineClipFadeOutShorter", "timelineClipGainUp", "timelineClipGainDown", "timelineClipPitchUp",
                 "timelineClipPitchDown"},
                synth::KeyOwner::audioClipEditor);
    ShortcutManager manager;
    const juce::KeyPress q('q', juce::ModifierKeys(), 'q');
    EXPECT_EQ(synth::visibleEditorActionsForKey(manager, q), juce::StringArray("pianoRollQuantise"));
    EXPECT_TRUE(synth::globalActionsForKey(manager, q).isEmpty());
    for (const char* id : {"pianoRollNudgeLeft", "pianoRollTransposeUp", "drumMachineToggleHit", "timelineClipOpen"})
        EXPECT_EQ(synth::shortcutScopeOf(id)->scope, KeyScope::panel) << id << " stays with the focused area";
}

// Regression test for FRO2699: no global key refuses with its area closed. Every one acts on the hidden owner, except
// the AI panel's, whose result lives inside the panel, so those open it first.
TEST(ShortcutScope, NoGlobalKeyRefusesWithItsAreaClosed) {
    int globals = 0;
    for (const auto& id : synth::taggedSurfaceActions()) {
        const auto scope = synth::shortcutScopeOf(id);
        if (scope->scope != KeyScope::global)
            continue;
        ++globals;
        const bool ai = scope->owner == synth::KeyOwner::aiPanel;
        EXPECT_EQ(synth::whenOwnerClosed(id), ai ? synth::WhenOwnerClosed::opensOwner : synth::WhenOwnerClosed::acts)
            << id;
    }
    EXPECT_GE(globals, 30);
    for (const juce::String id : {"timelineToolRange", "timelineGlideBack", "timelineJumpToLocator1"})
        EXPECT_EQ(synth::whenOwnerClosed(id), synth::WhenOwnerClosed::acts) << id;
}
