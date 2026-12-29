// The listener a view holds and the hub behind it (docs/architecture/channel-listening.md): nothing runs while nobody
// listens, two owners share a tap, any number of channels, and everything may be deleted at any moment.

#include "AudioEngine/Listening/ChannelListener.h"
#include "AudioEngine/Listening/ListenHub.h"
#include "ListenSignals.h"

#include <atomic>
#include <chrono>
#include <gtest/gtest.h>
#include <optional>
#include <thread>

namespace {
using synth::ChannelListener;
using synth::ListenChannel;
using synth::ListenHub;
using synth::test::TapFeed;

struct ManualRig {
    std::shared_ptr<ListenHub> hub = std::make_shared<ListenHub>(ListenHub::Drive::Manual);
    TapFeed edited, vocal, kick;

    void play(int passes, float editedLevel = 0.3f) {
        for (int i = 0; i < passes; ++i) {
            edited.tone(1000.0, editedLevel, 1600);
            vocal.tone(1010.0, 0.3f, 1600);
            kick.tone(60.0, 0.3f, 1600);
            hub->tick(0.033);
        }
    }
};
} // namespace

TEST(ChannelListener, NothingIsAnalysedWhileNobodyListens) {
    ManualRig rig;
    ChannelListener open(rig.hub); // an open window that compares nothing
    rig.play(30);
    EXPECT_EQ(rig.hub->analysisCount(), 0u);
    EXPECT_EQ(open.latest(), nullptr);
    open.setChannels({"edited", rig.edited.tap}, {{"vocal", rig.vocal.tap}});
    rig.play(30);
    const auto heard = rig.hub->analysisCount();
    EXPECT_GT(heard, 0u);
    open.stop();
    EXPECT_EQ(rig.edited.tap->listenerCount(), 0);
    rig.play(30);
    EXPECT_EQ(rig.hub->analysisCount(), heard);
    EXPECT_EQ(open.latest(), nullptr);
}

TEST(ChannelListener, FindsTheChannelThatClashesAndNotTheOther) {
    ManualRig rig;
    ChannelListener listener(rig.hub);
    listener.setChannels({"edited", rig.edited.tap}, {{"vocal", rig.vocal.tap}, {"kick", rig.kick.tap}});
    rig.play(60);
    const auto frame = listener.latest();
    ASSERT_NE(frame, nullptr);
    EXPECT_TRUE(frame->edited.sounding);
    ASSERT_EQ(frame->compared.size(), 2u);
    EXPECT_EQ(frame->compared[0].id, "vocal");
    ASSERT_EQ(frame->compared[0].clashes.size(), 1u);
    EXPECT_NEAR(frame->compared[0].clashes[0].frequencyHz, 1005.0f, 100.0f);
    EXPECT_TRUE(frame->compared[1].clashes.empty());

    const auto& strength = frame->compared[0].clashStrength;
    EXPECT_EQ(*std::max_element(strength.begin(), strength.end()), frame->compared[0].clashes[0].strength);
    for (size_t band = 0; band < strength.size(); ++band) {
        const bool atTheTones = std::abs(std::log2(synth::ListenBand::centreHz((int)band) / 1005.0f)) < 0.34f;
        if (!atTheTones)
            EXPECT_LT(strength[band], 0.01f) << "band " << band;
        EXPECT_LT(frame->compared[1].clashStrength[band], 0.01f) << "band " << band;
        EXPECT_EQ(frame->edited.clashStrength[band], 0.0f);
    }
    const auto serial = frame->serial;
    rig.play(1);
    EXPECT_GT(listener.latest()->serial, serial);
}

TEST(ChannelListener, TwoOwnersShareATapAndEachLetsGoOfItsOwn) {
    ManualRig rig;
    std::optional<ChannelListener> first, second;
    first.emplace(rig.hub);
    second.emplace(rig.hub);
    first->setChannels({"edited", rig.edited.tap}, {{"vocal", rig.vocal.tap}});
    second->setChannels({"kick", rig.kick.tap}, {{"vocal", rig.vocal.tap}});
    EXPECT_EQ(rig.vocal.tap->listenerCount(), 2);
    rig.play(20);
    const auto before = rig.hub->analysisCount();
    rig.play(1);
    EXPECT_EQ(rig.hub->analysisCount() - before, 3u) << "the shared channel is transformed once";
    first.reset();
    EXPECT_EQ(rig.vocal.tap->listenerCount(), 1);
    EXPECT_EQ(rig.edited.tap->listenerCount(), 0);
    rig.play(1);
    ASSERT_NE(second->latest(), nullptr);
    EXPECT_TRUE(second->latest()->compared[0].sounding);
    second.reset();
    EXPECT_EQ(rig.vocal.tap->listenerCount(), 0);
}

