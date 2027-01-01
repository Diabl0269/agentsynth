// The tempo lane's height: its bottom edge drags it, the track height keys step it, a double-click resets it, it stays
// joined to the rows below at every height in every theme, and it is kept between sessions.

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
juce::KeyPress altKey(int character) { return juce::KeyPress(character, juce::ModifierKeys::altModifier, 0); }

juce::MouseEvent mouse(juce::Component& c, juce::Point<float> at, juce::Point<float> down, bool dragged) {
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto time = juce::Time::getCurrentTime();
    return juce::MouseEvent(source, at, juce::ModifierKeys::leftButtonModifier, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c,
                            time, down, time, 1, dragged);
}

// A drag of the lane's bottom edge by `delta` px, through the strip's own mouse handlers.
void dragEdge(TempoLane& lane, int delta) {
    auto& handle = lane.heightHandle();
    const auto down = juce::Point<float>(40.0f, 2.0f);
    handle.mouseDown(mouse(handle, down, down, false));
    handle.mouseDrag(mouse(handle, down.translated(0.0f, (float)delta), down, true));
    handle.mouseUp(mouse(handle, down.translated(0.0f, (float)delta), down, true));
}

struct Settings {
    juce::File file = juce::File::createTempFile(".settings");
    juce::PropertiesFile::Options options;
    juce::PropertiesFile properties{file, options};
    ~Settings() { file.deleteFile(); }
};
} // namespace

TEST(TempoLaneHeightTest, TheRowsStartUnderTheLaneAtEveryHeightInEveryTheme) {
    const synth::theme::ThemeManager themes;
    for (const auto& theme : themes.getThemes()) {
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        synth::TransportService transport;
        synth::ui::TimelinePanelComponent panel;
        panel.setLookAndFeel(&lookAndFeel);
        panel.setTransport(&transport);
        panel.setSize(1200, 600);
        auto& lane = panel.getTempoLane();
        lane.setOpen(true, false);
        for (const int height : {TempoLane::kMinHeight, TempoLane::kDefaultHeight, 120, TempoLane::kMaxHeight}) {
            dragEdge(lane, height - lane.drawnHeight());
            const auto where = juce::String(theme.name) + " at " + juce::String(height);
            EXPECT_EQ(lane.getLaneHeight(), height) << where;
            EXPECT_EQ(lane.drawnHeight(), height) << where;
            EXPECT_EQ(lane.getHeight(), height) << where;
            EXPECT_EQ(lane.getY(), panel.getRuler().getBottom()) << where;
            EXPECT_EQ(panel.getTrackHeaderViewport().getY(), lane.getBottom()) << where;
            EXPECT_EQ(lane.curveEditor().getBottom(), height - 2) << where;
            EXPECT_EQ(lane.heightHandle().getBottom(), height) << where << ": the strip is on the bottom edge";

            // A fold from this height only clips the lane and leaves it its height.
            lane.setOpen(false, false);
            EXPECT_EQ(lane.drawnHeight(), 0) << where;
            EXPECT_FALSE(lane.heightHandle().isVisible()) << where;
            lane.setOpen(true, false);
            EXPECT_EQ(lane.drawnHeight(), height) << where;
        }
        panel.setLookAndFeel(nullptr);
    }
}

TEST(TempoLaneHeightTest, TheEdgeStopsAtTheSmallestAndLargestHeightAndADoubleClickResets) {
    synth::ui::TimelineViewState view;
    TempoLane lane(view);
    lane.setSize(700, TempoLane::kDefaultHeight);
    lane.setOpen(true, false);
    dragEdge(lane, -500);
    EXPECT_EQ(lane.getLaneHeight(), TempoLane::kMinHeight);
    dragEdge(lane, 900);
    EXPECT_EQ(lane.getLaneHeight(), TempoLane::kMaxHeight);
    const auto at = juce::Point<float>(10.0f, 2.0f);
    lane.heightHandle().mouseDoubleClick(mouse(lane.heightHandle(), at, at, false));
    EXPECT_EQ(lane.getLaneHeight(), TempoLane::kDefaultHeight);
    EXPECT_EQ(lane.drawnHeight(), TempoLane::kDefaultHeight) << "off screen it lands at once";
}

