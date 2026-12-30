// AllEqsTrackListTests.cpp -- the EQ list on a project of its own (docs/layout/visualizers.md#the-track-list): its
// rows, boxes, filter and keys. What an edit does to a real project is in AllEqsListProjectTests.cpp.

#include "../../../TestWait.h"
#include "../../Timeline/TimelinePanel/TimelinePanelTestEvents.h"
#include "../EQCompare/FakeEqCompareSource.h"
#include "FakeEqListProject.h"
#include "Modules/ModuleBase.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/Mixer/MixerEqThumbnail.h"
#include <gtest/gtest.h>

namespace {
using namespace synth::ui;
using Kind = EqDirectoryRow::Kind;
using Cell = EqTrackListRow::Cell;
using Tick = EQCompareModel::Tick;
using Keys = std::vector<juce::String>;

const juce::KeyPress kUp(juce::KeyPress::upKey), kDown(juce::KeyPress::downKey), kLeft(juce::KeyPress::leftKey),
    kRight(juce::KeyPress::rightKey), kReturn(juce::KeyPress::returnKey), kHome(juce::KeyPress::homeKey),
    kEnd(juce::KeyPress::endKey);

/** Drums (Kick, Snare), Bass being edited, Vocal with no EQ, Echo the edited one plays into, one EQ out of the mixer.
 */
class EqTrackList : public ::testing::Test {
protected:
    EqTrackList() {
        project.add("Drums", Kind::Folder, {});
        project.add("Kick", Kind::Track, {"kick-eq"});
        project.add("Snare", Kind::Track, {"snare-eq"});
        project.add("Bass", Kind::Track, {"bass-eq"});
        project.add("Vocal", Kind::Track, {}).takesEq = true;
        project.add("Echo", Kind::Bus, {});
        project.add("title", Kind::UnlistedTitle, {});
        project.add("Spare", Kind::Unlisted, {"spare-eq"});
        project.edited = "bass-eq";
        for (const auto* name : {"Kick", "Snare", "Vocal"})
            source.add(name);
        source.shown.groups = {
            {synth::CompareRow::Kind::Folder, "Drums", "Drums", juce::Colours::orange, {"Kick", "Snare"}}};
        source.shown.playingTogether = {"Kick", "Vocal"};
        source.shown.playsInto = {"Echo"};
        model = std::make_unique<EQCompareModel>(source, "bass-eq");
        list = std::make_unique<AllEqsTrackList>(project);
        list->setSize(AllEqsTrackList::kWidth - 1, 500);
        list->followCompare(model.get());
        list->refresh();
    }

    EqTrackListRow& row(const juce::String& key) {
        auto* found = list->findRow(key);
        EXPECT_NE(found, nullptr) << key;
        return found != nullptr ? *found : list->getPlayingRow();
    }
    bool press(const juce::KeyPress& key) {
        const bool used = list->getRowsArea().keyPressed(key);
        synth::test::flushMessageQueue();
        return used;
    }
    static void click(juce::Button& button) {
        button.triggerClick();
        synth::test::flushMessageQueue();
    }

    synth::test::FakeEqListProject project;
    synth::test::FakeEqCompareSource source;
    std::unique_ptr<EQCompareModel> model;
    std::unique_ptr<AllEqsTrackList> list;
};
} // namespace

TEST_F(EqTrackList, EachRowOffersWhatItsChannelHas) {
    EXPECT_EQ(list->listedKeys(), (Keys{"Drums", "Kick", "Snare", "Bass", "Vocal", "Echo", "title", "Spare"}));
    EXPECT_TRUE(row("Kick").getNameButton().isVisible());
    EXPECT_TRUE(row("Kick").getCurve().isVisible());
    EXPECT_FALSE(row("Kick").getAddButton().isVisible());
    EXPECT_FALSE(row("Drums").getNameButton().isVisible());
    EXPECT_TRUE(row("Vocal").getAddButton().isVisible());
    EXPECT_TRUE(row("Vocal").getAddButton().isEnabled());
    EXPECT_TRUE(row("Echo").getAddButton().isVisible());
    EXPECT_FALSE(row("Echo").getAddButton().isEnabled());
    EXPECT_TRUE(row("Echo").getAddButton().getTooltip().isNotEmpty()) << "says why";
    EXPECT_TRUE(row("Bass").getLook().edited);
    EXPECT_FALSE(row("Kick").getLook().edited);
}

