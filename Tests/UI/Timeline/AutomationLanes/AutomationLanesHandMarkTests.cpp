// AutomationLanesHandMarkTests.cpp -- what a lane shows while a hand has its knob: the hand's value in the warning
// colour, a hand in place of the Read picture, a dashed line across the band at the hand's height, and the words for a
// tooltip and a screen reader. The state comes in through the same probe the app wires to the recorder; the recorder's
// side is Tests/Timeline/AutomationHandWinsTests.cpp and the whole path HandOnLaneAppTests.cpp.

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "AutomationLanesTestFixture.h"
#include "Timeline/HandOnLane.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/LaneHand/LaneHandMark.h"

using namespace automation_lanes_test;
using synth::HandOnLane;
using synth::ui::AutomationLaneHeaderComponent;
using synth::ui::LaneControl;
using Phase = synth::HandOnLane::Phase;

namespace {

// One lane at 20 on an open track, a second one nobody touches, and a hand the test puts on the first.
struct HandLanes : LanesPanel {
    synth::theme::AppLookAndFeel laf;
    synth::LaneId lane, other;
    HandOnLane hand; // Phase::None: no hand

    explicit HandLanes(const synth::theme::Theme* theme = nullptr) {
        if (theme != nullptr)
            laf.applyTheme(*theme);
        panel.setLookAndFeel(&laf);
        const auto bass = doc.addTrack(synth::TrackKind::Midi, "Bass");
        lane = addLane(bass, "cutoff");
        other = addLane(bass, "resonance");
        doc.addBreakpoint(lane, 1.0, 20.0);
        panel.setTrackAutomationExpanded(bass, true);
        panel.getAutomationLanes().handProbe = [this](synth::LaneId id, HandOnLane& out) {
            out = id == lane ? hand : HandOnLane{};
            return out.phase != Phase::None;
        };
        poll();
    }
    ~HandLanes() { panel.setLookAndFeel(nullptr); }

    void poll() { // the panel's transport poll, which draws the playhead line and carries the hands with it
        synth::TransportService::PositionSnapshot snapshot;
        snapshot.ppq = 1.0 + 0.001 * ++polls;
        panel.updateFromTransport(snapshot, 0.0);
    }
    void show(Phase phase, double value, float glideLeft = 0.0f) {
        hand = {phase, value, glideLeft, true};
        poll();
    }
    AutomationLaneHeaderComponent& header() { return *panel.laneHeaderForTest(lane); }
    synth::ui::LaneControlChip& chip() { return *header().getControlStrip().chipFor(LaneControl::ReadWrite); }
    synth::ui::LaneHandLine& line() { return header().getHandMark().getLineForTest(); }
    juce::String text() { return header().getReadout().getDisplayedText(); }
    juce::Colour handColour() { return synth::ui::laneHandColour(laf.getTheme()); }
    int polls = 0;
};

bool paints(juce::Component& c, juce::Colour want) {
    const auto image = synth::test::theme_sweep::renderToImage(c);
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x) {
            const auto p = image.getPixelAt(x, y);
            if (p.getAlpha() > 150 && std::abs(p.getRed() - want.getRed()) < 26 &&
                std::abs(p.getGreen() - want.getGreen()) < 26 && std::abs(p.getBlue() - want.getBlue()) < 26)
                return true;
        }
    return false;
}

} // namespace

TEST(AutomationLanesHandMarkTest, AHeldKnobShowsItsValueAHandAndADashedLine) {
    HandLanes f; // off screen, so every change lands at once
    EXPECT_EQ(f.text(), "20.0");
    EXPECT_FALSE(f.line().isVisible());
    EXPECT_FALSE(paints(f.chip(), f.handColour()));

    f.show(Phase::Held, 80.0);
    EXPECT_EQ(f.text(), "80.0") << "the hand's value, not the lane's";
    EXPECT_TRUE(f.header().getReadout().isShowingHand());
    EXPECT_EQ(f.header().getReadout().getTextColour(), f.handColour());
    EXPECT_FLOAT_EQ(f.chip().getHandAmount(), 1.0f);
    EXPECT_TRUE(paints(f.chip(), f.handColour()));
    auto* editor = f.panel.laneEditorForTest(f.lane);
    ASSERT_TRUE(f.line().isVisible());
    EXPECT_EQ(f.line().getParentComponent(), editor);
    EXPECT_EQ(f.line().getWidth(), editor->getWidth()) << "across the whole band";
    EXPECT_NEAR(f.line().getLineYForTest(), editor->valueToY(80.0), 0.51f);
    EXPECT_TRUE(paints(f.line(), f.handColour()));

    f.show(Phase::Held, 60.0);
    EXPECT_EQ(f.text(), "60.0");
    EXPECT_NEAR(f.line().getLineYForTest(), editor->valueToY(60.0), 0.51f) << "the line follows the hand";

    auto& other = *f.panel.laneHeaderForTest(f.other);
    EXPECT_FALSE(other.getReadout().isShowingHand());
    EXPECT_FLOAT_EQ(other.getHandMark().amount(), 0.0f);

    f.show(Phase::None, 0.0);
    EXPECT_EQ(f.text(), "20.0") << "back on the lane";
    EXPECT_FLOAT_EQ(f.chip().getHandAmount(), 0.0f);
    EXPECT_FALSE(f.line().isVisible());
    EXPECT_FALSE(paints(f.chip(), f.handColour()));
    EXPECT_EQ(f.doc.getLane(f.lane)->points.size(), 1u) << "and nothing was written";
}