TEST(TempoLaneHeightTest, TheTrackHeightKeysStepItFromTheFocusedCurve) {
    synth::ui::TimelineViewState view;
    TempoLane lane(view);
    lane.setSize(700, TempoLane::kDefaultHeight);
    EXPECT_FALSE(lane.keyPressed(altKey('='))) << "a folded lane takes no keys";
    lane.setOpen(true, false);
    // The curve has the keyboard: it leaves these keys alone, so they reach the lane above it.
    EXPECT_FALSE(static_cast<juce::Component&>(lane.curveEditor()).keyPressed(altKey('=')));
    ASSERT_TRUE(lane.keyPressed(altKey('=')));
    EXPECT_EQ(lane.getLaneHeight(), 70);
    ASSERT_TRUE(lane.keyPressed(altKey('-')));
    EXPECT_EQ(lane.getLaneHeight(), TempoLane::kDefaultHeight);
    ASSERT_TRUE(lane.keyPressed(altKey('=')));
    ASSERT_TRUE(lane.keyPressed(altKey('0')));
    EXPECT_EQ(lane.getLaneHeight(), TempoLane::kDefaultHeight);
}

TEST(TempoLaneHeightTest, AKeyStepEasesAndADragDoesNot) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    synth::ui::TimelineViewState view;
    TempoLane lane(view);
    lane.setSize(700, TempoLane::kDefaultHeight);
    lane.setOpen(true, false);
    lane.stepHeight(1);
    EXPECT_EQ(lane.drawnHeight(), TempoLane::kDefaultHeight) << "it starts from where it is drawn";
    lane.stepHeightForTest(0.5f);
    EXPECT_EQ(lane.drawnHeight(), 63);
    lane.stepHeightForTest(1.0f);
    EXPECT_EQ(lane.drawnHeight(), 70);
    dragEdge(lane, 30);
    EXPECT_EQ(lane.drawnHeight(), 100) << "a drag follows the pointer";
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST(TempoLaneHeightTest, TheHeightIsKeptAndComesBackWithoutMotion) {
    Settings settings;
    synth::ui::TimelineViewState view;
    {
        TempoLane lane(view);
        lane.setSize(700, TempoLane::kDefaultHeight);
        lane.setSettings(&settings.properties);
        lane.setOpen(true, false);
        dragEdge(lane, 64);
        EXPECT_EQ(settings.properties.getIntValue("timelineTempoLaneHeight"), 120);
    }
    TempoLane again(view);
    again.setSettings(&settings.properties);
    EXPECT_EQ(again.getLaneHeight(), 120);
    EXPECT_EQ(again.drawnHeight(), 120);
}

TEST(TempoLaneHeightTest, AShortPanelCapsTheLaneButKeepsItsHeight) {
    synth::TransportService transport;
    synth::ui::TimelinePanelComponent panel;
    panel.setTransport(&transport);
    panel.setSize(1200, 600);
    auto& lane = panel.getTempoLane();
    lane.setOpen(true, false);
    dragEdge(lane, 900);
    panel.setSize(1200, 260);
    EXPECT_LT(lane.drawnHeight(), TempoLane::kMaxHeight);
    EXPECT_LE(lane.getBottom(), panel.getHeight()) << "its own edge stays reachable";
    EXPECT_EQ(lane.getLaneHeight(), TempoLane::kMaxHeight);
    panel.setSize(1200, 600);
    EXPECT_EQ(lane.drawnHeight(), TempoLane::kMaxHeight);
}

TEST(TempoLaneHeightTest, APressThatNeverMovesKeepsTheHeightOfALaneLaidOutShorter) {
    synth::ui::TimelineViewState view;
    TempoLane lane(view);
    lane.setSize(700, TempoLane::kDefaultHeight);
    lane.setOpen(true, false);
    dragEdge(lane, 900);
    lane.setAvailableHeight(100);
    const auto at = juce::Point<float>(10.0f, 2.0f);
    lane.heightHandle().mouseDown(mouse(lane.heightHandle(), at, at, false));
    lane.heightHandle().mouseUp(mouse(lane.heightHandle(), at, at, false));
    EXPECT_EQ(lane.getLaneHeight(), TempoLane::kMaxHeight);
    EXPECT_EQ(lane.drawnHeight(), 100);
}