TEST_F(EqTrackList, TheButtonsAskForTheirEdit) {
    click(row("Kick").getNameButton());
    click(row("Kick").getPowerButton());
    click(row("Vocal").getAddButton());
    EXPECT_EQ(project.calls, (Keys{"edit kick-eq", "power kick-eq", "add Vocal"}));
}

TEST_F(EqTrackList, ThePowerButtonNamesItsEqOnceAndStandsClearOfTheName) {
    const auto powerName = [&](const char* name, Kind kind) {
        project.add(name, kind, {juce::String(name) + "-id"});
        list->refresh();
        return row(name).getPowerButton().getTitle();
    };
    EXPECT_EQ(row("Kick").getPowerButton().getTitle(), "Switch off Kick EQ for the whole song");
    EXPECT_EQ(powerName("Parametric EQ", Kind::Unlisted), "Switch off Parametric EQ for the whole song");
    EXPECT_EQ(powerName("My filter", Kind::Unlisted), "Switch off My filter for the whole song");
    EXPECT_EQ(powerName("Lead EQ", Kind::Track), "Switch off Lead EQ for the whole song");
    EXPECT_GE(row("Kick").getPowerButton().getX() - row("Kick").getNameButton().getRight(), 4);
}

TEST_F(EqTrackList, ThePowerButtonFadesOutWhereItStoodWhenTheEqGoes) {
    const auto stood = row("Bass").getPowerButton().getBounds();
    for (auto& listed : project.rows.rows)
        if (listed.key == "Bass")
            listed.eqs.clear();
    list->refresh();
    EXPECT_FALSE(row("Bass").getNameButton().isVisible());
    EXPECT_EQ(row("Bass").getPowerButton().getBounds(), stood);
}

TEST_F(EqTrackList, TheBoxesShowAndChangeTheTicks) {
    EXPECT_EQ(row("Bass").getLook().cell, Cell::Editing);
    EXPECT_EQ(row("Spare").getLook().cell, Cell::Empty);
    click(row("Kick").getTickBox());
    EXPECT_EQ(model->compared(), Keys{"Kick"});
    EXPECT_EQ(row("Kick").getLook().tick, Tick::On);
    EXPECT_EQ(row("Drums").getLook().tick, Tick::Mixed);
    EXPECT_EQ(list->getPlayingRow().getLook().tick, Tick::Mixed);
    click(row("Drums").getTickBox());
    EXPECT_EQ(model->compared(), (Keys{"Kick", "Snare"}));
    EXPECT_EQ(row("Drums").getLook().tick, Tick::On);
    click(row("Drums").getTickBox());
    EXPECT_TRUE(model->compared().empty());
    click(list->getPlayingRow().getTickBox());
    EXPECT_EQ(model->compared(), (Keys{"Kick", "Vocal"}));
    model->untick({"Vocal"}); // from anywhere else, the button's own list among them
    EXPECT_EQ(row("Vocal").getLook().tick, Tick::Off);
}

TEST_F(EqTrackList, AChannelTheEqPlaysIntoHasABoxThatSaysWhyNot) {
    auto& box = row("Echo").getTickBox();
    EXPECT_TRUE(box.isVisible());
    EXPECT_FALSE(box.isEnabled());
    EXPECT_TRUE(box.getTooltip().contains("plays into"));
    list->getRowsArea().keyPressed(kEnd);
    source.shown.playingTogether.clear();
    model->refresh();
    EXPECT_FALSE(list->getPlayingRow().getTickBox().isEnabled());
}

TEST_F(EqTrackList, WithoutAnEqToCompareThereAreNoBoxes) {
    list->followCompare(nullptr);
    project.edited = {};
    list->refresh();
    EXPECT_FALSE(row("Kick").getTickBox().isVisible());
    EXPECT_FALSE(list->getPlayingRow().getTickBox().isVisible());
    EXPECT_TRUE(row("Kick").getNameButton().isVisible());
}

