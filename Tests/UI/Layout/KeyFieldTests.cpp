// Concern: KeyField, the closed box of a key choice: its text, and that its keys open the picker once and are consumed
// (so a focused field's Space never also toggles playback).
#include "../../TestWait.h"
#include "../ModuleViews/StepGrid/StepGridCardFixture.h"
#include "../SourceScan.h"
#include "Music/SongKey.h"
#include "PressProbe.h"
#include "UI/Layout/FollowKeyField.h"
#include "UI/Layout/KeyField.h"
#include "UI/Library/SoundBrowser/SoundFilterPanel.h"
#include "UI/ModuleViews/SequencerKey/SequencerKeyField.h"
#include "UI/PianoRoll/ScaleAssistPanel.h"
#include "UI/Timeline/SongKeyField.h"
#include <gtest/gtest.h>
#include <regex>

using synth::ui::KeyField;

TEST(KeyFieldTest, ShowsTheKeyOrTheNoKeyText) {
    KeyField field;
    EXPECT_EQ(field.getText(), "No key");
    field.setKey(synth::makeScale(9, synth::scalePresetIndex("Natural Minor")));
    EXPECT_EQ(field.getText(), "A Natural Minor");
    field.setKey(std::nullopt);
    field.setNoKeyText("None");
    EXPECT_EQ(field.getText(), "None");
}

// Space is the app's play key, so a Key field no longer opens on it.
TEST(KeyFieldTest, ReturnOpensOnceAndIsConsumedButSpaceUpAndDownAreNot) {
    KeyField field;
    int opened = 0;
    field.onOpen = [&] { ++opened; };
    EXPECT_TRUE(field.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(opened, 1);
    for (const auto& key : {juce::KeyPress(juce::KeyPress::spaceKey), juce::KeyPress(juce::KeyPress::downKey),
                            juce::KeyPress(juce::KeyPress::upKey)}) {
        EXPECT_FALSE(field.keyPressed(key)) << key.getTextDescription() << " bubbles so the app or region takes it";
        EXPECT_EQ(opened, 1);
    }
}

TEST(KeyFieldTest, AClickDoesNotTakeKeyboardFocusButTabReachesIt) {
    KeyField field;
    EXPECT_FALSE(field.getMouseClickGrabsKeyboardFocus());
    EXPECT_TRUE(field.getWantsKeyboardFocus());
}

TEST(KeyFieldTest, ADisabledFieldDoesNotOpen) {
    KeyField field;
    int opened = 0;
    field.onOpen = [&] { ++opened; };
    field.setEnabled(false);
    field.showPopup();
    EXPECT_EQ(opened, 0);
}

TEST(KeyFieldTest, FollowingReadsSongKeyBeforeTheKeyAndSaysSoToTheUser) {
    KeyField field;
    field.setKey(synth::makeScale(2, synth::scalePresetIndex("Dorian")));
    field.setFollowing(true);
    EXPECT_TRUE(field.isFollowing());
    EXPECT_EQ(field.getText(), juce::String::fromUTF8("Song key \xc2\xb7 D Dorian"));
    EXPECT_EQ(field.getTitle(), "Key, following song key");
    EXPECT_EQ(field.getTooltip(), "Following the song key. Click to give this its own key.");

    field.setFollowing(false);
    EXPECT_FALSE(field.isFollowing());
    EXPECT_EQ(field.getText(), juce::String::fromUTF8("D Dorian \xc2\xb7 own"));
    EXPECT_EQ(field.getTitle(), "Key, own key");
}

namespace {

juce::MouseEvent clickEvent(juce::Component& comp, juce::Point<int> pos) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos.toFloat(), juce::ModifierKeys(),
                            0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &comp, &comp, juce::Time::getCurrentTime(), pos.toFloat(),
                            juce::Time::getCurrentTime(), 1, false);
}

/** A real click: mouseDown and mouseUp, then the message loop runs so ComboBox's asynchronous open lands. */
void clickAndSettle(juce::Component& comp) {
    const auto pos = comp.getLocalBounds().getCentre();
    comp.mouseDown(clickEvent(comp, pos));
    comp.mouseUp(clickEvent(comp, pos));
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
}

