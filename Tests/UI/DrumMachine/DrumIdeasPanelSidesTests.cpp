// The two sides of the Ideas popover: the switch, the slider and its count, takes that leave the clip alone until "Use
// this", the Undo button, an empty clip, the keys, tooltips and the layout.

#include "../../TestWait.h"
#include "../Layout/RealKeyDelivery.h"
#include "DrumIdeasPanelFixture.h"
#include "UI/DrumMachine/DrumIdeasCounts.h"
#include "UI/DrumMachine/DrumIdeasSliderRow.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/ModuleViews/StepGrid/StepGridRandomizePanel.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

using drum_test::IdeasFixture;
using synth::ui::DrumIdeasPanel;
using synth::ui::drumideas::Side;
using synth::ui::drumideas::Style;

namespace {

/** Every component under `root`, depth first. */
void allUnder(juce::Component& root, std::vector<juce::Component*>& out) {
    for (auto* child : root.getChildren()) {
        out.push_back(child);
        if (dynamic_cast<juce::Slider*>(child) == nullptr && dynamic_cast<juce::Button*>(child) == nullptr &&
            dynamic_cast<synth::ui::CardSegmentedSwitch*>(child) == nullptr)
            allUnder(*child, out);
    }
}

std::vector<juce::Component*> allUnder(juce::Component& root) {
    std::vector<juce::Component*> out;
    allUnder(root, out);
    return out;
}

std::vector<synth::MidiNote> withoutIds(std::vector<synth::MidiNote> notes) {
    for (auto& note : notes)
        note.id = {};
    return notes;
}

bool samePattern(const std::vector<synth::MidiNote>& a, const std::vector<synth::MidiNote>& b) {
    return synth::ui::drumideas::samePattern(withoutIds(a), withoutIds(b));
}

/** A fixture with Rock in the clip, on the "Change this pattern" side, and nothing on the undo stack. */
struct RockFixture : IdeasFixture {
    RockFixture() {
        panel->getStarterButton(Style::Rock).onClick();
        chooseSide(Side::Change); // the panel opened on an empty clip, so on Randomize
        undo.clearUndoHistory();
        panel->refresh();
    }
};

} // namespace

TEST(DrumIdeasSidesTest, TakesLeaveTheClipAloneUntilUseThisAndHearingOneDoesToo) {
    for (const auto side : {Side::Change, Side::Randomize}) {
        RockFixture f;
        f.chooseSide(side);
        const auto before = f.c().notes;
        f.panel->getMakeTakesButton().onClick();
        f.panel->getTakeGrid(0).onClick();
        EXPECT_TRUE(f.panel->getTakeGrid(0).isPlaying());
        EXPECT_FALSE(f.auditions.empty()) << "the take is heard";
        EXPECT_TRUE(samePattern(f.c().notes, before));
        EXPECT_FALSE(f.undo.canUndo());
        const auto take = f.panel->getTakeGrid(1).getNotes();
        f.panel->getUseButton(1).onClick();
        EXPECT_TRUE(samePattern(f.c().notes, take));
        EXPECT_EQ(f.panel->getUseButton(1).getButtonText(), "In your clip");
        EXPECT_EQ(f.panel->getDoneText(), "Take 2 is in your clip");
        f.panel->getUseButton(1).onClick(); // already in: nothing more to do
        f.undo.undo();
        EXPECT_FALSE(f.undo.canUndo()) << "one undo step";
    }
}