TEST_F(EqTrackList, TheKeysWalkEditTickAndSwitch) {
    list->focusRows();
    EXPECT_EQ(list->getCursor(), "Bass") << "starts on the EQ being edited";
    press(kUp);
    press(kReturn);
    press(kRight);
    EXPECT_EQ(model->compared(), Keys{"Snare"});
    press(kRight);
    EXPECT_EQ(model->compared(), Keys{"Snare"}) << "Right only ticks";
    press(kLeft);
    EXPECT_TRUE(model->compared().empty());
    press(juce::KeyPress('p'));
    press(kDown);
    press(kDown);
    EXPECT_EQ(list->getCursor(), "Vocal");
    press(kReturn);
    EXPECT_EQ(project.calls, (Keys{"edit snare-eq", "power snare-eq", "add Vocal"}));
    press(kDown);
    press(kDown);
    EXPECT_EQ(list->getCursor(), "Spare") << "the title is no stop";
    press(kDown);
    EXPECT_EQ(list->getCursor(), "Spare");
    press(kHome);
    EXPECT_EQ(list->getCursor(), AllEqsTrackList::kPlayingKey);
    press(kRight);
    EXPECT_EQ(model->compared(), (Keys{"Kick", "Vocal"}));
    press(kEnd);
    EXPECT_EQ(list->getCursor(), "Spare");
}

TEST_F(EqTrackList, SpaceEscapeAndShortcutsAreLeftToTheWindow) {
    list->focusRows();
    EXPECT_FALSE(press(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_FALSE(press(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(press(juce::KeyPress('p', juce::ModifierKeys::commandModifier, 0)));
    EXPECT_TRUE(project.calls.empty());
}

TEST_F(EqTrackList, APressOnARowWithEitherButtonMovesTheCursorThere) {
    const auto pressOn = [](juce::Component& target, juce::ModifierKeys mods) {
        target.mouseDown(makeClickEvent(target, {4.0f, 4.0f}, mods));
    };
    pressOn(row("Kick").getNameButton(), juce::ModifierKeys::leftButtonModifier);
    EXPECT_EQ(list->getCursor(), "Kick");
    pressOn(row("Snare").getTickBox(), juce::ModifierKeys::rightButtonModifier);
    EXPECT_EQ(list->getCursor(), "Snare");
    pressOn(row("Drums"), juce::ModifierKeys::leftButtonModifier);
    EXPECT_EQ(list->getCursor(), "Drums");
    synth::test::flushMessageQueue();
    EXPECT_TRUE(model->compared().empty()) << "a right press ticks nothing";
}

TEST_F(EqTrackList, TheFilterNarrowsTheListAndEscapeClearsItFirst) {
    const auto type = [this](const juce::String& text) {
        list->getFilter().setText(text);
        synth::test::flushMessageQueue(); // the field tells the list a message later
    };
    type("sna");
    EXPECT_EQ(list->listedKeys(), Keys{"Snare"});
    list->getFilter().onEscapeKey();
    synth::test::flushMessageQueue();
    EXPECT_TRUE(list->getFilter().isEmpty());
    EXPECT_EQ(list->listedKeys().size(), 8u);
    type("zzz");
    EXPECT_TRUE(list->listedKeys().empty());
    list->focusRows();
    EXPECT_EQ(list->getCursor(), AllEqsTrackList::kPlayingKey) << "the one line left";
}

TEST_F(EqTrackList, ARefreshKeepsTheRowsAndTheCursor) {
    list->focusRows();
    press(kUp);
    auto* kept = list->findRow("Snare");
    project.rows.rows.erase(project.rows.rows.begin() + 1); // Kick
    project.add("Lead", Kind::Track, {"lead-eq"});
    list->refresh();
    EXPECT_EQ(list->findRow("Snare"), kept);
    EXPECT_EQ(list->getCursor(), "Snare");
    EXPECT_EQ(list->findRow("Kick"), nullptr);
    EXPECT_NE(list->findRow("Lead"), nullptr);
}

TEST_F(EqTrackList, LettingGoUnbindsEveryRowUntilTheNextRefresh) {
    const int before = MixerEqThumbnail::getLiveUnbindCallCountForTest();
    list->letGo();
    EXPECT_EQ(MixerEqThumbnail::getLiveUnbindCallCountForTest() - before, 4);
    EXPECT_EQ(row("Kick").getEqNode(), nullptr);
    list->refresh();
    EXPECT_EQ(row("Kick").getEqNode(), project.nodes["kick-eq"].get());
}

TEST_F(EqTrackList, APowerSwitchedOffShowsOnItsRow) {
    EXPECT_TRUE(row("Kick").getPowerButton().getTooltip().startsWith("Switch off Kick EQ"));
    auto* module = dynamic_cast<ModuleBase*>(project.nodes["kick-eq"]->getProcessor());
    module->setBypassed(true);
    synth::test::flushMessageQueue();
    EXPECT_TRUE(row("Kick").isEqOff());
    EXPECT_TRUE(row("Kick").getPowerButton().getTooltip().startsWith("Switch on Kick EQ"));
}