/** A physical press: mouseDown, the message loop runs while the button is still down (so ComboBox's asynchronous open
 *  lands mid-press), then mouseUp. `opens` is the owner's open count. */
void heldPressAndSettle(juce::Component& comp, const int& opens) {
    const auto pos = comp.getLocalBounds().getCentre();
    const int before = opens;
    ASSERT_NO_FATAL_FAILURE(synth::test::putOnScreen(comp));
    comp.mouseDown(clickEvent(comp, pos));
    synth::test::waitUntil([&] { return opens > before; });
    // A held trackpad press creeps a few pixels, which ComboBox answers with another open request.
    const auto crept = pos.translated(3, 2);
    comp.mouseDrag(juce::MouseEvent(
        juce::Desktop::getInstance().getMainMouseSource(), crept.toFloat(), juce::ModifierKeys(), 0.0f, 0.0f, 0.0f,
        0.0f, 0.0f, &comp, &comp, juce::Time::getCurrentTime(), pos.toFloat(), juce::Time::getCurrentTime(), 1, true));
    synth::test::flushMessageQueue();
    comp.mouseUp(clickEvent(comp, crept));
    synth::test::flushMessageQueue();
}

/** Runs `check` once for every owner of a KeyField, with its field, the number of opens its owner has reached and a
 *  function that closes whatever it opened. */
using KeyFieldCheck =
    std::function<void(juce::Component& field, const int& opens, const std::function<void()>& close, const char* name)>;

void forEachKeyFieldOwner(const KeyFieldCheck& check) {
    int opens = 0;
    std::unique_ptr<juce::Component> held;
    const auto launcher = [&](std::unique_ptr<juce::Component> picker, juce::Rectangle<int>) {
        ++opens;
        held = std::move(picker);
    };
    const std::function<void()> close = [&] { held.reset(); };
    const auto run = [&](juce::Component& field, const char* name) {
        opens = 0;
        check(field, opens, close, name);
        held.reset();
    };

    {
        KeyField field;
        field.setBounds(0, 0, 120, 24);
        field.onOpen = [&] { ++opens; };
        run(field, "KeyField");
    }
    {
        synth::ui::SongKeyField field;
        field.setBounds(0, 0, 120, 24);
        field.pickerLauncher = launcher;
        run(field, "SongKeyField");
    }
    {
        synth::ui::FollowKeyField field;
        field.setBounds(0, 0, 120, 24);
        field.pickerLauncher = launcher;
        run(field, "FollowKeyField");
    }
    {
        stepgrid_test::SeqCard card;
        auto* field =
            card.card != nullptr && card.card->getCardBody() != nullptr
                ? dynamic_cast<synth::ui::SequencerKeyField*>(card.card->getCardBody()->findWidget("scaleRoot"))
                : nullptr;
        ASSERT_NE(field, nullptr);
        field->setSize(120, 24);
        field->pickerLauncher = launcher;
        run(*field, "SequencerKeyField");
    }
    {
        synth::ui::ScaleAssistPanel panel;
        panel.pickerLauncher = launcher;
        auto& field = panel.getKeyField();
        field.setSize(120, 24);
        run(field, "ScaleAssistPanel key field");
    }
    {
        synth::ui::SoundFilterModel model;
        synth::ui::SoundFilterPanel panel(model);
        panel.keyPickerLauncher = launcher;
        auto& field = panel.keyField();
        field.setSize(120, 24);
        run(field, "Sounds Key filter");
    }
}

} // namespace

// Every owner of a KeyField: a second click, after the first picker closed, opens the picker again.
TEST(KeyFieldTest, EveryKeyFieldOpensItsPickerOnASecondClick) {
    forEachKeyFieldOwner(
        [](juce::Component& field, const int& opens, const std::function<void()>& close, const char* name) {
            clickAndSettle(field);
            close();
            clickAndSettle(field);
            EXPECT_EQ(opens, 2) << name;
        });
}