TEST(DrumIdeasSidesTest, TakesOutliveUseAndUndoAndRedoWithRollsAndNudges) {
    IdeasFixture f;
    drum_test::DocFollower follow(f.doc, f.grid);
    auto kick = makeNote(0.0, 36, 0.25);
    kick.repeat = 2;
    kick.nudge = 0.25;
    ASSERT_TRUE(f.doc.addNote(f.clip, kick).isValid());
    ASSERT_TRUE(f.doc.addNote(f.clip, makeNote(1.0, 42, 0.25)).isValid());
    f.grid.refreshFromDoc();
    f.undo.clearUndoHistory();
    f.panel->refresh();
    f.panel->getMakeTakesButton().onClick();
    const auto first = f.panel->getTakeGrid(0).getNotes();
    f.panel->getUseButton(0).onClick();
    EXPECT_EQ(f.panel->getUseButton(0).getButtonText(), "In your clip");
    f.panel->getUndoButton().onClick();
    EXPECT_FALSE(f.panel->getTakeGrid(0).isEmptyTake()) << "undo keeps the takes";
    EXPECT_EQ(f.panel->getUseButton(0).getButtonText(), "Use this");
    EXPECT_TRUE(samePattern(f.panel->getTakeGrid(0).getNotes(), first));
    f.undo.redo();
    EXPECT_EQ(f.panel->getUseButton(0).getButtonText(), "In your clip") << "redo";
}

TEST(DrumIdeasSidesTest, AnEditFromOutsideClearsTheTakes) {
    RockFixture f;
    drum_test::DocFollower follow(f.doc, f.grid);
    f.panel->getMakeTakesButton().onClick();
    EXPECT_EQ(f.panel->getMakeTakesButton().getButtonText(), "Make 3 more takes");
    f.doc.addNote(f.clip, makeNote(3.5, 70, 0.25));
    EXPECT_TRUE(f.panel->getTakeGrid(0).isEmptyTake());
    EXPECT_FALSE(f.panel->getUseButton(0).isEnabled());
    EXPECT_EQ(f.panel->getMakeTakesButton().getButtonText(), "Make 3 takes");
}

TEST(DrumIdeasSidesTest, TheSliderRemakesTheSameTakesAndOnlyWhenItsValueChanged) {
    RockFixture f;
    f.panel->getMakeTakesButton().onClick();
    const auto at40 = f.panel->getTakeGrid(0).getNotes();
    auto& slider = f.panel->getAmountSlider();
    slider.setValue(90.0, juce::sendNotificationSync);
    EXPECT_FALSE(samePattern(f.panel->getTakeGrid(0).getNotes(), at40)) << "a key or the wheel remakes at once";
    slider.setValue(40.0, juce::sendNotificationSync);
    EXPECT_TRUE(samePattern(f.panel->getTakeGrid(0).getNotes(), at40)) << "the same seeds";

    slider.onDragStart();
    EXPECT_LT(f.panel->getTakeGrid(0).getAlpha(), 0.9f) << "dragging dims the takes";
    slider.setValue(90.0, juce::sendNotificationSync);
    EXPECT_TRUE(samePattern(f.panel->getTakeGrid(0).getNotes(), at40)) << "not while dragging";
    slider.onDragEnd();
    EXPECT_FALSE(samePattern(f.panel->getTakeGrid(0).getNotes(), at40));
    EXPECT_FLOAT_EQ(f.panel->getTakeGrid(0).getAlpha(), 1.0f);

    f.panel->getTakeGrid(0).onClick();
    slider.onDragStart();
    slider.onDragEnd();
    EXPECT_TRUE(f.panel->getTakeGrid(0).isPlaying()) << "a press that changes nothing leaves the pass running";
    slider.setValue(10.0, juce::sendNotificationSync);
    EXPECT_FALSE(f.panel->getTakeGrid(0).isPlaying()) << "the notes under it changed";
}

TEST(DrumIdeasSidesTest, EachSideKeepsItsOwnSliderAndTakesAndSwitchingStopsTheSound) {
    RockFixture f;
    f.panel->getAmountSlider().setValue(70.0, juce::sendNotificationSync);
    f.panel->getMakeTakesButton().onClick();
    const auto change = f.panel->getTakeGrid(0).getNotes();
    f.panel->getTakeGrid(0).onClick();
    f.chooseSide(Side::Randomize);
    EXPECT_FALSE(f.panel->getAudition().isPlaying());
    EXPECT_TRUE(f.panel->getTakeGrid(0).isEmptyTake());
    EXPECT_EQ(f.panel->getAmountSlider().getValue(), 40.0);
    EXPECT_EQ(f.panel->getAmountSlider().getTitle(), "Hits that play");
    f.chooseSide(Side::Change);
    EXPECT_EQ(f.panel->getAmountSlider().getValue(), 70.0);
    EXPECT_TRUE(samePattern(f.panel->getTakeGrid(0).getNotes(), change));
}

