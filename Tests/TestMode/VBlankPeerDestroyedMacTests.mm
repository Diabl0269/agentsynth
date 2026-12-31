// A VBlank callback that destroys its own window must not leave the macOS peer dispatching the next queued event, or
// repainting, on freed memory. Pins cmake/patches/juce-testmode-window-order.patch's VBlank hunks: without them
// dispatchVBlanksForTests does not exist, and with only the seam the second case reads the freed peer (it crashes under
// DYLD_INSERT_LIBRARIES=/usr/lib/libgmalloc.dylib; a plain run can get away with the read).

#include "TestModeRig.h"

#if JUCE_MAC

using testmode_rig::Rig;

namespace {

struct CountingVBlankListener : juce::ComponentPeer::VBlankListener {
    juce::Component* toRemove = nullptr;
    int calls = 0;
    void onVBlank(double) override {
        ++calls;
        if (toRemove != nullptr)
            toRemove->removeFromDesktop(); // destroys the peer that is dispatching
    }
};

} // namespace

TEST(VBlankPeerDestroyedMac, EveryQueuedEventReachesALivingWindow) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    CountingVBlankListener listener;
    auto* peer = rig.getPeer();
    peer->addVBlankListener(&listener);
    peer->dispatchVBlanksForTests(2);
    EXPECT_EQ(listener.calls, 2);
    peer->removeVBlankListener(&listener);
}

TEST(VBlankPeerDestroyedMac, ACallbackThatDestroysTheWindowEndsTheDispatch) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    CountingVBlankListener listener;
    listener.toRemove = &rig;
    rig.getPeer()->addVBlankListener(&listener);
    rig.getPeer()->dispatchVBlanksForTests(2);
    EXPECT_EQ(listener.calls, 1);
    EXPECT_EQ(rig.getPeer(), nullptr);
}

#endif
