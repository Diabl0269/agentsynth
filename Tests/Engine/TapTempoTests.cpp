// Concern: synth::TapTempo, the arithmetic behind tap tempo: the mean of the last gaps, the pause that ends a series,
// the guard against a held key's repeat, and the series ids the undo history folds a series by.
#include "Transport/TapTempo.h"
#include <gtest/gtest.h>

namespace {
using synth::TapTempo;

// Taps `count` times `gapMs` apart from `startMs`; the tempo the last one gave.
std::optional<double> tapRun(TapTempo& tapper, int count, double gapMs, double startMs = 1000.0) {
    std::optional<double> last;
    for (int i = 0; i < count; ++i)
        last = tapper.tap(startMs + i * gapMs);
    return last;
}
} // namespace

TEST(TapTempoTest, FourTapsHalfASecondApartReadOneTwenty) {
    TapTempo tapper;
    EXPECT_FALSE(tapper.tap(1000.0).has_value()) << "one tap is no interval";
    EXPECT_NEAR(*tapper.tap(1500.0), 120.0, 1e-9);
    EXPECT_NEAR(*tapper.tap(2000.0), 120.0, 1e-9);
    EXPECT_NEAR(*tapper.tap(2500.0), 120.0, 1e-9);
}

TEST(TapTempoTest, AverageCoversTheLastEightGapsOnly) {
    TapTempo tapper;
    // Twelve slow taps (1 s apart, 60 BPM), then taps 0.5 s apart: after eight of those only they are left.
    tapRun(tapper, 12, 1000.0);
    const auto after = tapRun(tapper, 8, 500.0, 1000.0 + 11 * 1000.0 + 500.0);
    ASSERT_TRUE(after.has_value());
    EXPECT_NEAR(*after, 120.0, 1e-9);
}

TEST(TapTempoTest, OneEarlyTapFadesFromTheMeanAsLaterTapsComeIn) {
    TapTempo tapper;
    tapper.tap(0.0);
    tapper.tap(500.0);
    tapper.tap(1000.0);
    const double withLate = *tapper.tap(1600.0); // one late tap pulls the mean down from 120
    EXPECT_LT(withLate, 120.0);
    EXPECT_GT(withLate, 110.0) << "a mean, not the last gap alone (100 BPM)";
}

TEST(TapTempoTest, ATwoSecondPauseStartsASeriesFresh) {
    TapTempo tapper;
    tapRun(tapper, 4, 500.0);
    EXPECT_TRUE(tapper.isSeriesActive(2500.0 + 1999.0));
    EXPECT_FALSE(tapper.isSeriesActive(2500.0 + 2000.0));
    const int firstSeries = tapper.seriesId();
    EXPECT_FALSE(tapper.tap(2500.0 + 2000.0).has_value()) << "the tap after a pause is a first tap";
    EXPECT_EQ(tapper.seriesId(), firstSeries + 1);
    EXPECT_NEAR(*tapper.tap(2500.0 + 2000.0 + 400.0), 150.0, 1e-9) << "the old taps no longer count";
}

TEST(TapTempoTest, TapsOfOneSeriesShareAnId) {
    TapTempo tapper;
    EXPECT_EQ(tapper.seriesId(), 0);
    tapRun(tapper, 5, 400.0);
    EXPECT_EQ(tapper.seriesId(), 1);
}

TEST(TapTempoTest, ATapCloserThanSixtyMillisecondsIsIgnored) {
    TapTempo tapper;
    tapper.tap(0.0);
    tapper.tap(500.0);
    EXPECT_FALSE(tapper.tap(520.0).has_value()) << "a held key's repeat reads as no tap";
    EXPECT_EQ(tapper.tapCount(), 2u);
    EXPECT_NEAR(*tapper.tap(1000.0), 120.0, 1e-9);
}

TEST(TapTempoTest, ATapBeforeTheLastOneStartsOver) {
    TapTempo tapper;
    tapRun(tapper, 3, 500.0, 5000.0);
    EXPECT_FALSE(tapper.tap(1000.0).has_value());
    EXPECT_EQ(tapper.tapCount(), 1u);
}