TEST(DrumIdeasSidesTest, TheCountsAndCaptionsSayWhatASettingAndATakeMean) {
    RockFixture f;
    f.panel->finishCountsForTest();
    EXPECT_TRUE(f.panel->getCountText().startsWith("about ")) << f.panel->getCountText();
    const int few = f.panel->getCountText().getTrailingIntValue();
    f.panel->getAmountSlider().setValue(100.0, juce::sendNotificationSync);
    f.panel->finishCountsForTest();
    EXPECT_GT(f.panel->getCountText().getTrailingIntValue(), few);
    EXPECT_EQ(f.panel->getHintText(), "Adds, moves or removes hits, the main kick and snare too.");
    f.panel->getMakeTakesButton().onClick();
    EXPECT_TRUE(f.panel->getTakeCaption(0).endsWith(" gone")) << f.panel->getTakeCaption(0);
    f.chooseSide(Side::Randomize);
    f.panel->getMakeTakesButton().onClick();
    EXPECT_EQ(f.panel->getTakeCaption(0), juce::String((int)f.panel->getTakeGrid(0).getNotes().size()) + " hits");
    EXPECT_EQ(f.panel->getHintText(), "Writes a new pattern. The style above is not used.");
}

TEST(DrumIdeasSidesTest, KeepKickAndSnareKeepsThemInEveryTake) {
    RockFixture f;
    f.chooseSide(Side::Randomize);
    f.panel->getMakeTakesButton().onClick();
    f.panel->getKeepToggle().setToggleState(true, juce::dontSendNotification);
    f.panel->getKeepToggle().onClick();
    const auto kicks = f.pitchCount(36);
    const auto snares = f.pitchCount(38);
    f.panel->getUseButton(0).onClick();
    EXPECT_EQ(f.pitchCount(36), kicks);
    EXPECT_EQ(f.pitchCount(38), snares);
}

TEST(DrumIdeasSidesTest, AnEmptyClipOpensOnRandomizeWithChangeGreyedAndAStarterEnablesIt) {
    IdeasFixture f;
    EXPECT_EQ(f.panel->getSide(), Side::Randomize);
    EXPECT_FALSE(f.panel->getSideSwitch().isSegmentEnabled(0));
    EXPECT_FALSE(f.panel->getKeepToggle().isEnabled());
    EXPECT_FALSE(f.panel->getKeepToggle().getToggleState());
    EXPECT_EQ(f.panel->getHintText(), "This clip is empty, so there is nothing to change yet.");
    f.panel->getStarterButton(Style::House).onClick();
    EXPECT_TRUE(f.panel->getSideSwitch().isSegmentEnabled(0));
    f.chooseSide(Side::Change);
    f.panel->getUndoButton().onClick();
    EXPECT_EQ(f.panel->getSide(), Side::Randomize) << "undo emptied the clip";
}

TEST(DrumIdeasSidesTest, TheSideLastPickedIsTheOneTheNextPanelOpensOn) {
    RockFixture f;
    f.chooseSide(Side::Randomize);
    f.panel.reset();
    f.open();
    EXPECT_EQ(f.panel->getSide(), Side::Randomize);
    f.chooseSide(Side::Change);
    f.panel.reset();
    f.doc.clearNotes(f.clip);
    f.grid.refreshFromDoc();
    f.open();
    EXPECT_EQ(f.panel->getSide(), Side::Randomize);
    f.panel.reset();
    f.doc.addNote(f.clip, makeNote(0.0, 36, 0.25));
    f.grid.refreshFromDoc();
    f.open();
    EXPECT_EQ(f.panel->getSide(), Side::Change) << "an empty clip does not change the choice";
}

