// EQHintLineTests.cpp -- the EQ window's hint line: what it says for each selection, that its keys are the live
// bindings, its cross-fade, the "All keys" link by keyboard and the list it opens.

#include "../../TestWait.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Chrome/ShortcutHint/ShortcutHintText.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/EQHintLine.h"
#include "UI/ModuleViews/EQKeyList.h"
#include "UI/ModuleViews/EQWindow.h"
#include <gtest/gtest.h>

using synth::ui::EqHint;
using synth::ui::EQHintLine;
using synth::ui::EQKeyList;
using synth::ui::makeEqHint;
using synth::ui::makeEqKeyList;
using synth::ui::hint::formatKeyCapTextForPlatform;

namespace {

juce::StringArray spokenParts(const EqHint& hint) {
    juce::StringArray parts;
    for (const auto& part : hint.parts)
        parts.add(part.spoken());
    return parts;
}

juce::StringArray lines(std::initializer_list<juce::String> parts) {
    juce::StringArray all;
    for (const auto& part : parts)
        all.add(part);
    return all;
}

juce::String cap(int keyCode, int mods = juce::ModifierKeys::noModifiers) {
    return formatKeyCapTextForPlatform(juce::KeyPress(keyCode, mods, 0));
}

struct Rig {
    Rig() {
        eq.setBandEnabled(0, true);
        eq.setBandEnabled(2, true);
        window = std::make_unique<EQWindow>(eq);
        window->setShortcutManager(&shortcuts);
    }
    EQHintLine& hint() { return window->getHintForTest(); }
    ParametricEQModule eq;
    ShortcutManager shortcuts;
    std::unique_ptr<EQWindow> window;
};

struct MotionGuard {
    explicit MotionGuard(bool reduced) {
        synth::ui::setAnimationMode(reduced ? synth::ui::AnimationMode::followSystem : synth::ui::AnimationMode::full);
        synth::ui::setReducedMotionForTest(reduced);
    }
    ~MotionGuard() {
        synth::ui::setReducedMotionForTest(std::nullopt);
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    }
};

} // namespace

TEST(EQHintLine, SaysWhatTheSelectionCanDo) {
    juce::MessageManager::getInstance();
    Rig rig;
    EXPECT_EQ(rig.hint().getHint().lead, "");
    EXPECT_EQ(spokenParts(rig.hint().getHint()),
              lines({"Double-click adds or removes", "Drag a box to select several", "+ adds a band"}));

    rig.window->getCurve().setSelectedBand(2);
    EXPECT_EQ(rig.hint().getHint().lead, "Band 3");
    EXPECT_EQ(spokenParts(rig.hint().getHint()), lines({"Drag moves", "Scroll changes width", "Right-click for type",
                                                        "S solos", cap(juce::KeyPress::backspaceKey) + " removes"}));
    EXPECT_TRUE(rig.hint().getTitle().startsWith("Band 3: ")) << "a screen reader reads the line";

    rig.window->getCurve().setSelection({0, 2}, 2, 0);
    EXPECT_EQ(rig.hint().getHint().lead, "2 bands");
    EXPECT_EQ(spokenParts(rig.hint().getHint()), lines({"Drag moves them", "Shift-click adds or drops one",
                                                        cap(juce::KeyPress::backspaceKey) + " removes"}));

    rig.window->getCurve().setSelectedBand(-1);
    EXPECT_EQ(rig.hint().getHint().lead, "");

    rig.window->getCurve().setSelectedBand(1); // an off band, as Tab into the window lands on band 1 before any is on
    EXPECT_EQ(rig.hint().getHint().lead, "") << "no dot to drag, so the line keeps the add hint";
}

TEST(EQHintLine, ItsKeysAreTheLiveBindings) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.window->getCurve().setSelectedBand(0);
    rig.shortcuts.setBinding("eqSolo", juce::KeyPress('h', juce::ModifierKeys::altModifier, 0));
    rig.shortcuts.setBinding("eqRemoveBand", juce::KeyPress());
    rig.shortcuts.dispatchPendingMessages();

    const auto parts = spokenParts(rig.hint().getHint());
    EXPECT_TRUE(parts.contains(cap('h', juce::ModifierKeys::altModifier) + " solos")) << parts.joinIntoString(" | ");
    EXPECT_FALSE(parts.joinIntoString(" ").contains("removes")) << "an unbound key is not named";
#if JUCE_MAC
    EXPECT_FALSE(rig.hint().getHint().spoken().contains("Alt")) << "a Mac has no Alt key";
#endif

    // The list names the same bindings, and drops what is unbound.
    EQKeyList list(&rig.shortcuts);
    const auto rows = list.getDescription();
    EXPECT_TRUE(rows.contains("Solo: " + cap('h', juce::ModifierKeys::altModifier))) << rows;
    EXPECT_FALSE(rows.contains("Remove:")) << rows;
}

