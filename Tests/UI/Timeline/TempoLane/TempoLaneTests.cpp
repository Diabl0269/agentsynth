// The tempo lane in the timeline: its button and the lane stay joined on every frame of the fold, in every theme; one
// gesture in the curve is one undo step; and whether it is open is kept.

#include "AppUndoManager.h"
#include "Transport/TempoMap.h"
#include "Transport/TransportService.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include "UI/Timeline/AutomationLaneEditor.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

using synth::ui::TempoLane;

namespace {
struct ForceAnimate {
    ForceAnimate() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
    ~ForceAnimate() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(false); }
};

juce::Image snapshotOf(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    c.paintEntireComponent(g, true);
    return image;
}

// The button's row ends where the lane starts and the first track starts where the lane ends, at every step; the
// lane's first pixel row under the button is the lane's own header colour (no gap, no overlap).
void expectJoined(synth::ui::TimelinePanelComponent& panel, const synth::theme::Theme& theme, juce::uint32 header,
                  float t) {
    auto& lane = panel.getTempoLane();
    auto& button = lane.toggleButton();
    const auto where = juce::String(theme.name) + " at t=" + juce::String(t, 2);
    EXPECT_EQ(lane.getY(), panel.getRuler().getBottom()) << where;
    EXPECT_EQ(button.getBottom(), lane.getY()) << where << ": the lane hangs from the button's row";
    EXPECT_EQ(lane.getHeight(), lane.drawnHeight()) << where;
    EXPECT_EQ(panel.getTrackHeaderViewport().getY(), lane.getBottom()) << where << ": the tracks start under it";
    EXPECT_EQ(lane.getX(), panel.getTrackHeaderBounds().getX()) << where;
    // The Tempo chip and the Add chip are one row: same top, same height.
    const auto tempoChip = synth::theme::toolbarChipBounds(button).translated(0.0f, (float)button.getY());
    auto& add = panel.getAddTrackButton();
    const auto addChip = synth::theme::toolbarChipBounds(add).translated(0.0f, (float)add.getY());
    EXPECT_FLOAT_EQ(tempoChip.getY(), addChip.getY()) << where;
    EXPECT_FLOAT_EQ(tempoChip.getHeight(), addChip.getHeight()) << where;
    EXPECT_EQ(button.getX() - add.getRight(), 4) << where << ": Tempo sits right of Add, 4 px apart";
    EXPECT_GT(add.getWidth(), 2 * button.getWidth()) << where << ": Add has most of the row";
    if (lane.getHeight() < 2)
        return;
    const auto image = snapshotOf(panel);
    const int x = button.getBounds().getCentreX();
    EXPECT_EQ(image.getPixelAt(x, lane.getY()).getARGB(), header)
        << where << ": the lane's first row is right under the button's row";
    EXPECT_EQ(
        image.getPixelAt(x, std::min(lane.getBottom() - 1, lane.getY() + TempoLane::kDefaultHeight - 3)).getARGB(),
        header)
        << where << ": down to its moving bottom edge";
    EXPECT_NE(image.getPixelAt(x, (int)tempoChip.getCentreY()).getARGB(), header)
        << where << ": the button's chip is drawn right above it";
}
} // namespace