TEST(ChannelListener, ChangingTheSetKeepsWhatStaysInIt) {
    ManualRig rig;
    ChannelListener listener(rig.hub);
    listener.setChannels({"edited", rig.edited.tap}, {{"vocal", rig.vocal.tap}});
    rig.play(60);
    const auto before = listener.latest();
    listener.setChannels({"edited", rig.edited.tap}, {{"kick", rig.kick.tap}, {"vocal", rig.vocal.tap}});
    EXPECT_EQ(listener.latest(), nullptr) << "the old frame is about the old set";
    rig.play(1);
    const auto after = listener.latest();
    ASSERT_EQ(after->compared.size(), 2u);
    EXPECT_FALSE(after->compared[0].sounding) << "the new one has no full window yet";
    ASSERT_EQ(after->compared[1].clashes.size(), 1u);
    EXPECT_NEAR(after->compared[1].clashes[0].strength, before->compared[0].clashes[0].strength, 0.05f);
}

TEST(ChannelListener, LeavesOutAMissingChannelAndTheEditedOneItself) {
    ManualRig rig;
    ChannelListener listener(rig.hub);
    listener.setChannels({"edited", rig.edited.tap},
                         {{"gone", nullptr}, {"itself", rig.edited.tap}, {"vocal", rig.vocal.tap}});
    EXPECT_EQ(rig.edited.tap->listenerCount(), 1);
    rig.play(1);
    ASSERT_EQ(listener.latest()->compared.size(), 1u);
    EXPECT_EQ(listener.latest()->compared[0].id, "vocal");
}

TEST(ChannelListener, HasNoLimitOnChannels) {
    ManualRig rig;
    std::vector<TapFeed> feeds(24);
    std::vector<ListenChannel> channels;
    for (size_t i = 0; i < feeds.size(); ++i)
        channels.push_back({juce::String((int)i), feeds[i].tap});
    ChannelListener listener(rig.hub);
    listener.setChannels({"edited", rig.edited.tap}, channels);
    for (int pass = 0; pass < 24; ++pass) {
        rig.edited.tone(1000.0, 0.3f, 1600);
        for (auto& feed : feeds)
            feed.tone(1000.0, 0.3f, 1600);
        rig.hub->tick(0.033);
    }
    const auto frame = listener.latest();
    ASSERT_EQ(frame->compared.size(), 24u);
    for (const auto& channel : frame->compared)
        EXPECT_EQ(channel.clashes.size(), 1u) << channel.id;
}

TEST(ChannelListener, AClosedChannelFallsSilentAndSaysSo) {
    ManualRig rig;
    ChannelListener listener(rig.hub);
    listener.setChannels({"edited", rig.edited.tap}, {{"vocal", rig.vocal.tap}});
    rig.play(40);
    rig.vocal.tap->close();
    for (int i = 0; i < 90; ++i) {
        rig.edited.tone(1000.0, 0.3f, 1600);
        rig.hub->tick(0.033);
    }
    const auto& vocal = listener.latest()->compared[0];
    EXPECT_TRUE(vocal.closed);
    EXPECT_FALSE(vocal.sounding);
    EXPECT_TRUE(vocal.clashes.empty());
}

TEST(ChannelListener, TheThreadComesWithTheFirstChannelAndGoesWithTheLastOwner) {
    std::weak_ptr<ListenHub> gone;
    {
        const auto hub = ListenHub::shared();
        gone = hub;
        ChannelListener listener;
        EXPECT_FALSE(hub->isThreadUp());
        TapFeed feed;
        listener.setChannels({"edited", feed.tap}, {});
        EXPECT_TRUE(hub->isThreadUp());
    }
    EXPECT_TRUE(gone.expired());
}

TEST(ChannelListener, OwnersMayComeGoAndChangeWhileTheWorkerRuns) {
    TapFeed feeds[3];
    std::atomic<bool> stop{false};
    std::thread render([&] {
        while (!stop.load()) {
            for (auto& feed : feeds)
                feed.tone(500.0, 0.3f, 512);
            std::this_thread::sleep_for(std::chrono::microseconds(500));
        }
    });
    ChannelListener steady;
    steady.setChannels({"0", feeds[0].tap}, {{"1", feeds[1].tap}});
    for (int i = 0; i < 40; ++i) {
        ChannelListener brief;
        brief.setChannels({"1", feeds[1].tap}, {{"0", feeds[0].tap}, {"2", feeds[2].tap}});
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
        brief.setChannels({"2", feeds[2].tap}, {{"0", feeds[0].tap}});
    }
    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    const auto clashed = [&] {
        const auto frame = steady.latest();
        return frame != nullptr && !frame->compared[0].clashes.empty();
    };
    while (!clashed() && std::chrono::steady_clock::now() < giveUp)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    EXPECT_TRUE(clashed());
    stop.store(true);
    render.join();
    EXPECT_EQ(feeds[2].tap->listenerCount(), 0);
}
