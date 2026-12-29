// The Controllers panel for a controller that runs by itself
// (docs/control/midi-remote-launch-control-xl3.md#in-the-controllers-panel): the mode switch and "Yours", cells that
// say what the device does and change in place, their fade and glide, the arrow keys, and the inspector's note. The
// panel cases feed the real SurfaceController through the real router.

#include "../../TestWait.h"
#include "ControllerSurfaceTestHelpers.h"
#include "MidiRemote/ControllerTemplates.h"
#include "MidiRemote/Surface/SurfaceController.h"
#include "MidiRemotePanelTestFixture.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ChannelStripModule.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"

#include <functional>

using namespace synth::midi;
using synth::ContinuousTargetKind;
using synth::NodeCommandKind;
using synth::ui::CardSegmentedSwitch;
using synth::ui::ControllerCellLook;
using synth::ui::ControllerSurfaceComponent;
using synth::ui::ControllerSurfacePageStrip;

namespace {

struct ReducedMotion {
    explicit ReducedMotion(bool on) { synth::ui::setReducedMotionForTest(on); }
    ~ReducedMotion() { synth::ui::setReducedMotionForTest(std::nullopt); }
};

ControllerCellLook automaticLook(const juce::String& spoken = "Kick, Pan") {
    ControllerCellLook look;
    look.labelColour = juce::Colours::orange;
    look.valueColour = juce::Colours::orange;
    look.spoken = spoken;
    return look;
}

std::vector<ControllerSurfaceComponent::CellModel> jobModels(const juce::String& label, float value) {
    auto models = midiremote_surface_test::fourControlModel();
    for (auto& model : models) {
        model.assignmentLabel = label;
        model.isWarning = model.isMapped = false;
        model.initialValue = value;
        model.look = automaticLook(label);
    }
    return models;
}

juce::Component* findById(juce::Component& root, const juce::String& id) {
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findById(*child, id))
            return found;
    return nullptr;
}

class PanelInvoker : public RemoteActionInvoker {
public:
    void invokeRemoteCommand(juce::CommandID) override {}
    double getContinuousValue(ContinuousTargetKind) override { return 0.0; }
    void setContinuousValue(ContinuousTargetKind, double) override {}
    bool getContinuousWindow(ContinuousTargetKind, double&, double&) override { return false; }
    void invokeNodeCommand(juce::AudioProcessorGraph::NodeID, NodeCommandKind) override {}
};

class LaunchControlPanelTest : public MidiRemotePanelLiveRefreshTest {
protected:
    void SetUp() override {
        MidiRemotePanelLiveRefreshTest::SetUp();
        remoteEngine_.setDefaultTakeover(synth::Takeover::jump);
        synth::ControllerProfile profile;
        ASSERT_TRUE(loadControllerTemplate("template-novation-launch-control-xl-3", profile));
        profile.id = "xl";
        profile.input.identifier = hostSourceKey();
        ASSERT_TRUE(controller_->addProfile(profile));

        for (int i = 0; i < 2; ++i) {
            strips_.push_back(engine_->getGraph().addNode(std::make_unique<ChannelStripModule>()));
            synth::MixerColumn column;
            column.nodeId = strips_.back()->nodeID;
            column.name = i == 0 ? "Kick" : "Bass";
            columns_.push_back(column);
        }
        router_ = std::make_unique<RemoteSinkRouter>(remoteEngine_);
        surfaces_ = std::make_unique<SurfaceController>(remoteEngine_, *router_, engine_->getGraph(), invoker_, true);
        surfaces_->setClock([this] { return fakeNowMs_; });
        surfaces_->setColumnsProvider([this] { return columns_; });
        surfaces_->setProfiles(controller_->getProfiles());
        surfaces_->refreshLayout();
        surfaces_->drain();
        panel_.setSize(1100, 420);
        panel_.setSurfaceController(surfaces_.get());
        panel_.selectForTest("xl", {});
    }
    void TearDown() override {
        panel_.setSurfaceController(nullptr);
        surfaces_->detachAll();
        surfaces_.reset();
        router_.reset();
        MidiRemotePanelLiveRefreshTest::TearDown();
    }

