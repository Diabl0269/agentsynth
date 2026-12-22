#pragma once

#include <functional>
#include <juce_events/juce_events.h>
#include <memory>

// TestModeParentWatch.h: what `--automation-parent <pid>` does (docs/development/test-mode.md#flags).
namespace synth::testmode {

/** True once the launcher is gone: its pid no longer exists, or this process has a different parent than it started
 *  with (which holds when the pid is reused, or the dead launcher is not yet reaped). */
bool isLaunchParentGone(bool launcherExists, int parentAtStart, int parentNow) noexcept;

/** Polls `isGone` on its own thread; once true calls `requestQuit` once, then `forceExit` if this object is still
 *  alive after the grace period. All three run on that thread, so `requestQuit` must not block. */
class ParentWatch : private juce::Thread {
public:
    struct Actions {
        std::function<bool()> isGone;
        std::function<void()> requestQuit;
        std::function<void()> forceExit;
    };

    ParentWatch(Actions actions, int pollMs, int graceMs);
    ~ParentWatch() override;

private:
    void run() override;

    Actions actions_;
    const int pollMs_;
    const int graceMs_;
};

/** Watches the process `launcherPid`, and quits the running app once it is gone, ending the process after a few seconds
 *  if the quit has not finished. Destroying the result cancels both. */
std::unique_ptr<ParentWatch> watchParent(int launcherPid);

} // namespace synth::testmode