// Regression test for FRO2848: a held press opened the picker on mouseDown and again on mouseUp, which toggled it shut.
TEST(KeyFieldTest, EveryKeyFieldOpensItsPickerOnceForAHeldPress) {
    const synth::test::IgnoreWindowOrder ignoreWindowOrder; // a test window is never the topmost one
    forEachKeyFieldOwner(
        [](juce::Component& field, const int& opens, const std::function<void()>& close, const char* name) {
            heldPressAndSettle(field, opens);
            EXPECT_EQ(opens, 1) << name;
            close();
            heldPressAndSettle(field, opens);
            EXPECT_EQ(opens, 2) << name << ": the next press opens again";
            close();
            clickAndSettle(field);
            EXPECT_EQ(opens, 3) << name << ": a tap after held presses still opens";
        });
}

// A held press can be let go off the field; the field must still open for the next one.
TEST(KeyFieldTest, AHeldPressReleasedOffTheFieldStillLetsTheNextClickOpen) {
    const synth::test::IgnoreWindowOrder ignoreWindowOrder; // a test window is never the topmost one
    KeyField field;
    field.setBounds(0, 0, 120, 24);
    int opens = 0;
    field.onOpen = [&] { ++opens; };
    ASSERT_NO_FATAL_FAILURE(synth::test::putOnScreen(field));

    field.mouseDown(clickEvent(field, field.getLocalBounds().getCentre()));
    synth::test::waitUntil([&] { return opens == 1; });
    field.mouseUp(clickEvent(field, {-50, -50}));
    synth::test::flushMessageQueue();
    EXPECT_EQ(opens, 1);

    clickAndSettle(field);
    synth::test::waitUntil([&] { return opens == 2; });
    EXPECT_EQ(opens, 2);
}

TEST(KeyFieldTest, ASecondClickWhileAPickerIsOpenStillShowsOnePicker) {
    int launched = 0;
    std::unique_ptr<juce::Component> held;
    synth::ui::SongKeyField field;
    field.setBounds(0, 0, 120, 24);
    field.pickerLauncher = [&](std::unique_ptr<juce::Component> picker, juce::Rectangle<int>) {
        ++launched;
        held = std::move(picker);
    };
    clickAndSettle(field);
    // The open is an asynchronous message queued behind whatever an earlier test left pending, so wait for it.
    synth::test::waitUntil([&] { return launched == 1; });
    clickAndSettle(field);
    EXPECT_EQ(launched, 1);
    EXPECT_NE(field.getOpenPicker(), nullptr);
}

// A popup opener that never shows the stock menu leaves ComboBox's "menu active" latch raised, and every later click
// is ignored. Each `void showPopup() override` under Source/ must lower it with hidePopup(), in its own file or its
// sibling .h/.cpp (NoteLengthBox lowers it when its popup closes), or hand on to the stock menu, which lowers it
// itself (HardwarePortView only rereads its list first).
TEST(KeyFieldTest, EveryShowPopupOverrideLowersTheComboMenuLatch) {
    static const std::regex opener(R"(void\s+showPopup\s*\(\s*\)\s*override)");
    static const std::regex lowers(R"(hidePopup\s*\(|ComboBox::showPopup\s*\()");
    const auto& texts = synth::test::source_scan::sourceTexts();
    int found = 0;
    for (const auto& [path, text] : texts) {
        if (!synth::test::source_scan::mentionsAny(text, {"showPopup"}) || !std::regex_search(text, opener))
            continue;
        ++found;
        const auto stem = path.substr(0, path.find_last_of('.'));
        bool lowered = false;
        for (const auto* ext : {".h", ".cpp"}) {
            const auto sibling = texts.find(stem + ext);
            lowered = lowered ||
                      (sibling != texts.end() &&
                       synth::test::source_scan::mentionsAny(sibling->second, {"hidePopup", "ComboBox::showPopup"}) &&
                       std::regex_search(sibling->second, lowers));
        }
        EXPECT_TRUE(lowered) << path
                             << " overrides showPopup() but neither calls hidePopup() nor shows the stock menu, so its "
                                "combo opens only once";
    }
    EXPECT_GE(found, 3);
}