TEST(DrumIdeasSidesTest, TheUndoButtonShowsOnlyWhileTheActionIsTheNewestStep) {
    IdeasFixture f;
    drum_test::DocFollower follow(f.doc, f.grid);
    EXPECT_FALSE(f.panel->getUndoButton().isVisible());
    f.panel->getStarterButton(Style::House).onClick();
    EXPECT_TRUE(f.panel->getUndoButton().isVisible());
    EXPECT_EQ(f.panel->getDoneText(), "Filled with House");
    f.panel->getSnareRollButton().onClick();
    EXPECT_EQ(f.panel->getDoneText(), "Snare roll added");
    f.panel->getTomFillButton().onClick();
    EXPECT_EQ(f.panel->getDoneText(), "Tom fill added");
    f.undo.recordTimelineChange(f.doc, [&] { f.doc.addNote(f.clip, makeNote(3.5, 70, 0.25)); });
    f.panel->refresh();
    EXPECT_FALSE(f.panel->getUndoButton().isVisible()) << "another edit is on top";
}

// The document tells its views about an undo before the history has moved, so the panel reads again afterwards.
TEST(DrumIdeasSidesTest, AnUndoFromTheKeyboardHidesTheUndoButtonOfTheUndoneAction) {
    IdeasFixture f;
    drum_test::DocFollower follow(f.doc, f.grid);
    f.panel->getStarterButton(Style::House).onClick();
    f.panel->getSnareRollButton().onClick();
    ASSERT_TRUE(f.panel->getUndoButton().isVisible());
    ASSERT_TRUE(f.undo.undo());
    EXPECT_FALSE(f.panel->getUndoButton().isVisible()) << "the fill under it is not what landed";
    ASSERT_TRUE(f.undo.redo());
    EXPECT_TRUE(f.panel->getUndoButton().isVisible());
    EXPECT_EQ(f.panel->getDoneText(), "Snare roll added");
}

TEST(DrumIdeasSidesTest, ALongClipShowsACountAtOnce) {
    IdeasFixture f;
    ASSERT_TRUE(f.doc.resizeClip(f.clip, 256.0));
    f.grid.refreshFromDoc();
    f.panel->getStarterButton(Style::DrumAndBass).onClick();
    f.chooseSide(Side::Change);
    EXPECT_TRUE(f.panel->getCountText().startsWith("about ")) << "blank while the full count is worked out";
}

TEST(DrumIdeasSidesTest, BothSidesAndEveryStateAreOneSizeAndNothingOverlaps) {
    IdeasFixture f;
    ASSERT_TRUE(f.doc.resizeClip(f.clip, 64.0)); // the longest fill note and counts
    f.grid.refreshFromDoc();
    const auto check = [&](const juce::String& state) {
        SCOPED_TRACE(state.toStdString());
        EXPECT_EQ(f.panel->getWidth(), DrumIdeasPanel::kWidth);
        EXPECT_EQ(f.panel->getHeight(), DrumIdeasPanel::kHeight);
        std::vector<juce::Component*> shown;
        for (auto* child : f.panel->getChildren())
            if (child->isVisible())
                shown.push_back(child);
        for (size_t i = 0; i < shown.size(); ++i) {
            auto* a = shown[i];
            EXPECT_TRUE(f.panel->getLocalBounds().contains(a->getBounds())) << a->getTitle();
            EXPECT_FALSE(a->getBounds().isEmpty()) << a->getTitle();
            for (size_t j = i + 1; j < shown.size(); ++j)
                EXPECT_FALSE(a->getBounds().intersects(shown[j]->getBounds()))
                    << a->getTitle() << " " << a->getBounds().toString() << " / " << shown[j]->getTitle() << " "
                    << shown[j]->getBounds().toString();
        }
        for (auto* c : allUnder(*f.panel)) {
            if (!c->isShowing() && !c->isVisible())
                continue;
            if (auto* label = dynamic_cast<juce::Label*>(c); label != nullptr && label->isVisible()) {
                const float width = juce::GlyphArrangement::getStringWidth(label->getFont(), label->getText());
                const int lines = juce::jmax(1, (int)(label->getHeight() / label->getFont().getHeight()));
                EXPECT_LE(width, label->getWidth() * (lines > 1 ? 1.9f : 1.0f)) << "cut: " << label->getText();
            }
        }
    };
    // The longest strings, measured in the fonts they are drawn with.
    const auto width = [](const juce::Font& font, const juce::String& text) {
        return juce::GlyphArrangement::getStringWidth(font, text);
    };
    const auto caption = f.panel->getTakeCaptionLabel(0).getFont();
    EXPECT_LE(width(caption, "same hits, new loudness"), (float)f.panel->getTakeCaptionLabel(0).getWidth());
    EXPECT_GE(caption.getHeight(), 12.0f) << "explaining text is not tiny";
    const auto end = synth::theme::AppLookAndFeel::uiFont(synth::ui::DrumIdeasSliderRow::kEndFont);
    EXPECT_LE(width(end, "Few"), (float)synth::ui::DrumIdeasSliderRow::kFewWidth);
    EXPECT_LE(width(end, "Many"), (float)synth::ui::DrumIdeasSliderRow::kManyWidth);
    check("empty");
    f.panel->getEveryFourthToggle().setToggleState(true, juce::dontSendNotification);
    f.panel->getStarterButton(Style::DrumAndBass).onClick();
    check("done message");
    EXPECT_EQ(f.panel->getFillsNote(), "replaces the end of bars 4, 8, 12 and so on, kicks stay");
    f.chooseSide(Side::Change);
    EXPECT_EQ(f.panel->getLeanText(), "Leans toward Drum and bass");
    check("change");
    f.panel->getAmountSlider().setValue(100.0, juce::sendNotificationSync);
    f.panel->getMakeTakesButton().onClick();
    check("change takes");
    f.panel->getUseButton(2).onClick();
    check("used");
    f.chooseSide(Side::Randomize);
    check("randomize");
}