// In over the shared fade, down with the sound's own glide, value and colour staying the hand's until it lands.
TEST(AutomationLanesHandMarkTest, TheMarkFadesInAndGoesDownWithTheGlide) {
    FadeAnimateGuard animate;
    HandLanes f;
    auto& mark = f.header().getHandMark();
    f.show(Phase::Held, 80.0);
    EXPECT_FLOAT_EQ(mark.amount(), 0.0f) << "it must not pop";
    mark.stepForTest(0.5f);
    EXPECT_NEAR(f.chip().getHandAmount(), 0.5f, 0.01f) << "the chip follows the fade's own frames";
    EXPECT_NEAR(f.line().getAmountForTest(), 0.5f, 0.01f);
    mark.stepForTest(1.0f);
    EXPECT_FLOAT_EQ(mark.amount(), 1.0f);

    f.show(Phase::Waiting, 80.0);
    EXPECT_FLOAT_EQ(mark.amount(), 1.0f) << "let go, but the knob is still the hand's";
    f.show(Phase::Gliding, 50.0, 0.5f);
    EXPECT_NEAR(f.chip().getHandAmount(), 0.5f, 0.01f);
    EXPECT_NEAR(f.line().getAmountForTest(), 0.5f, 0.01f);
    EXPECT_EQ(f.text(), "50.0") << "the gliding value";
    f.show(Phase::Gliding, 25.0, 0.1f);
    EXPECT_NEAR(mark.amount(), 0.1f, 0.01f);
    EXPECT_TRUE(f.header().getReadout().isShowingHand());

    f.show(Phase::Held, 70.0); // grabbed again on the way back: up from where it is
    EXPECT_NEAR(mark.amount(), 0.1f, 0.01f);
    mark.stepForTest(1.0f);
    EXPECT_FLOAT_EQ(mark.amount(), 1.0f);

    f.show(Phase::None, 0.0); // the transport stopped with the hand still on the knob
    EXPECT_FALSE(f.header().getReadout().isShowingHand());
    EXPECT_FLOAT_EQ(mark.amount(), 1.0f) << "it fades out, it does not vanish";
    mark.stepForTest(1.0f);
    EXPECT_FLOAT_EQ(mark.amount(), 0.0f);
    EXPECT_FALSE(f.line().isVisible());
}

// The last frame drawn can be from the middle of the glide. The lane has the knob by then, so the line fades out at the
// value that plays, and keeps to it when the lane moves on; it never hangs where that frame happened to catch it.
TEST(AutomationLanesHandMarkTest, AGlidesLineFadesOutWhereTheLaneHasTheKnob) {
    FadeAnimateGuard animate;
    HandLanes f;
    auto& mark = f.header().getHandMark();
    auto* editor = f.panel.laneEditorForTest(f.lane);
    f.show(Phase::Held, 90.0);
    mark.stepForTest(1.0f);
    f.show(Phase::Gliding, 60.0, 0.5f);
    ASSERT_NEAR(f.line().getLineYForTest(), editor->valueToY(60.0), 0.51f);

    f.show(Phase::None, 20.0);
    EXPECT_NEAR(f.line().getLineYForTest(), editor->valueToY(20.0), 0.51f);
    EXPECT_NEAR(mark.amount(), 0.5f, 0.01f) << "it fades out from there, it does not vanish";
    mark.stepForTest(0.5f);
    ASSERT_TRUE(f.line().isVisible());
    EXPECT_NEAR(f.line().getAmountForTest(), 0.25f, 0.01f);
    EXPECT_NEAR(f.line().getLineYForTest(), editor->valueToY(20.0), 0.51f);
    f.show(Phase::None, 30.0);
    EXPECT_NEAR(f.line().getLineYForTest(), editor->valueToY(30.0), 0.51f) << "the lane moved on";
    mark.stepForTest(1.0f);
    EXPECT_FALSE(f.line().isVisible());

    f.show(Phase::Held, 90.0);
    mark.stepForTest(1.0f);
    f.show(Phase::None, 20.0); // stopped with the hand on it: no glide, so the line stays where the hand was
    mark.stepForTest(0.5f);
    f.show(Phase::None, 20.0);
    EXPECT_NEAR(f.line().getLineYForTest(), editor->valueToY(90.0), 0.51f);
}

