// The ring a render thread fills for a listener (docs/architecture/channel-listening.md): idle until someone listens,
// never allocating on the render side, whole windows only, one ring per sample rate.

#include "../../Modules/Filter/AllocationCounter.h"
#include "ListenSignals.h"

#include <atomic>
#include <chrono>
#include <gtest/gtest.h>
#include <thread>

namespace {
using synth::ListenHandle;
using synth::ListenTap;
using synth::test::TapFeed;

struct TapReader {
    std::vector<float> left, right;
    double rate = 0.0;
    ListenTap::Cursor cursor;
    ListenTap::Read from(ListenTap& tap) { return tap.read(cursor, left, right, rate); }
};
} // namespace

TEST(ListenTap, ABinIsNarrowerThanTenHertzAtEveryRate) {
    EXPECT_EQ(ListenTap::windowSizeFor(44100.0), 8192);
    EXPECT_EQ(ListenTap::windowSizeFor(48000.0), 8192);
    EXPECT_EQ(ListenTap::windowSizeFor(96000.0), 16384);
    for (const double rate : {8000.0, 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0, 384000.0})
        EXPECT_LT(rate / ListenTap::windowSizeFor(rate), 10.0) << rate;
}

TEST(ListenTap, KeepsNothingWhileNobodyListens) {
    TapFeed feed;
    TapReader reader;
    feed.tone(100.0, 0.5f, 40000);
    EXPECT_EQ(reader.from(*feed.tap), ListenTap::Read::Waiting);
    const ListenHandle handle(feed.tap); // nothing of the earlier 40,000 samples counts
    feed.tone(100.0, 0.5f, 512);
    EXPECT_EQ(reader.from(*feed.tap), ListenTap::Read::Waiting);
}

TEST(ListenTap, GivesTheNewestWholeWindowOnce) {
    TapFeed feed;
    TapReader reader;
    const ListenHandle handle(feed.tap);
    feed.tone(100.0, 0.5f, 512); // tells the tap its rate
    reader.from(*feed.tap);
    feed.tone(100.0, 0.5f, 8191);
    EXPECT_EQ(reader.from(*feed.tap), ListenTap::Read::Waiting);
    feed.tone(100.0, 0.5f, 30000);
    ASSERT_EQ(reader.from(*feed.tap), ListenTap::Read::Fresh);
    EXPECT_EQ(reader.left.size(), 8192u);
    EXPECT_EQ(reader.rate, 48000.0);
    const double step = synth::test::kTwoPi * 100.0 / 48000.0;
    for (int i = 1; i <= 8192; ++i)
        ASSERT_NEAR(reader.left[(size_t)(8192 - i)], 0.5 * std::sin(feed.phase - i * step), 1.0e-4) << i;
    EXPECT_EQ(reader.from(*feed.tap), ListenTap::Read::Unchanged);
}

TEST(ListenTap, ListeningAgainStartsFromAnEmptyWindow) {
    TapFeed feed;
    TapReader reader;
    {
        const ListenHandle first(feed.tap);
        feed.tone(100.0, 0.5f, 512);
        reader.from(*feed.tap);
        feed.tone(100.0, 0.5f, 20000);
        ASSERT_EQ(reader.from(*feed.tap), ListenTap::Read::Fresh);
    }
    EXPECT_EQ(feed.tap->listenerCount(), 0);
    const ListenHandle again(feed.tap);
    EXPECT_EQ(reader.from(*feed.tap), ListenTap::Read::Waiting);
}

TEST(ListenTap, ANewSampleRateStartsANewWindowOfItsOwnLength) {
    TapFeed feed;
    TapReader reader;
    const ListenHandle handle(feed.tap);
    for (const double rate : {48000.0, 96000.0, 48000.0}) {
        feed.rate = rate;
        feed.tone(100.0, 0.5f, 512);
        EXPECT_EQ(reader.from(*feed.tap), ListenTap::Read::Waiting) << rate;
        feed.tone(100.0, 0.5f, ListenTap::windowSizeFor(rate));
        ASSERT_EQ(reader.from(*feed.tap), ListenTap::Read::Fresh) << rate;
        EXPECT_EQ((int)reader.left.size(), ListenTap::windowSizeFor(rate));
        EXPECT_EQ(reader.rate, rate);
    }
}

TEST(ListenTap, TheRenderSideNeverAllocates) {
    TapFeed feed;
    TapReader reader;
    const std::vector<float> block(4096, 0.25f);
    const auto push = [&](double rate) {
        const synth::test::AllocationScope scope;
        feed.tap->push(block.data(), block.data(), (int)block.size(), rate);
        return scope.count();
    };
    EXPECT_EQ(push(48000.0), 0); // nobody listens
    const ListenHandle handle(feed.tap);
    EXPECT_EQ(push(48000.0), 0); // no ring yet
    reader.from(*feed.tap);
    EXPECT_EQ(push(48000.0), 0); // into the ring
    EXPECT_EQ(push(96000.0), 0); // a rate the ring was not made for
}

TEST(ListenTap, ReadingWhileARenderWritesGivesWholeWindows) {
    TapFeed feed;
    std::atomic<bool> stop{false};
    std::thread render([&] {
        std::vector<float> block(480);
        std::uint64_t at = 0;
        while (!stop.load()) {
            for (auto& s : block)
                s = (float)(at++ % 65536);
            feed.tap->push(block.data(), block.data(), (int)block.size(), 48000.0);
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    });
    int fresh = 0;
    TapReader reader;
    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (fresh < 20 && std::chrono::steady_clock::now() < giveUp) {
        const ListenHandle comeAndGo(feed.tap);
        const ListenHandle second(feed.tap);
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
        while (std::chrono::steady_clock::now() < until && fresh < 20) {
            if (reader.from(*feed.tap) != ListenTap::Read::Fresh) {
                std::this_thread::yield();
                continue;
            }
            ++fresh;
            int breaks = 0;
            for (size_t i = 1; i < reader.left.size(); ++i)
                breaks += reader.left[i] != (reader.left[i - 1] >= 65535.0f ? 0.0f : reader.left[i - 1] + 1.0f);
            EXPECT_EQ(breaks, 0);
        }
    }
    stop.store(true);
    render.join();
    EXPECT_EQ(fresh, 20);
}
