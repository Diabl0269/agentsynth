// Compare in the EQ window (docs/layout/visualizers.md#comparing-with-other-tracks): what is listened to and when, the
// list by mouse and keyboard, the clash labels and their band, and the project behind it all.

#include "../../../TestWait.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "FakeEqCompareSource.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/EQCompare/EQClashLabel.h"
#include "UI/ModuleViews/EQCompare/EQCompareLayer.h"
#include "UI/ModuleViews/EQCompare/EQComparePopover.h"
#include "UI/ModuleViews/EQCompare/EQCompareRow.h"
#include "UI/ModuleViews/EQWindow.h"
#include <gtest/gtest.h>

namespace {
using namespace synth::ui;
using synth::test::FakeEqCompareSource;
using Tick = EQCompareModel::Tick;

juce::MouseEvent mouseOn(juce::Component& on, juce::Point<float> at, int clicks = 1) {
    return {juce::Desktop::getInstance().getMainMouseSource(),
            at,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            0.0f,
            &on,
            &on,
            juce::Time::getCurrentTime(),
            at,
            juce::Time::getCurrentTime(),
            clicks,
            false};
}

struct WindowRig {
    juce::ScopedJuceInitialiser_GUI gui;
    FakeEqCompareSource source;
    ParametricEQModule eq;
    std::unique_ptr<EQWindow> window;

    explicit WindowRig(std::initializer_list<const char*> names = {"Vocal", "Bass"}) {
        for (const auto* name : names)
            source.add(name);
        window = std::make_unique<EQWindow>(eq);
        window->compareWith(source, "eq");
    }
    EQCompareModel& model() { return window->getCompare()->getModel(); }
    EQCompareLayer& layer() { return window->getCompare()->getLayer(); }
    /** Vocal is at the edited channel's pitch, so it clashes; Bass is far below. */
    void hear(int passes = 60) {
        for (int i = 0; i < passes; ++i) {
            source.play(1, {{"Vocal", 1010.0}, {"Bass", 60.0}});
            layer().stepForTest(33.0);
        }
    }
};

struct ListRig {
    juce::ScopedJuceInitialiser_GUI gui;
    FakeEqCompareSource source;
    std::shared_ptr<EQCompareModel> model;
    std::unique_ptr<EQComparePopover> list;
    juce::Component* focused = nullptr;

    void open() {
        model = std::make_shared<EQCompareModel>(source, "eq");
        list = std::make_unique<EQComparePopover>(model);
        list->getArrowKeysForTest().setFocusHooksForTest(
            {[this] { return focused; }, [this](juce::Component& to) { focused = &to; }});
    }
    EQCompareRow* row(const juce::String& name) {
        for (auto* row : list->getRows())
            if (row->getRowName() == name)
                return row;
        return nullptr;
    }
    bool press(int key) { return list->getArrowKeysForTest().keyPressed(juce::KeyPress(key), focused); }
    juce::StringArray names() {
        juce::StringArray all;
        for (auto* row : list->getRows())
            all.add(row->getRowName());
        return all;
    }
};
} // namespace

// ---- What is listened to -----------------------------------------------------------------------------------------

TEST(EQCompareModel, NothingIsHeardUntilSomethingIsTickedAndSeen) {
    FakeEqCompareSource source;
    source.add("Vocal");
    EQCompareModel model(source, "eq");
    model.toggle({"Vocal"});
    EXPECT_FALSE(model.isListening()) << "ticked, and nobody can see it";
    model.setActive(true);
    EXPECT_TRUE(model.isListening());
    EXPECT_EQ(source.edited.tap->listenerCount(), 1);
    model.setActive(false);
    EXPECT_EQ(source.edited.tap->listenerCount(), 0);
}