    void cc(int channel, int number, int value) {
        router_->handleMessage(hostSourceKey(), juce::MidiMessage::controllerEvent(channel, number, value));
        remoteEngine_.drain();
        panel_.refreshActivity();
    }
    juce::String idOf(int index) {
        const auto spec = lcxl::specOf(index);
        for (const auto& profile : controller_->getProfiles())
            for (const auto& control : profile.controls)
                if (control.message == spec)
                    return control.id;
        return {};
    }
    const synth::ui::ControllerSurfaceCell& cell(int index) { return *panel_.findSurfaceCellForTest(idOf(index)); }
    juce::String jobNote() {
        auto* label = dynamic_cast<juce::Label*>(findById(panel_.getInspectorForTest(), "controlJobNote"));
        return label != nullptr && label->isVisible() ? label->getText() : juce::String();
    }

    PanelInvoker invoker_;
    std::vector<juce::AudioProcessorGraph::Node::Ptr> strips_;
    std::vector<synth::MixerColumn> columns_;
    std::unique_ptr<RemoteSinkRouter> router_;
    std::unique_ptr<SurfaceController> surfaces_;
};

} // namespace

// -- The mode switch ----------------------------------------------------------------------------

TEST(MidiRemoteModeSwitch, TheFillSlidesFadesForNoChoiceAndLandsAtOnceWhenAsked) {
    const ReducedMotion motion(false);
    CardSegmentedSwitch control{"Mode", {"Mixer", "Control"}};
    control.setSize(136, 22);
    control.setSelectedIndex(0, juce::dontSendNotification);
    EXPECT_FLOAT_EQ(control.getFillPosition(), 0.0f);
    EXPECT_FLOAT_EQ(control.getFillAlpha(), 1.0f);
    control.setSelectedIndex(1, juce::dontSendNotification);
    EXPECT_FLOAT_EQ(control.getFillPosition(), 1.0f) << "a card's switch lands at once";

    control.setGlidesSelection(true);
    control.setFillGlideOffScreenForTest(true);
    control.setSelectedIndex(0, juce::dontSendNotification);
    control.stepFillGlideForTest(40.0);
    EXPECT_GT(control.getFillPosition(), 0.0f);
    EXPECT_LT(control.getFillPosition(), 1.0f);
    const float midway = control.getFillPosition();
    control.setSelectedIndex(1, juce::dontSendNotification);
    EXPECT_FLOAT_EQ(control.getFillPosition(), midway) << "a change of mind goes on from where the fill is";
    control.stepFillGlideForTest(1000.0);
    EXPECT_FLOAT_EQ(control.getFillPosition(), 1.0f);

    control.clearSelection();
    control.stepFillGlideForTest(40.0);
    EXPECT_FLOAT_EQ(control.getFillPosition(), 1.0f);
    EXPECT_LT(control.getFillAlpha(), 1.0f);
    control.stepFillGlideForTest(1000.0);
    EXPECT_FLOAT_EQ(control.getFillAlpha(), 0.0f);
}

TEST(MidiRemoteModeSwitch, UnderReduceMotionTheFillOnlyFades) {
    const ReducedMotion motion(true);
    CardSegmentedSwitch control{"Mode", {"Mixer", "Control"}};
    control.setSelectedIndex(0, juce::dontSendNotification);
    control.setGlidesSelection(true);
    control.setFillGlideOffScreenForTest(true);
    control.setSelectedIndex(1, juce::dontSendNotification);
    EXPECT_FLOAT_EQ(control.getFillPosition(), 1.0f);
    control.stepFillGlideForTest(1000.0);
    EXPECT_FLOAT_EQ(control.getFillAlpha(), 1.0f);
}