TEST(AutomationLanesHandMarkTest, UnderReduceMotionTheMarkSwitches) {
    FadeAnimateGuard animate(synth::ui::AnimationMode::reduced);
    HandLanes f;
    f.show(Phase::Held, 80.0);
    EXPECT_FLOAT_EQ(f.chip().getHandAmount(), 1.0f);
    f.show(Phase::Gliding, 70.0, 0.9f);
    EXPECT_FLOAT_EQ(f.chip().getHandAmount(), 0.0f);
    EXPECT_FALSE(f.line().isVisible());
    EXPECT_EQ(f.text(), "70.0") << "the value still says what plays";
}

TEST(AutomationLanesHandMarkTest, AScreenReaderAndATooltipHearTheHand) {
    HandLanes f;
    const auto plainDescription = f.header().getDescription();
    const auto plainTip = f.chip().getTooltip();
    f.show(Phase::Held, 80.0);
    EXPECT_TRUE(f.header().getDescription().startsWith(plainDescription));
    EXPECT_TRUE(f.header().getDescription().contains("Your hand has this knob")) << f.header().getDescription();
    EXPECT_TRUE(f.chip().getTooltip().contains("It takes over again")) << f.chip().getTooltip();
    EXPECT_TRUE(f.header().getReadout().getTitle().contains("your hand")) << f.header().getReadout().getTitle();
    EXPECT_EQ(f.header().getReadout().getDescription(), "80.0");
    EXPECT_FALSE(f.line().isAccessible()) << "the line only draws; the header says it";
    f.header().setSharedWith("Bass");
    EXPECT_TRUE(f.header().getDescription().contains("Shared with Bass. Your hand has this knob"))
        << f.header().getDescription();
    f.header().setSharedWith({});

    f.show(Phase::Gliding, 50.0, 0.5f);
    EXPECT_TRUE(f.header().getDescription().contains("taking over again"));
    f.show(Phase::None, 0.0);
    EXPECT_EQ(f.header().getDescription(), plainDescription);
    EXPECT_EQ(f.chip().getTooltip(), plainTip);
}

// The line lies over the points and must not take a click meant for them.
TEST(AutomationLanesHandMarkTest, ThePointUnderTheLineStillTakesTheClick) {
    HandLanes f;
    f.show(Phase::Held, 20.0);
    auto* editor = f.panel.laneEditorForTest(f.lane);
    const juce::Point<int> dot((int)f.panel.getViewState().beatToX(1.0), juce::roundToInt(editor->valueToY(20.0)));
    ASSERT_TRUE(f.line().getBounds().contains(dot));
    EXPECT_EQ(editor->getComponentAt(dot), editor);
}

TEST(AutomationLanesHandMarkTest, TheMarkReadsInEveryTheme) {
    using namespace synth::test::theme_sweep;
    for (const auto& theme : sweepThemes()) {
        SCOPED_TRACE(theme.id.toStdString());
        HandLanes f(&theme);
        f.show(Phase::Held, 80.0);
        EXPECT_GE(contrastRatio(f.header().getReadout().getTextColour(), theme.colors.surface), kMinTextContrast);
        EXPECT_GE(contrastRatio(f.handColour(), theme.colors.bg1), 3.0) << "the dashed line on the band";
        EXPECT_TRUE(paints(f.header().getReadout(), f.handColour()));
        EXPECT_TRUE(paints(f.chip(), f.handColour()));
        EXPECT_TRUE(paints(f.line(), f.handColour()));
        writeSweepPng("lane-hand-header", theme.id, renderToImage(f.header()));
    }
}

// Guards layout-overlap: the mark takes no room of its own, so at every lane height the longest value still ends clear
// of the name and the chips, and the line stays inside the band at both ends of the range.
TEST(AutomationLanesHandMarkTest, NothingOverlapsAtAnyLaneHeight) {
    for (const double scale : {synth::AutomationLane::kMinHeightScale, 1.0, synth::AutomationLane::kMaxHeightScale}) {
        SCOPED_TRACE(scale);
        HandLanes f;
        ASSERT_TRUE(scale == 1.0 || f.doc.setLaneHeightScale(f.lane, scale));
        auto& readout = f.header().getReadout();
        const auto before = readout.getBounds();
        for (const double value : {0.0, 100.0}) {
            f.show(Phase::Held, value);
            EXPECT_EQ(readout.getBounds(), before) << "the mark must not move anything";
            const auto& strip = f.header().getControlStrip();
            EXPECT_FALSE(readout.getBounds().intersects(strip.getBounds()));
            for (auto* child : f.header().getChildren())
                if (child != &readout && child->isVisible())
                    EXPECT_FALSE(child->getBounds().intersects(readout.getBounds())) << child->getName();
            const juce::Font font(
                juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 10.0f, juce::Font::plain));
            EXPECT_LE(juce::GlyphArrangement::getStringWidth(font, f.text()), (float)readout.getWidth());
            const auto* editor = f.panel.laneEditorForTest(f.lane);
            EXPECT_GE(f.line().getLineYForTest(), 0.0f);
            EXPECT_LE(f.line().getLineYForTest(), (float)editor->getHeight());
        }
    }
}