TEST(EQCompareModel, TheSetIsHandedOverOnlyWhenItChanges) {
    FakeEqCompareSource source;
    source.add("Vocal");
    source.add("Bass");
    EQCompareModel model(source, "eq");
    model.setActive(true);
    model.toggle({"Vocal"});
    const int before = model.setChangesForTest();
    source.shown.editedName = "Lead";
    for (int i = 0; i < 5; ++i)
        model.refresh();
    EXPECT_EQ(model.setChangesForTest(), before) << "a rename must not blank the picture";

    source.play(30, {{"Vocal", 1010.0}});
    ASSERT_TRUE(model.poll());
    model.toggle({"Bass"});
    EXPECT_EQ(model.setChangesForTest(), before + 1);
    EXPECT_FALSE(model.poll());
    EXPECT_NE(model.frame(), nullptr) << "the old frame stays until the new set has one";
}

TEST(EQCompareModel, ADeletedTrackComesBackTickedAndOnItsNewTap) {
    FakeEqCompareSource source;
    source.add("Vocal");
    source.add("Bass");
    EQCompareModel model(source, "eq");
    model.setActive(true);
    model.toggle({"Vocal", "Bass"});
    const auto oldTap = source.feeds["Vocal"].tap;
    source.remove("Vocal");
    model.refresh();
    EXPECT_EQ(model.compared(), (std::vector<juce::String>{"Bass"}));
    EXPECT_EQ(oldTap->listenerCount(), 0);
    source.add("Vocal");
    model.refresh();
    EXPECT_EQ(model.compared().size(), 2u);
    EXPECT_EQ(source.feeds["Vocal"].tap->listenerCount(), 1);
}

TEST(EQCompareModel, TheTickOrderIsKeptBesideTheMixerOrder) {
    FakeEqCompareSource source;
    source.add("Kick");
    source.add("Bass");
    synth::ui::EQCompareModel model(source, "eq");
    model.toggle({"Bass"});
    model.toggle({"Kick"});
    model.toggle({"Gone"}); // ticked but not in the project
    EXPECT_EQ(model.compared(), (std::vector<juce::String>{"Kick", "Bass"}));
    EXPECT_EQ(model.comparedInTickOrder(), (std::vector<juce::String>{"Bass", "Kick"}));
}

TEST(EQCompareModel, AClosedTapIsLookedUpAgain) {
    FakeEqCompareSource source;
    source.add("Vocal");
    EQCompareModel model(source, "eq");
    model.setActive(true);
    model.toggle({"Vocal"});
    source.play(10, {{"Vocal", 1010.0}});
    ASSERT_TRUE(model.poll());
    const auto oldTap = source.feeds["Vocal"].tap;
    source.feeds["Vocal"].tap = std::make_shared<synth::ListenTap>();
    oldTap->close();
    source.play(3, {{"Vocal", 1010.0}});
    model.poll();
    EXPECT_EQ(source.feeds["Vocal"].tap->listenerCount(), 1);
}

TEST(EQCompareModel, OutlivesItsSource) {
    auto source = std::make_unique<FakeEqCompareSource>();
    source->add("Vocal");
    EQCompareModel model(*source, "eq");
    model.setActive(true);
    model.toggle({"Vocal"});
    source.reset();
    model.refresh();
    EXPECT_TRUE(model.channels().tracks.empty());
    EXPECT_FALSE(model.isListening());
}

// ---- The list ----------------------------------------------------------------------------------------------------

TEST(EQComparePopover, OnePressTicksEveryTrackPlayingAtTheSameTime) {
    ListRig rig;
    for (int i = 0; i < 24; ++i)
        rig.source.add("T" + juce::String(i));
    for (int i = 0; i < 20; ++i)
        rig.source.shown.playingTogether.push_back("T" + juce::String(i));
    rig.open();
    auto* row = rig.list->getRows().front();
    ASSERT_EQ(row->getRowName(), "Playing at the same time");
    row->triggerClick();
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.model->compared().size() == 20u; })) << "no limit";
    EXPECT_EQ(row->getTick(), Tick::On);
    row->triggerClick();
    EXPECT_TRUE(synth::test::waitUntil([&] { return rig.model->compared().empty(); })) << "and unticks them again";
}