// Regression test for FRO2916: the lane drawn without its button, so its motion did not come from anywhere.
TEST(TempoLaneTest, TheButtonAndTheLaneStayJoinedThroughTheFoldInEveryTheme) {
    ForceAnimate animate;
    const synth::theme::ThemeManager themes; // the four built-ins: Obsidian, Neon, Warm, Daylight
    ASSERT_GE(themes.getThemes().size(), 4u);
    for (const auto& theme : themes.getThemes()) {
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        synth::TransportService transport;
        synth::ui::TimelinePanelComponent panel;
        panel.setLookAndFeel(&lookAndFeel);
        panel.setTransport(&transport);
        panel.setSize(1200, 420);
        auto& lane = panel.getTempoLane();
        ASSERT_FALSE(lane.isOpen());
        ASSERT_EQ(lane.drawnHeight(), 0);
        // The header cell's colour as it shows in this theme (a glass theme's surface is translucent over the panel),
        // read from the middle of the open lane; folded, the same spot is the panel's own.
        const auto spot = [&] {
            return juce::Point<int>(lane.toggleButton().getBounds().getCentreX(),
                                    panel.getRuler().getBottom() + TempoLane::kDefaultHeight / 2);
        };
        const auto foldedColour = snapshotOf(panel).getPixelAt(spot().x, spot().y).getARGB();
        lane.setOpen(true, false);
        const auto header = snapshotOf(panel).getPixelAt(spot().x, spot().y).getARGB();
        lane.setOpen(false, false);
        ASSERT_NE(header, foldedColour) << theme.name << ": the open lane draws its own header cell";
        expectJoined(panel, theme, header, 0.0f);

        lane.toggleOpen();
        int last = -1;
        for (float t : {0.0f, 0.15f, 0.35f, 0.6f, 0.85f, 1.0f}) {
            lane.stepMotionForTest(t);
            EXPECT_GE(lane.drawnHeight(), last) << "it only grows while opening";
            last = lane.drawnHeight();
            expectJoined(panel, theme, header, t);
        }
        EXPECT_EQ(lane.drawnHeight(), TempoLane::kDefaultHeight);
        EXPECT_TRUE(lane.toggleButton().getToggleState()) << "the button is lit while the lane is open";

        lane.toggleOpen();
        for (float t : {0.0f, 0.3f, 0.7f, 1.0f}) {
            lane.stepMotionForTest(t);
            EXPECT_LE(lane.drawnHeight(), last) << "it only shrinks back into the row while folding";
            last = lane.drawnHeight();
            expectJoined(panel, theme, header, t);
        }
        EXPECT_EQ(lane.drawnHeight(), 0);
        panel.setLookAndFeel(nullptr);
    }
}

// The app's look and feel is the default one, which no lookAndFeelChanged announces: the curve must still take the
// theme's violet (the ruler's tempo-flag colour), not the lane editor's own accent.
TEST(TempoLaneTest, TheCurveIsTheThemesTempoColourFromTheStart) {
    const synth::theme::ThemeManager themes;
    for (const auto& theme : themes.getThemes()) {
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        juce::LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);
        {
            synth::ui::TimelinePanelComponent panel;
            // Made readable on the lane's ground, so the hue is what stays the theme's.
            const auto drawn = panel.getTempoLane().curveEditor().getResolvedCurveColour();
            EXPECT_NEAR(drawn.getHue(), theme.colors.hueViolet.getHue(), 0.02f) << theme.name;
        }
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }
}

TEST(TempoLaneTest, OneGestureInTheCurveIsOneUndoStep) {
    synth::TransportService transport;
    synth::TempoChangeList changes;
    changes.put({4, 60.0, 0, 0}); // a jump to 60 at bar 5
    ASSERT_TRUE(transport.setTempoChanges(changes));
    AppUndoManager undo;
    synth::ui::TimelineViewState view;
    TempoLane lane(view);
    lane.setTransport(&transport);
    int edits = 0;
    synth::TransportDoc committed = transport.getDocumentState();
    lane.onEdit = [&](const synth::TransportDoc& doc) {
        ++edits;
        const auto before = committed;
        ASSERT_TRUE(transport.applyDocumentState(doc));
        undo.recordTransportChange([&](const synth::TransportDoc& d) { transport.applyDocumentState(d); }, before, doc);
        committed = doc;
    };

    // The segment into bar 5 becomes a ramp: 120 to 60 over 4 bars.
    lane.curveEditor().applySegmentCurveChoice(0.0, static_cast<int>(synth::BreakpointCurve::Linear));
    EXPECT_EQ(edits, 1);
    ASSERT_EQ(transport.getDocumentState().changes.count, 1);
    EXPECT_TRUE(transport.getDocumentState().changes.items[0].ramp);
    EXPECT_NEAR(transport.getTempoMap().bpmAtBeat(8.0), 90.0, 1e-9);

    lane.curveEditor().applySegmentCurveChoice(0.0, static_cast<int>(synth::BreakpointCurve::Hold));
    EXPECT_EQ(edits, 2);
    EXPECT_FALSE(transport.getDocumentState().changes.items[0].ramp);

    ASSERT_TRUE(undo.undo());
    lane.sync();
    EXPECT_TRUE(transport.getDocumentState().changes.items[0].ramp) << "one Cmd+Z undoes only the last edit";
    const auto points = lane.shownPointsForTest();
    ASSERT_EQ(points.size(), 2u);
    EXPECT_EQ(points.front().curve, static_cast<int>(synth::BreakpointCurve::Linear)) << "the lane shows the undo";
    ASSERT_TRUE(undo.undo());
    EXPECT_FALSE(transport.getDocumentState().changes.items[0].ramp);
    EXPECT_EQ(edits, 2) << "an undo is no new edit";
}