TEST(EQHintLine, EveryPartStartsWithACapital) {
    ShortcutManager shortcuts;
    const auto startsCapital = [](const juce::String& text) {
        return text.isNotEmpty() && !juce::CharacterFunctions::isLowerCase(text[0]);
    };
    for (const auto& selection : {std::vector<int>{}, {0}, {0, 1}}) {
        const auto hint = makeEqHint(selection, selection.empty() ? -1 : selection.front(), &shortcuts);
        ASSERT_FALSE(hint.parts.empty());
        for (const auto& part : hint.parts)
            EXPECT_TRUE(startsCapital(part.spoken())) << part.spoken();
    }
    for (const auto& section : makeEqKeyList(&shortcuts))
        for (const auto& row : section.rows)
            EXPECT_TRUE(startsCapital(row.action)) << row.action;
}

TEST(EQHintLine, CrossFadesWhenTheWordsChange) {
    juce::MessageManager::getInstance();
    const MotionGuard motion(false);
    Rig rig;
    rig.hint().forceAnimateForTest();
    rig.window->getCurve().setSelectedBand(0);
    EXPECT_EQ(rig.hint().getFadeProgress(), 0.0f) << "nothing pops: the new words start unseen";
    rig.hint().stepFadeForTest(0.0);
    rig.hint().stepFadeForTest(EQHintLine::kFadeMs / 2.0);
    EXPECT_NEAR(rig.hint().getFadeProgress(), 0.5f, 0.15f);
    const float half = rig.hint().getFadeProgress();
    rig.window->getCurve().setSelectedBand(0); // the same words again
    EXPECT_EQ(rig.hint().getFadeProgress(), half) << "an edit that keeps the words does not restart the fade";
    rig.hint().stepFadeForTest(EQHintLine::kFadeMs * 2.0);
    EXPECT_EQ(rig.hint().getFadeProgress(), 1.0f);
}

TEST(EQHintLine, LandsAtOnceUnderReduceMotion) {
    juce::MessageManager::getInstance();
    const MotionGuard motion(true);
    Rig rig;
    rig.hint().forceAnimateForTest();
    rig.window->getCurve().setSelectedBand(0);
    EXPECT_EQ(rig.hint().getFadeProgress(), 1.0f);
}

TEST(EQHintLine, TheAllKeysLinkOpensTheListFromTheKeyboard) {
    juce::MessageManager::getInstance();
    std::unique_ptr<juce::Component> opened;
    synth::ui::test_hooks::popoverLauncherForTest() = [&opened](std::unique_ptr<juce::Component> content,
                                                                juce::Rectangle<int>) -> juce::CallOutBox* {
        opened = std::move(content);
        return nullptr;
    };
    Rig rig;
    auto& link = rig.hint().getAllKeysLink();
    EXPECT_TRUE(link.getWantsKeyboardFocus());
    EXPECT_EQ(link.getTitle(), "All keys");
    EXPECT_TRUE(link.getTooltip().isNotEmpty());
    auto& asComponent = static_cast<juce::Component&>(link);
    EXPECT_FALSE(asComponent.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space stays play/stop";
    EXPECT_TRUE(asComponent.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    synth::test::waitUntil([&opened] { return opened != nullptr; });
    auto* list = dynamic_cast<EQKeyList*>(opened.get());
    ASSERT_NE(list, nullptr);
    EXPECT_TRUE(list->growsFromOpener()) << "it grows out of the link and shrinks back into it";
    EXPECT_EQ(list->getSections().size(), 3u);
    synth::ui::test_hooks::popoverLauncherForTest() = {};
}

// The link sits between the curve and the chips, and the dot's own tip is one short line.
TEST(EQHintLine, ADotsTooltipIsOneShortLine) {
    juce::MessageManager::getInstance();
    Rig rig;
    auto& curve = rig.window->getCurve();
    const auto dot = curve.bandPosition(curve.getBands()[2]);
    const juce::MouseEvent move(juce::Desktop::getInstance().getMainMouseSource(), dot, {}, 0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, &curve, &curve, juce::Time::getCurrentTime(), dot, juce::Time::getCurrentTime(),
                                0, false);
    curve.mouseMove(move);
    EXPECT_EQ(curve.getTooltip(), "Band 3: drag to move, scroll for width");
    curve.mouseExit(move);
    EXPECT_TRUE(curve.getTooltip().startsWith("EQ curve: "));
}

TEST(EQKeyListContents, TheZoomWheelRowNamesItsModifier) {
    const auto command = juce::String(juce::CharPointer_UTF8("\xe2\x8c\x98"));
    juce::StringArray keys;
    for (const auto& section : makeEqKeyList(nullptr))
        for (const auto& row : section.rows)
            if (row.action == "Zoom")
                keys = row.keys;
#if JUCE_MAC
    EXPECT_EQ(keys, juce::StringArray{command + "+Scroll"});
#else
    EXPECT_EQ(keys, juce::StringArray{"Ctrl+Scroll"});
#endif
}