TEST(DrumIdeasSidesTest, EveryControlHasANameAndATooltip) {
    RockFixture f;
    f.panel->getMakeTakesButton().onClick();
    int controls = 0;
    for (auto* c : allUnder(*f.panel)) {
        if (!c->getWantsKeyboardFocus())
            continue;
        ++controls;
        EXPECT_TRUE(c->getTitle().isNotEmpty());
        auto* client = dynamic_cast<juce::SettableTooltipClient*>(c);
        ASSERT_NE(client, nullptr) << c->getTitle();
        EXPECT_TRUE(client->getTooltip().isNotEmpty()) << c->getTitle();
    }
    EXPECT_EQ(controls, 1 + 12 + 2 + 1 + 1 + 2 + 1 + 1 + 3 + 3)
        << "undo, starters, fills, every 4th, switch, two sliders, keep, make, takes, uses";
}

// One idea has one label on both Randomize panels: the drum machine's and the step grid's.
TEST(DrumIdeasSidesTest, EachIdeaHasOneLabelAcrossBothRandomizePanels) {
    RockFixture f;
    f.chooseSide(Side::Randomize);
    std::vector<juce::String> words;
    for (auto* c : allUnder(*f.panel)) {
        if (auto* label = dynamic_cast<juce::Label*>(c))
            words.push_back(label->getText());
        if (auto* button = dynamic_cast<juce::Button*>(c))
            words.push_back(button->getButtonText());
        words.push_back(c->getTitle());
    }
    const auto says = [&](const char* text) { return std::find(words.begin(), words.end(), text) != words.end(); };
    struct Idea {
        const char* drum;
        const char* notAlso; // another word for the same idea, which must not be used
    };
    for (const auto& idea :
         {Idea{"Hits that play", "Density"}, Idea{"Hits that play", "Steps that play amount"},
          Idea{"Keep kick and snare", "Keep my rhythm"}, Idea{"Make 3 takes", "Roll"}, Idea{"Few", "Sparse"},
          Idea{"Many", "Busy"}, Idea{"Hits that change", "Amount"}, Idea{"Hits that change", "Change amount"}}) {
        EXPECT_FALSE(says(idea.notAlso)) << idea.notAlso;
        if (juce::String(idea.drum) != "Hits that change" && juce::String(idea.drum) != "Few" &&
            juce::String(idea.drum) != "Many")
            EXPECT_TRUE(says(idea.drum)) << idea.drum;
    }
}

//==============================================================================
// Real key presses, through a window.

