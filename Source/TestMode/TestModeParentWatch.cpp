// Concern: ending an automation launch whose launcher is gone, so a killed test runner leaves no app behind.

#include "TestMode/TestModeParentWatch.h"
#include "Plugin/Hosting/PluginCrashRecovery.h"
#include <cstdlib>
#if !JUCE_WINDOWS
#include <unistd.h>
#endif

namespace synth::testmode {

namespace {
constexpr int kParentPollMs = 1000;
constexpr int kParentQuitGraceMs = 5000;

// Windows never gives an orphan a new parent, so there the launcher's pid is the only sign.
int currentParentPid() {
#if JUCE_WINDOWS
    return 0;
#else
    return static_cast<int>(::getppid());
#endif
}
} // namespace

bool isLaunchParentGone(bool launcherExists, int parentAtStart, int parentNow) noexcept {
    return !launcherExists || parentNow != parentAtStart;
}

ParentWatch::ParentWatch(Actions actions, int pollMs, int graceMs)
    : juce::Thread("Test mode parent watch")
    , actions_(std::move(actions))
    , pollMs_(pollMs)
    , graceMs_(graceMs) {
    startThread();
}

// stopThread() wakes a waiting run(), so neither the poll interval nor the grace period is sat out.
ParentWatch::~ParentWatch() { stopThread(2000); }

// A thread of its own rather than a Timer: the forced exit has to happen when the message thread is stuck.
void ParentWatch::run() {
    while (!threadShouldExit()) {
        if (actions_.isGone()) {
            actions_.requestQuit();
            wait(graceMs_);
            if (!threadShouldExit())
                actions_.forceExit();
            return;
        }
        wait(pollMs_);
    }
}

std::unique_ptr<ParentWatch> watchParent(int launcherPid) {
    ParentWatch::Actions actions;
    actions.isGone = [launcherPid, parentAtStart = currentParentPid()] {
        return isLaunchParentGone(RunSentinel::processIsAlive(launcherPid), parentAtStart, currentParentPid());
    };
    // quit() and not systemRequestedQuit(): nobody is there to answer a question about unsaved changes. Nothing is
    // printed, since the pipe's reader went with the launcher.
    actions.requestQuit = [] {
        juce::MessageManager::callAsync([] {
            if (auto* app = juce::JUCEApplicationBase::getInstance())
                app->quit();
        });
    };
    // _Exit and not exit(): static destructors must not run under threads that are still working.
    actions.forceExit = [] { std::_Exit(0); };
    return std::make_unique<ParentWatch>(std::move(actions), kParentPollMs, kParentQuitGraceMs);
}

} // namespace synth::testmode
