// Concern: the transport bar's tap tempo button and position readout: what a tap series sets, how the digits and the
// button move, the clock readout read through the tempo map, and the display mode a restart brings back.
#include "../../TestWait.h"
#include "Transport/TransportService.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/TimelineTransportBar.h"
#include "UI/Timeline/TransportReadout.h"
#include <gtest/gtest.h>

namespace {
using synth::ui::TimeDisplayMode;
using synth::ui::TimelineTransportBar;

struct BarFixture : ::testing::Test {
    BarFixture() {
        transport.prepare(48000.0, 512);
        bar.setTransport(&transport);
        bar.setSize(900, 35);
        bar.setTapClockForTest([this] { return nowMs; });
    }
    // One tap `gapMs` after the last.
    std::optional<double> tapAfter(double gapMs) {
        nowMs += gapMs;
        return bar.tapTempo();
    }
    synth::TransportService::PositionSnapshot snapshotAtBeat(double beat) {
        synth::TransportService::PositionSnapshot snap;
        snap.ppq = beat;
        return snap;
    }

    synth::TransportService transport;
    TimelineTransportBar bar;
    double nowMs = 10000.0;
};

// A settings file of its own, so a test never touches the developer's preferences.
struct OwnSettings {
    OwnSettings() {
        juce::PropertiesFile::Options options;
        options.applicationName = "TransportReadoutTest" + juce::Uuid().toString();
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
    }
    ~OwnSettings() {
        if (auto* settings = props.getUserSettings())
            settings->getFile().deleteFile();
    }
    juce::ApplicationProperties props;
};
} // namespace

TEST_F(BarFixture, FourTapsHalfASecondApartSetOneTwentyAndTheFirstSetsNothing) {
    ASSERT_TRUE(transport.setBpm(90.0));
    EXPECT_FALSE(tapAfter(0.0).has_value());
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 90.0) << "one tap is no interval";
    tapAfter(500.0);
    tapAfter(500.0);
    const auto last = tapAfter(500.0);
    ASSERT_TRUE(last.has_value());
    EXPECT_DOUBLE_EQ(*last, 120.0);
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 120.0);
}

TEST_F(BarFixture, ThePauseThatEndsASeriesLetsTheNextTapStartFresh) {
    tapAfter(0.0);
    tapAfter(500.0);
    ASSERT_TRUE(bar.isTapSeriesActive());
    nowMs += 2100.0;
    EXPECT_FALSE(bar.isTapSeriesActive());
    EXPECT_FALSE(tapAfter(0.0).has_value()) << "a first tap again";
    EXPECT_DOUBLE_EQ(*tapAfter(400.0), 150.0);
}

TEST_F(BarFixture, TheTempoIsClampedToTheTransportsRange) {
    tapAfter(0.0);
    tapAfter(62.0); // 968 BPM
    const auto fast = tapAfter(62.0);
    ASSERT_TRUE(fast.has_value());
    EXPECT_LE(*fast, synth::TransportService::kMaxBpm);
    nowMs += 3000.0;
    tapAfter(0.0);
    const auto slow = tapAfter(1990.0); // 30.2 BPM: slowest a series can read
    ASSERT_TRUE(slow.has_value());
    EXPECT_GE(*slow, synth::TransportService::kMinBpm);
}

TEST_F(BarFixture, EachTapFlashesTheButtonOnceAndAHeldKeyNeverStacksTheFlash) {
    tapAfter(0.0);
    EXPECT_TRUE(bar.isTapFlashingForTest()) << "every tap flashes, the first included";
    EXPECT_TRUE(synth::test::waitUntil([&] { return !bar.isTapFlashingForTest(); }, 2000));
    tapAfter(20.0);
    EXPECT_FALSE(bar.isTapFlashingForTest()) << "an ignored bounce does not flash";
    tapAfter(480.0);
    EXPECT_TRUE(bar.isTapFlashingForTest());
    // A second tap before the flash ends keeps it lit; only the last tap's timer darkens it.
    tapAfter(100.0);
    EXPECT_TRUE(synth::test::waitUntil([&] { return !bar.isTapFlashingForTest(); }, 2000))
        << "the flash ends by itself";
}