TEST(MidiRemoteModeSwitch, TheStripShowsItWithYoursOnlyForAControllerWithModes) {
    ControllerSurfacePageStrip strip;
    strip.setSize(420, ControllerSurfacePageStrip::kHeight);
    strip.setPages(2, 1);
    const int pagesLeft = strip.getPageButtonForTest(1)->getX();
    auto* yours = findById(strip, "yourPagesLabel");
    ASSERT_NE(yours, nullptr);
    EXPECT_FALSE(strip.getModeSwitch().isVisible());

    std::vector<int> picked;
    strip.onModeSelected = [&](int index) { picked.push_back(index); };
    strip.setModesShown(true, false);
    strip.setMode(0);
    EXPECT_TRUE(strip.getModeSwitch().isVisible());
    EXPECT_TRUE(yours->isVisible());
    EXPECT_GE(strip.getPageButtonForTest(1)->getX(), yours->getRight());
    EXPECT_TRUE(picked.empty()) << "following the device is not a pick";
    EXPECT_TRUE(strip.getModeSwitch().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(picked, std::vector<int>{1});

    strip.setMode(-1);
    EXPECT_EQ(strip.getModeSwitch().getSelectedIndex(), -1);
    EXPECT_TRUE(strip.getModeSwitch().keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_EQ(picked, (std::vector<int>{1, 0})) << "with nothing lit, Left picks the first";

    strip.setModesShown(false, false);
    EXPECT_FALSE(strip.getModeSwitch().isVisible());
    EXPECT_EQ(strip.getPageButtonForTest(1)->getX(), pagesLeft);
}

// -- Cells that change in place -----------------------------------------------------------------

TEST(MidiRemoteSurfaceJobs, ANewJobKeepsTheCellFadesItsLabelAndGlidesItsValue) {
    const ReducedMotion motion(false);
    ControllerSurfaceComponent surface;
    surface.setSize(600, 400);
    surface.setJobMotionOffScreenForTest(true);
    surface.setControls("xl", jobModels("Kick", 0.0f));
    const auto* knob = surface.findCellForTest("knob1");
    surface.setControls("xl", jobModels("Bass", 1.0f));
    ASSERT_EQ(surface.findCellForTest("knob1"), knob) << "the same cell, so a press or the focus on it survives";
    EXPECT_EQ(knob->getAssignmentLabelForTest(), "Bass");
    EXPECT_TRUE(surface.isJobMotionRunningForTest());
    surface.stepJobMotionForTest(60.0);
    EXPECT_GT(knob->getLabelMixForTest(), 0.0f);
    EXPECT_LT(knob->getLabelMixForTest(), 1.0f);
    EXPECT_GT(knob->getShownValueForTest(), 0.0f);
    EXPECT_LT(knob->getShownValueForTest(), 1.0f);
    surface.stepJobMotionForTest(1000.0);
    EXPECT_FLOAT_EQ(knob->getLabelMixForTest(), 1.0f);
    EXPECT_FLOAT_EQ(knob->getShownValueForTest(), 1.0f);
    EXPECT_FALSE(surface.isJobMotionRunningForTest());
}

TEST(MidiRemoteSurfaceJobs, TheWidgetsColourAndItsRestFadeWithTheLabel) {
    for (const bool reduced : {false, true}) {
        const ReducedMotion motion(reduced);
        ControllerSurfaceComponent surface;
        surface.setSize(600, 400);
        surface.setJobMotionOffScreenForTest(true);
        auto models = jobModels("Kick", 0.5f);
        const auto dress = [&](juce::Colour colour, ControllerCellLook::State state) {
            for (auto& model : models) {
                model.look->valueColour = colour;
                model.look->state = state;
            }
            surface.setControls("xl", models);
        };
        dress(juce::Colours::red, ControllerCellLook::State::automatic);
        const auto* knob = surface.findCellForTest("knob1");
        ASSERT_EQ(knob->getShownColourForTest(), juce::Colours::red);

        dress(juce::Colours::blue, ControllerCellLook::State::automatic);
        EXPECT_EQ(knob->getShownColourForTest(), juce::Colours::red) << "nothing jumps when the job changes";
        surface.stepJobMotionForTest(60.0);
        EXPECT_NE(knob->getShownColourForTest(), juce::Colours::red);
        EXPECT_NE(knob->getShownColourForTest(), juce::Colours::blue);
        surface.stepJobMotionForTest(1000.0);
        EXPECT_EQ(knob->getShownColourForTest(), juce::Colours::blue);

        dress(juce::Colours::blue, ControllerCellLook::State::idle);
        surface.stepJobMotionForTest(60.0);
        EXPECT_GT(knob->getPresenceForTest(), 0.0f);
        EXPECT_LT(knob->getPresenceForTest(), 1.0f);
        surface.stepJobMotionForTest(1000.0);
        EXPECT_FLOAT_EQ(knob->getPresenceForTest(), 0.0f);
        EXPECT_FALSE(knob->getWidgetForTest()->isEnabled());
        EXPECT_FLOAT_EQ(knob->getWidgetForTest()->getAlpha(), 1.0f) << "the theme dims it, not twice";
    }
}

TEST(MidiRemoteSurfaceJobs, UnderReduceMotionTheValueLandsAtOnceAndTheLabelStillFades) {
    const ReducedMotion motion(true);
    ControllerSurfaceComponent surface;
    surface.setSize(600, 400);
    surface.setJobMotionOffScreenForTest(true);
    surface.setControls("xl", jobModels("Kick", 0.0f));
    surface.setControls("xl", jobModels("Bass", 1.0f));
    const auto* knob = surface.findCellForTest("knob1");
    EXPECT_FLOAT_EQ(knob->getShownValueForTest(), 1.0f);
    EXPECT_LT(knob->getLabelMixForTest(), 1.0f);
    surface.stepJobMotionForTest(1000.0);
    EXPECT_FLOAT_EQ(knob->getLabelMixForTest(), 1.0f);
}

TEST(MidiRemoteSurfaceJobs, ACellSaysItsJobAndValueAndAnIdleOneRests) {
    ControllerSurfaceComponent surface;
    surface.setSize(600, 400);
    auto models = jobModels("Kick", 0.5f);
    models[0].look = automaticLook("Kick, Pan");
    models[0].valueText = "L20";
    models[1].look->state = ControllerCellLook::State::idle;
    models[3].initialValue = 1.0f;
    surface.setControls("xl", models);
    const auto* knob = surface.findCellForTest("knob1");
    EXPECT_EQ(knob->describeForScreenReader(), "Cutoff: Kick, Pan, L20");
    ASSERT_NE(knob->getWidgetForTest(), nullptr);
    EXPECT_TRUE(knob->getWidgetForTest()->isEnabled());
    EXPECT_FALSE(surface.findCellForTest("fader1")->getWidgetForTest()->isEnabled());
    EXPECT_TRUE(surface.findCellForTest("button1")->isLitForTest());
    surface.setJobValue("knob1", 0.9f, "R80");
    EXPECT_FLOAT_EQ(knob->getShownValueForTest(), 0.9f) << "off screen it lands at once";
    EXPECT_EQ(knob->describeForScreenReader(), "Cutoff: Kick, Pan, R80");
}

TEST(MidiRemoteSurfaceJobs, RowsAreNamedOnlyWhereTheirControlsStillSitSideBySide) {
    ControllerSurfaceComponent surface;
    surface.setSize(600, 400);
    surface.setControls("xl", jobModels("Kick", 0.0f));
    surface.setRowNames({{"Pan", {}, {"knob1", "fader1"}, {}}, {"Split", {}, {"knob1", "pad1"}, {}}});
    const auto& rows = surface.getRowNamesForTest();
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_GE(rows[0].area.getX(), surface.findCellForTest("fader1")->getRight());
    EXPECT_TRUE(rows[1].area.isEmpty());
}

TEST(MidiRemoteSurfaceJobs, ArrowKeysWalkTheControlsAndLeaveAtTheEdges) {
    ControllerSurfaceComponent surface;
    surface.setSize(600, 400);
    surface.setControls("any", midiremote_surface_test::fourControlModel());
    const auto press = [&](int code) { return surface.keyPressed(juce::KeyPress(code)); };
    const auto selected = [&](const char* id) { return surface.findCellForTest(id)->isSelected(); };
    EXPECT_FALSE(press(juce::KeyPress::upKey));
    EXPECT_TRUE(press(juce::KeyPress::downKey));
    EXPECT_TRUE(selected("knob1"));
    EXPECT_TRUE(press(juce::KeyPress::rightKey));
    EXPECT_TRUE(selected("fader1"));
    EXPECT_FALSE(selected("knob1"));
    EXPECT_TRUE(press(juce::KeyPress::rightKey)) << "the end of a row keeps the key";
    EXPECT_TRUE(selected("fader1"));
    EXPECT_TRUE(press(juce::KeyPress::downKey));
    EXPECT_TRUE(selected("button1"));
    EXPECT_FALSE(press(juce::KeyPress::downKey)) << "nothing below: the panel's next control gets it";
}

// -- The panel ----------------------------------------------------------------------------------

TEST_F(LaunchControlPanelTest, ShowsTheModeTheChannelsAndTheRows) {
    auto& strip = panel_.getPageStripForTest();
    EXPECT_TRUE(strip.areModesShown());
    EXPECT_EQ(strip.getModeSwitch().getSelectedIndex(), 0);
    EXPECT_EQ(cell(lcxl::kFader).getAssignmentLabelForTest(), "Kick");
    EXPECT_EQ(cell(lcxl::kFader + 1).getAssignmentLabelForTest(), "Bass");
    ASSERT_TRUE(cell(lcxl::kFader + 2).getLook().has_value());
    EXPECT_EQ(cell(lcxl::kFader + 2).getLook()->state, ControllerCellLook::State::idle);
    EXPECT_TRUE(cell(16).describeForScreenReader().contains("Kick, Pan"));
    const auto& rows = panel_.getSurfaceForTest().getRowNamesForTest();
    ASSERT_EQ(rows.size(), 6u);
    EXPECT_EQ(rows[2].name, "Pan");
    EXPECT_FALSE(rows[2].area.isEmpty()) << "the shipped layout leaves room for the names";
}

TEST_F(LaunchControlPanelTest, FollowsTheDevicesModeAndPicksOneItself) {
    auto& mode = panel_.getPageStripForTest().getModeSwitch();
    cc(7, 30, 2);
    EXPECT_EQ(mode.getSelectedIndex(), 1);
    cc(7, 30, 6);
    EXPECT_EQ(mode.getSelectedIndex(), -1) << "a Custom mode is neither";
    EXPECT_TRUE(mode.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_EQ(surfaces_->jobsFor("xl")->mode, LaunchControlMode::mixer);
}

TEST_F(LaunchControlPanelTest, AMoveOnTheDeviceMovesTheCellAndKeepsIt) {
    const auto* before = &cell(16);
    cc(16, 29, 0);
    EXPECT_EQ(&cell(16), before);
    EXPECT_NEAR(cell(16).getShownValueForTest(), 0.0f, 0.01f);
    cc(1, 65, 127);
    EXPECT_EQ(&cell(16), before) << "new jobs change the cells in place";
    EXPECT_EQ(panel_.getSurfaceForTest().getRowNamesForTest()[4].name, "Record arm");
}

TEST_F(LaunchControlPanelTest, AControlWithNothingToDoRestsUnlit) {
    for (const int index : {lcxl::kTrackLeft, lcxl::kTrackRight, lcxl::kPageUp}) {
        EXPECT_EQ(cell(index).getLook()->state, ControllerCellLook::State::idle);
        auto* button = dynamic_cast<juce::TextButton*>(cell(index).getWidgetForTest());
        ASSERT_NE(button, nullptr);
        EXPECT_FALSE(button->getToggleState()) << index;
    }
    cc(7, 30, 2);
    EXPECT_EQ(cell(16).getLook()->state, ControllerCellLook::State::idle);
    synth::test::waitUntil([&] { return cell(16).getShownValueForTest() < 0.01f; });
    EXPECT_NEAR(cell(16).getShownValueForTest(), 0.0f, 0.01f) << "a resting knob keeps no arc";
}

TEST_F(LaunchControlPanelTest, ANewThemeRecoloursTheCells) {
    const auto before = cell(lcxl::kSoloArm).getLook()->valueColour;
    synth::theme::AppLookAndFeel lf;
    lf.applyTheme(synth::theme::makeNeon());
    panel_.setLookAndFeel(&lf);
    EXPECT_NE(cell(lcxl::kSoloArm).getLook()->valueColour, before);
    panel_.setLookAndFeel(nullptr);
}

TEST_F(LaunchControlPanelTest, AnOwnAssignmentTurnsVioletAndClearingItBringsTheJobBack) {
    const auto id = idOf(16);
    panel_.selectForTest("xl", id);
    EXPECT_TRUE(jobNote().startsWith("Automatic: Kick, Pan")) << jobNote();
    ASSERT_EQ(controller_->assignControl("xl", id, PickTarget::parameter(node_->nodeID, "cutoff")),
              AssignStatus::assigned);
    remoteEngine_.drain();
    panel_.refreshActivity();
    synth::test::waitUntil([&] {
        const auto look = cell(16).getLook();
        return look.has_value() && look->state == ControllerCellLook::State::own;
    });
    ASSERT_TRUE(cell(16).getLook().has_value());
    EXPECT_EQ(cell(16).getLook()->state, ControllerCellLook::State::own);
    EXPECT_TRUE(cell(16).getAssignmentLabelForTest().containsIgnoreCase("cutoff"));
    EXPECT_TRUE(jobNote().contains("Used in Mixer and Control")) << jobNote();
    auto* cutoff = findParameterByID(node_->getProcessor(), "cutoff");
    ASSERT_NE(cutoff, nullptr);
    cutoff->setValueNotifyingHost(0.75f);
    remoteEngine_.drain();
    panel_.refreshActivity();
    synth::test::waitUntil([&] { return std::abs(cell(16).getShownValueForTest() - 0.75f) < 0.02f; });
    EXPECT_NEAR(cell(16).getShownValueForTest(), 0.75f, 0.02f) << "it shows the cutoff, not where the knob was";
    auto* clear = dynamic_cast<juce::TextButton*>(findById(panel_.getInspectorForTest(), "assignmentForgetButton0"));
    ASSERT_NE(clear, nullptr);
    EXPECT_EQ(clear->getButtonText(), "Clear");
    ASSERT_TRUE(clear->onClick != nullptr);
    clear->onClick();
    remoteEngine_.drain();
    panel_.refreshActivity();
    synth::test::waitUntil([&] {
        const auto look = cell(16).getLook();
        return look.has_value() && look->state == ControllerCellLook::State::automatic;
    });
    EXPECT_EQ(cell(16).getLook()->state, ControllerCellLook::State::automatic);
    EXPECT_EQ(cell(16).getAssignmentLabelForTest(), "Kick");
}

TEST_F(LaunchControlPanelTest, WithoutTheSurfacesItReadsLikeAnyOtherController) {
    panel_.setSurfaceController(nullptr);
    panel_.selectForTest("xl", idOf(16));
    EXPECT_FALSE(panel_.getPageStripForTest().areModesShown());
    EXPECT_FALSE(cell(16).getLook().has_value());
    EXPECT_TRUE(panel_.getSurfaceForTest().getRowNamesForTest().empty());
    EXPECT_TRUE(jobNote().isEmpty());
    panel_.setSurfaceController(surfaces_.get());
}

TEST_F(LaunchControlPanelTest, ControlModeNamesTheSelectedModulesSettingsAndChangesThemInPlace) {
    juce::AudioProcessorGraph::NodeID chosen;
    surfaces_->hooks.selectedModule = [&chosen] { return chosen; };
    surfaces_->hooks.describeModule = [](juce::AudioProcessorGraph::NodeID) {
        return std::optional<SurfaceModule>(SurfaceModule{"Kick", juce::Colours::orange, {{"gain", -1}, {"pan", -1}}});
    };
    cc(7, 30, 2);
    const auto* first = &cell(0);
    EXPECT_EQ(first->getAssignmentLabelForTest(), "-");
    EXPECT_TRUE(cell(0).describeForScreenReader().contains("nothing to do")) << "a dark knob reads as any resting one";

    chosen = strips_[0]->nodeID;
    surfaces_->drain();
    panel_.refreshActivity();
    EXPECT_EQ(&cell(0), first) << "the cell is kept, so it cross-fades";
    EXPECT_EQ(cell(0).getAssignmentLabelForTest(),
              findParameterByID(strips_[0]->getProcessor(), "gain")->getName(lcxl::kScreenTextLength));
    EXPECT_EQ(cell(2).getAssignmentLabelForTest(), "-") << "past the module's last setting";
}