namespace {

struct KeyFixture : RockFixture {
    KeyFixture() {
        panel->getMakeTakesButton().onClick();
        panel->addToDesktop(0);
        panel->setVisible(true);
    }
    ~KeyFixture() { panel->removeFromDesktop(); }
    bool press(juce::Component& on, const juce::KeyPress& key) {
        if (!synth::test::real_keys::takeFocus(on))
            return false;
        synth::test::real_keys::deliver(on, key);
        return true;
    }
    juce::Component* focused() { return juce::Component::getCurrentlyFocusedComponent(); }
};

const juce::KeyPress kDown(juce::KeyPress::downKey), kUp(juce::KeyPress::upKey), kLeft(juce::KeyPress::leftKey),
    kRight(juce::KeyPress::rightKey);

} // namespace

TEST(DrumIdeasSidesKeyTest, UpAndDownReachEveryLiveControlAndLeaveTheSwitchAndSliderAlone) {
    KeyFixture f;
    const auto stops = synth::ui::shownFocusableDescendants(*f.panel);
    ASSERT_GE(stops.size(), 20u);
    if (!synth::test::real_keys::takeFocus(*stops.front()))
        GTEST_SKIP() << "no keyboard focus without a display";
    for (size_t i = 0; i + 1 < stops.size(); ++i) {
        SCOPED_TRACE(stops[i]->getTitle().toStdString());
        ASSERT_TRUE(f.press(*stops[i], kDown));
        EXPECT_EQ(f.focused(), stops[i + 1]);
    }
    for (size_t i = stops.size() - 1; i > 0; --i) {
        ASSERT_TRUE(f.press(*stops[i], kUp));
        EXPECT_EQ(f.focused(), stops[i - 1]) << stops[i]->getTitle();
    }
    EXPECT_EQ(f.panel->getSide(), Side::Change) << "walking past the switch and slider changes nothing";
    EXPECT_EQ(f.panel->getAmountSlider().getValue(), 40.0);
}

TEST(DrumIdeasSidesKeyTest, LeftAndRightSwitchSidesAndStepTheSlider) {
    KeyFixture f;
    auto& side = f.panel->getSideSwitch();
    if (!synth::test::real_keys::takeFocus(side))
        GTEST_SKIP() << "no keyboard focus without a display";
    ASSERT_TRUE(f.press(side, kRight));
    EXPECT_EQ(f.panel->getSide(), Side::Randomize);
    ASSERT_TRUE(f.press(side, kLeft));
    EXPECT_EQ(f.panel->getSide(), Side::Change);
    auto& slider = f.panel->getAmountSlider();
    const auto takes = f.panel->getTakeGrid(0).getNotes();
    ASSERT_TRUE(f.press(slider, kRight));
    EXPECT_EQ(slider.getValue(), 41.0);
    ASSERT_TRUE(f.press(slider, kLeft));
    ASSERT_TRUE(f.press(slider, kLeft));
    EXPECT_EQ(slider.getValue(), 39.0);
}

TEST(DrumIdeasSidesKeyTest, SpaceHearsATakeAndUsesItAndTheKeyIsTaken) {
    KeyFixture f;
    auto& mini = f.panel->getTakeGrid(0);
    if (!synth::test::real_keys::takeFocus(mini))
        GTEST_SKIP() << "no keyboard focus without a display";
    auto result = synth::test::real_keys::deliver(mini, synth::test::real_keys::kSpace);
    EXPECT_TRUE(result.handled) << "Space never reaches the transport";
    ASSERT_TRUE(synth::test::waitUntil([&] { return mini.isPlaying(); }, 1000, 10));
    auto& use = f.panel->getUseButton(1);
    const auto take = f.panel->getTakeGrid(1).getNotes();
    ASSERT_TRUE(synth::test::real_keys::takeFocus(use));
    result = synth::test::real_keys::deliver(use, synth::test::real_keys::kSpace);
    EXPECT_TRUE(result.handled);
    EXPECT_TRUE(synth::test::waitUntil([&] { return samePattern(f.c().notes, take); }, 1000, 10));
}