TEST(TempoLaneTest, WhetherItIsOpenIsKeptAndComesBackWithoutMotion) {
    const auto file = juce::File::createTempFile(".settings");
    juce::PropertiesFile::Options options;
    juce::PropertiesFile settings(file, options);
    synth::ui::TimelineViewState view;
    {
        TempoLane lane(view);
        lane.setSettings(&settings);
        EXPECT_FALSE(lane.isOpen());
        lane.toggleOpen();
        EXPECT_TRUE(settings.getBoolValue("timelineTempoLaneOpen", false));
    }
    TempoLane again(view);
    again.setSettings(&settings);
    EXPECT_TRUE(again.isOpen());
    EXPECT_EQ(again.drawnHeight(), TempoLane::kDefaultHeight);
    file.deleteFile();
}

// Regression test for FRO2871: the closed lane's curve stayed a keyboard stop that showed nothing.
TEST(TempoLaneTest, AClosedLaneIsNoKeyboardStopAndAnOpenOneIs) {
    synth::ui::TimelineViewState view;
    TempoLane lane(view);
    lane.setSize(700, TempoLane::kDefaultHeight);
    EXPECT_FALSE(lane.curveEditor().isVisible()) << "closed: the curve cannot take focus";
    lane.setOpen(true, false);
    EXPECT_TRUE(lane.curveEditor().isVisible());
    lane.setOpen(false, false);
    EXPECT_FALSE(lane.curveEditor().isVisible());
}

// Regression test for FRO3269: a tempo ramp loaded before the panel's first poll (the timeline was hidden at load) was
// taken as the poll's baseline, so the lane stayed flat and the flag showed no slope until the next tempo edit.
TEST(TempoLaneTest, ARampLoadedBeforeTheFirstPollIsDrawnOnIt) {
    synth::TransportService transport;
    synth::ui::TimelinePanelComponent panel;
    panel.setTransport(&transport);
    panel.setSize(1200, 420);

    synth::TempoChangeList changes;
    changes.put({4, 60.0, 0, 0, true}); // ramps from the project's 120 into 60 at bar 5
    ASSERT_TRUE(transport.setTempoChanges(changes));
    panel.updateFromTransport(transport.getPositionSnapshot(), 0.0);

    const auto points = panel.getTempoLane().shownPointsForTest();
    ASSERT_EQ(points.size(), 2u) << "the lane draws the ramp";
    EXPECT_EQ(points.front().curve, static_cast<int>(synth::BreakpointCurve::Linear));

    const auto chips = panel.getRuler().buildTempoChips();
    ASSERT_EQ(chips.size(), 1u);
    EXPECT_EQ(chips[0].slope, -1) << "the flag shows that the tempo falls into it";
    EXPECT_FLOAT_EQ(chips[0].glyph, 1.0f) << "and at full strength at once: a load does not fade";
}