TEST(EQComparePopover, AFolderTicksItsTracksAndShowsADashForSome) {
    ListRig rig;
    for (const auto* name : {"Kick", "Snare", "Vocal"})
        rig.source.add(name);
    rig.source.shown.groups.push_back(
        {synth::CompareRow::Kind::Folder, "folder:1", "Drums", juce::Colours::red, {"Kick", "Snare"}});
    rig.open();
    EXPECT_EQ(rig.names().joinIntoString("|"), "Drums|Kick|Snare|Vocal");
    rig.model->toggle({"Kick"});
    EXPECT_EQ(rig.row("Drums")->getTick(), Tick::Mixed);
    rig.model->toggle({"Kick", "Snare"});
    EXPECT_EQ(rig.row("Drums")->getTick(), Tick::On);
    EXPECT_EQ(rig.row("Snare")->getTick(), Tick::On);
}

TEST(EQComparePopover, TheKeysWalkAndTickTheRows) {
    ListRig rig;
    for (const auto* name : {"Kick", "Snare", "Vocal"})
        rig.source.add(name);
    rig.open();
    rig.focused = rig.row("Kick");
    EXPECT_TRUE(rig.press(juce::KeyPress::downKey));
    EXPECT_EQ(rig.focused, rig.row("Snare"));
    EXPECT_TRUE(rig.press(juce::KeyPress::rightKey));
    EXPECT_TRUE(rig.model->isTicked("Snare"));
    EXPECT_TRUE(rig.press(juce::KeyPress::leftKey));
    EXPECT_FALSE(rig.model->isTicked("Snare"));

    auto& row = static_cast<juce::Component&>(*rig.row("Snare"));
    EXPECT_FALSE(row.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space stays play and stop";
    EXPECT_TRUE(row.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(synth::test::waitUntil([&] { return rig.model->isTicked("Snare"); }));
}

TEST(EQComparePopover, LeftOnADashUnticksTheRest) {
    ListRig rig;
    rig.source.add("Kick");
    rig.source.add("Snare");
    rig.source.shown.groups.push_back(
        {synth::CompareRow::Kind::Bus, "bus", "Drum bus", juce::Colours::red, {"Kick", "Snare"}});
    rig.open();
    rig.model->toggle({"Kick"});
    ASSERT_EQ(rig.row("Drum bus")->getTick(), Tick::Mixed);
    EXPECT_TRUE(
        static_cast<juce::Component&>(*rig.row("Drum bus")).keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_TRUE(rig.model->compared().empty());
}

TEST(EQComparePopover, FollowsTheProjectWhileItIsOpen) {
    ListRig rig;
    rig.source.add("Kick");
    rig.source.add("Vocal");
    rig.open();
    auto* vocal = rig.row("Vocal");
    const int tall = rig.list->getHeight();
    rig.source.remove("Kick");
    rig.model->refresh();
    EXPECT_EQ(rig.names().joinIntoString("|"), "Vocal");
    EXPECT_EQ(rig.row("Vocal"), vocal) << "the same row, so its focus survives";
    EXPECT_EQ(vocal->getY(), 0);
    EXPECT_LT(rig.list->getHeight(), tall);
}

TEST(EQComparePopover, ALongListScrollsAndAnEmptyOneSaysSo) {
    ListRig many;
    for (int i = 0; i < 40; ++i)
        many.source.add("T" + juce::String(i));
    many.open();
    EXPECT_LT(many.list->getHeight(), 420);
    EXPECT_EQ(many.list->getRows().size(), 40u);

    ListRig none;
    none.open();
    EXPECT_TRUE(none.list->getRows().empty());
    EXPECT_GT(none.list->getHeight(), 60) << "room for its message";
    const int plain = none.list->getHeight();
    ListRig plugin;
    plugin.source.plugin = true;
    plugin.open();
    EXPECT_GT(plugin.list->getHeight(), plain) << "the plugin's note has its own room";
}

// ---- The window --------------------------------------------------------------------------------------------------

TEST(EQCompareWindow, TheLayerLiesOnTheCurveAtTheSmallestWindow) {
    WindowRig rig;
    rig.window->setSize(EQWindow::kMinWidth, EQWindow::kMinHeight);
    rig.model().toggle({"Vocal", "Bass"});
    EXPECT_EQ(rig.layer().getBounds(), rig.window->getCurve().getBounds());
}

TEST(EQCompareWindow, WithNoProjectThereIsNoCompare) {
    juce::ScopedJuceInitialiser_GUI gui;
    ParametricEQModule eq;
    EXPECT_EQ(EQWindow(eq).getCompare(), nullptr);
}

TEST(EQCompareWindow, AnEqWithNoSingleChannelSaysSoOnlyWhileComparing) {
    WindowRig rig;
    rig.source.shown.noSingleChannel = true;
    rig.model().refresh();
    const auto resting = rig.window->getHintForTest().getHint().spoken();
    rig.model().toggle({"Vocal"});
    EXPECT_TRUE(rig.window->getHintForTest().getHint().spoken().contains("heard at its own output"));
    rig.model().toggle({"Vocal"});
    EXPECT_EQ(rig.window->getHintForTest().getHint().spoken(), resting);
}

TEST(EQCompareWindow, AClashGetsALabelAndTheTrackBesideItNone) {
    WindowRig rig;
    rig.model().toggle({"Vocal", "Bass"});
    rig.hear();
    const auto labels = rig.layer().getLabels();
    ASSERT_EQ(labels.size(), 1u);
    EXPECT_TRUE(labels[0]->getText().startsWith("Vocal, ")) << labels[0]->getText();
    EXPECT_NEAR(labels[0]->frequencyHz(), 1000.0f, 60.0f) << "within a band of the tone both play";
    EXPECT_GT(rig.layer().getLook().heatAt(1000.0f), 0.1f);
    EXPECT_LT(rig.layer().getLook().heatAt(60.0f), 0.01f);
    EXPECT_EQ(labels[0]->getComponentID(), "eqClash:0");
}

TEST(EQCompareWindow, ReturnOrADoubleClickOnALabelAddsABandThere) {
    for (const bool byKey : {true, false}) {
        WindowRig rig;
        int starts = 0, ends = 0;
        rig.window->setGestureCallbacks([&] { ++starts; }, [&] { ++ends; });
        rig.model().toggle({"Vocal"});
        rig.hear();
        ASSERT_EQ(rig.layer().getLabels().size(), 1u);
        auto& label = *rig.layer().getLabels()[0];
        if (byKey)
            EXPECT_TRUE(label.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
        else
            label.mouseDoubleClick(mouseOn(label, label.getLocalBounds().getCentre().toFloat(), 2));
        int on = -1;
        for (int band = 0; band < (int)rig.window->getCurve().getBands().size(); ++band)
            if (rig.window->getCurve().getBands()[(size_t)band].enabled)
                on = band;
        ASSERT_GE(on, 0);
        EXPECT_NEAR(rig.window->getCurve().getBands()[(size_t)on].freqHz, label.frequencyHz(), 15.0f);
        EXPECT_EQ(starts, 1);
        EXPECT_EQ(ends, 1) << "one undo step";
    }
}

TEST(EQCompareWindow, ThePointerOnALabelShowsItsTip) {
    WindowRig rig;
    rig.model().toggle({"Vocal"});
    rig.hear();
    ASSERT_EQ(rig.layer().getLabels().size(), 1u);
    auto& label = *rig.layer().getLabels()[0];
    const auto on = mouseOn(label, label.getLocalBounds().getCentre().toFloat());
    label.mouseEnter(on);
    rig.layer().stepForTest(33.0);
    EXPECT_TRUE(rig.layer().getTip().isShown());
    label.mouseExit(on);
    rig.layer().stepForTest(33.0);
    EXPECT_FALSE(rig.layer().getTip().isShown());
}

TEST(EQCompareWindow, SpaceOnALabelIsLeftToTheAppAndEscapeClosesTheWindow) {
    WindowRig rig;
    rig.model().toggle({"Vocal"});
    rig.hear();
    ASSERT_EQ(rig.layer().getLabels().size(), 1u);
    auto& label = *rig.layer().getLabels()[0];
    EXPECT_FALSE(label.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_FALSE(label.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
}

TEST(EQCompareWindow, AStopTakesTheLabelsWithTheSpectraAndNamesNothingNew) {
    WindowRig rig;
    rig.model().toggle({"Vocal"});
    rig.hear();
    ASSERT_EQ(rig.layer().getLabels().size(), 1u);
    const auto key = rig.layer().getLabels()[0]->key();
    for (double ms = 0.0; ms < 1000.0; ms += 33.0) { // well inside the hold a clash has while the song plays
        rig.source.silence(1);
        rig.layer().stepForTest(33.0);
        for (const auto* label : rig.layer().getLabels())
            EXPECT_EQ(label->key(), key) << "a clash dying down earns no name";
    }
    EXPECT_TRUE(rig.layer().getLabels().empty());
    EXPECT_TRUE(rig.model().isTicked("Vocal"));
}

class EQCompareWindowOnScreen : public NeedsDisplayTest {};

TEST_F(EQCompareWindowOnScreen, NothingIsListenedToWhileTheSongIsScanned) {
    WindowRig rig;
    rig.window->addToDesktop(0);
    rig.window->setVisible(true);
    rig.model().toggle({"Vocal"});
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.model().isListening(); }));
    rig.window->setScanning(true);
    EXPECT_TRUE(synth::test::waitUntil([&] { return !rig.model().isListening(); }));
    EXPECT_FALSE(rig.model().compared().empty()) << "the ticks stay";
    rig.window->setScanning(false);
    EXPECT_TRUE(synth::test::waitUntil([&] { return rig.model().isListening(); }));
}

TEST(EQCompareWindow, UntickingEverythingEmptiesThePlot) {
    WindowRig rig;
    rig.model().toggle({"Vocal"});
    rig.hear();
    rig.model().toggle({"Vocal"});
    for (int i = 0; i < 20; ++i)
        rig.layer().stepForTest(33.0);
    EXPECT_TRUE(rig.layer().getLabels().empty());
    EXPECT_TRUE(rig.layer().getLook().isEmpty());
    EXPECT_EQ(rig.source.edited.tap->listenerCount(), 0);
}

TEST(EQCompareWindow, RestingOnARedRangeExplainsItAndMovingToADotDoesNot) {
    WindowRig rig;
    rig.model().toggle({"Vocal"});
    rig.hear();
    auto& curve = rig.window->getCurve();
    const auto plot = curve.plotArea();
    const juce::Point<float> at{curve.xForFreq(1000.0f), plot.getBottom() - 6.0f};
    rig.layer().mouseMove(mouseOn(curve, at));
    rig.layer().stepForTest(33.0);
    EXPECT_FALSE(rig.layer().getTip().isShown()) << "not while just passing";
    for (int i = 0; i < 15; ++i)
        rig.layer().stepForTest(33.0);
    EXPECT_TRUE(rig.layer().getTip().isShown());
    EXPECT_TRUE(rig.layer().getTip().getText().startsWith("Vocal and Guitar are both loud here"));
    EXPECT_TRUE(rig.layer().getLocalBounds().contains(rig.layer().getTip().getBounds()));
    EXPECT_TRUE(curve.getTooltip().isEmpty()) << "two tips at once would cover the plot";
    rig.layer().mouseExit(mouseOn(curve, at));
    rig.layer().stepForTest(33.0);
    EXPECT_FALSE(rig.layer().getTip().isShown());
    EXPECT_TRUE(curve.getTooltip().isNotEmpty());
}

TEST(EQCompareWindow, TheCurvesHelpTipComesBackWhenTheLayerGoes) {
    WindowRig rig;
    rig.model().toggle({"Vocal"});
    rig.hear();
    auto& curve = rig.window->getCurve();
    const juce::Point<float> at{curve.xForFreq(1000.0f), curve.plotArea().getBottom() - 6.0f};
    auto model = std::make_shared<EQCompareModel>(rig.source, "eq");
    model->toggle({"Vocal"});
    auto layer = std::make_unique<EQCompareLayer>(curve, model);
    layer->setBounds(curve.getLocalBounds());
    layer->mouseMove(mouseOn(*layer, at)); // outside the window, the layer's own coordinates are the curve's
    for (int i = 0; i < 60; ++i) {
        rig.source.play(1, {{"Vocal", 1010.0}});
        layer->stepForTest(33.0);
    }
    ASSERT_TRUE(curve.getTooltip().isEmpty());
    layer.reset();
    EXPECT_TRUE(curve.getTooltip().isNotEmpty());
}