TEST_F(BarFixture, TheButtonAndTheTapKeyReachTheSameTap) {
    tapAfter(0.0);
    nowMs += 500.0;
    bar.getTapButton().onClick(); // the button's click
    EXPECT_DOUBLE_EQ(transport.getDocumentState().bpm, 120.0);
}

TEST_F(BarFixture, AHeldTapKeyTapsOnceUntilItIsLetGo) {
    bool down = true;
    bar.setKeyDownProbeForTest([&down](int) { return down; });
    bar.tapTempoFromKey('T');
    for (int repeat = 0; repeat < 5; ++repeat) {
        nowMs += 500.0;
        EXPECT_FALSE(bar.tapTempoFromKey('T').has_value()) << "an auto-repeat is no tap";
    }
    down = false;
    nowMs = 10500.0;
    EXPECT_TRUE(synth::test::waitUntil([&] { return bar.tapTempoFromKey('T').has_value(); }, 2000))
        << "let go and pressed again, it taps";
}

TEST_F(BarFixture, ATapThatChangesNothingLeavesNoSeriesForTheUndoHistory) {
    tapAfter(0.0);
    tapAfter(500.0); // the song is at 120 already
    EXPECT_EQ(bar.takeTapSeriesId(), 0);
    tapAfter(300.0);
    EXPECT_NE(bar.takeTapSeriesId(), 0);
}

TEST_F(BarFixture, TheClockReadsThroughATempoRamp) {
    synth::TempoChangeList changes;
    synth::TempoChange change;
    change.bar = 2;
    change.bpm = 60.0;
    change.ramp = true;
    ASSERT_TRUE(changes.put(change));
    ASSERT_TRUE(transport.setTempoChanges(changes));
    bar.setTimeDisplayMode(TimeDisplayMode::Time);
    // 120 gliding to 60 over the first 8 beats: 8 ln 2 = 5.55 s, then one beat a second.
    bar.updateFromTransport(snapshotAtBeat(8.0));
    EXPECT_TRUE(bar.getReadoutTextForTest().startsWith("00:05.5")) << bar.getReadoutTextForTest().toStdString();
    bar.updateFromTransport(snapshotAtBeat(12.0));
    EXPECT_TRUE(bar.getReadoutTextForTest().startsWith("00:09.5")) << bar.getReadoutTextForTest().toStdString();
}

TEST_F(BarFixture, TheTapButtonNamesItsKeyInItsTooltipAndHasAScreenReaderName) {
    EXPECT_EQ(bar.getTapButton().getTitle(), "Tap tempo");
    EXPECT_EQ(bar.getBpmLabel().getTitle(), "Tempo");
    EXPECT_FALSE(bar.getTapButton().getTooltip().contains("("));
    bar.setTapShortcut("T");
    EXPECT_TRUE(bar.getTapButton().getTooltip().contains("(T)")) << bar.getTapButton().getTooltip();
    EXPECT_TRUE(bar.getTapButton().getWantsKeyboardFocus());
    EXPECT_EQ(bar.getTapButton().getComponentID(), "timelineTransportTap");
}

TEST_F(BarFixture, TheTempoDigitsEaseToATappedValueAndLandOnIt) {
    ASSERT_TRUE(transport.setBpm(100.0));
    bar.updateFromTransport([&] {
        auto snap = snapshotAtBeat(0.0);
        snap.bpm = 100.0;
        return snap;
    }());
    EXPECT_EQ(bar.getBpmLabel().getText(), "100.0");
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    tapAfter(0.0);
    tapAfter(500.0); // 120
    EXPECT_TRUE(bar.isBpmEasingForTest());
    EXPECT_EQ(bar.getBpmLabel().getText(), "100.0") << "still on the old digits at the first frame";
    bar.completeBpmEaseForTest();
    EXPECT_EQ(bar.getBpmLabel().getText(), "120.0");
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST_F(BarFixture, APollDuringTheEaseLeavesTheDigitsAlone) {
    auto old = snapshotAtBeat(0.0);
    old.bpm = 100.0;
    bar.updateFromTransport(old);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    tapAfter(0.0);
    tapAfter(500.0);
    ASSERT_TRUE(bar.isBpmEasingForTest());
    bar.updateFromTransport(old); // the audio thread's snapshot may still say 100
    EXPECT_EQ(bar.getBpmLabel().getText(), "100.0");
    bar.completeBpmEaseForTest();
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST_F(BarFixture, TheClockReadoutReadsTheTempoMapAndTheSongLength) {
    bar.songEndBeat = [] { return 24.0; }; // six bars of 4/4
    ASSERT_TRUE(transport.setBpm(120.0));
    bar.setTimeDisplayMode(TimeDisplayMode::Time);
    bar.updateFromTransport(snapshotAtBeat(20.0)); // 10 s at 120 BPM
    EXPECT_EQ(bar.getReadoutTextForTest(), "00:10.0 / 00:12");
    ASSERT_TRUE(transport.setBpm(60.0));
    bar.updateFromTransport(snapshotAtBeat(20.0));
    EXPECT_EQ(bar.getReadoutTextForTest(), "00:20.0 / 00:24") << "a slower song takes longer to get there";
}

TEST_F(BarFixture, TheClockFollowsATempoChangeAlongTheSong) {
    // 120 BPM for the first two bars (4 s), then 60 BPM.
    synth::TempoChangeList changes;
    synth::TempoChange change;
    change.bar = 2;
    change.bpm = 60.0;
    ASSERT_TRUE(changes.put(change));
    ASSERT_TRUE(transport.setTempoChanges(changes));
    bar.setTimeDisplayMode(TimeDisplayMode::Time);
    bar.updateFromTransport(snapshotAtBeat(12.0)); // 4 s + 4 beats at 60 = 8 s
    EXPECT_TRUE(bar.getReadoutTextForTest().startsWith("00:08.0")) << bar.getReadoutTextForTest().toStdString();
}

TEST_F(BarFixture, BothShowsTheBarsAboveTheClock) {
    bar.setTimeDisplayMode(TimeDisplayMode::Both);
    bar.updateFromTransport(snapshotAtBeat(8.0));
    const auto text = bar.getReadoutTextForTest();
    EXPECT_EQ(text.upToFirstOccurrenceOf("\n", false, false), "003.1.000");
    EXPECT_TRUE(text.fromFirstOccurrenceOf("\n", false, false).startsWith("00:04.0"));
}

TEST_F(BarFixture, TheModeCyclesAndEveryStepSaysSoToTheOwner) {
    std::vector<TimeDisplayMode> seen;
    bar.onTimeDisplayModeChanged = [&](TimeDisplayMode mode) { seen.push_back(mode); };
    EXPECT_EQ(bar.getTimeDisplayMode(), TimeDisplayMode::Bars);
    bar.cycleTimeDisplayMode();
    bar.cycleTimeDisplayMode();
    bar.cycleTimeDisplayMode();
    EXPECT_EQ(seen,
              (std::vector<TimeDisplayMode>{TimeDisplayMode::Time, TimeDisplayMode::Both, TimeDisplayMode::Bars}));
}

TEST_F(BarFixture, ClickingTheReadoutCyclesTheMode) {
    bar.getReadout().onClick();
    EXPECT_EQ(bar.getTimeDisplayMode(), TimeDisplayMode::Time);
    bar.setReadoutShortcut("Ctrl+D");
    EXPECT_TRUE(bar.getReadout().getTooltip().contains("(Ctrl+D)"));
    EXPECT_TRUE(bar.getReadout().getTitle().contains("Minutes and seconds"));
}

TEST_F(BarFixture, TheReadoutKeepsItsWidthInEveryMode) {
    const int width = bar.getReadout().getWidth();
    ASSERT_GT(width, 0);
    for (int step = 0; step < 3; ++step) {
        bar.cycleTimeDisplayMode();
        EXPECT_EQ(bar.getReadout().getWidth(), width);
    }
}

TEST(TimelineTransportBarModeTest, TheModeSurvivesARestart) {
    OwnSettings settings;
    {
        TimelineTransportBar first;
        first.setSize(900, 35);
        first.setApplicationProperties(&settings.props);
        first.setTimeDisplayMode(TimeDisplayMode::Both);
    }
    TimelineTransportBar second;
    second.setSize(900, 35);
    TimeDisplayMode told = TimeDisplayMode::Bars;
    second.onTimeDisplayModeChanged = [&](TimeDisplayMode mode) { told = mode; };
    second.setApplicationProperties(&settings.props);
    EXPECT_EQ(second.getTimeDisplayMode(), TimeDisplayMode::Both);
    EXPECT_EQ(told, TimeDisplayMode::Both) << "the ruler is told at startup too";
}
