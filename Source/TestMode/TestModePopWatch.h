#pragma once

#include "TestMode/TestModeCommands.h"
#include "TestMode/TestModePresentedFrame.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

// TestModePopWatch.h: the no-pop check (docs/development/test-mode.md#no-pop-check). `popWatchStart` records what the
// window shows before an action and every frame the peer presents after it; `popWatchCheck` says whether the change
// arrived in one frame instead of animating.
namespace synth::testmode {

struct PopVerdict {
    bool changed = false;        // the window differs from before, outside the ignored areas
    bool pop = false;            // the change landed in one frame
    juce::Rectangle<int> region; // the box around the changed pixels
    int regionPixels = 0;
    int firstFrame = -1;        // index of the first captured frame that shows the change, -1 when none did
    int intermediateFrames = 0; // captured frames that show part of the change
};

/** Compares `before` and `final` outside `ignore`; when they differ, finds the first of `frames` (in time order) that
 *  differs from `before` inside the change and calls it a pop when it already equals `final` there, or when no frame
 *  shows the change at all. Images of other sizes are skipped. */
PopVerdict classifyPop(const juce::Image& before, const std::vector<juce::Image>& frames, const juce::Image& final,
                       const juce::RectangleList<int>& ignore, int tolerance = kStaleTolerance);

/** How wide a keyboard focus ring and the band that keeps it clear of a fill are, inside the control's edge. */
inline constexpr int kFocusRingBandPx = 4;

/** Adds to `ignore` the edge band of a focus ring that left `before` or arrived at `after` (window coordinates, empty:
 *  none). A ring is never eased, and the band it steps a fill in by is too wide for classifyPop's thin-line rule. Only
 *  the band is left out, so a jump inside the control still counts. Nothing when the ring did not move. */
void ignoreMovedFocusRing(juce::RectangleList<int>& ignore, juce::Rectangle<int> before, juce::Rectangle<int> after);

/** Decides which presented frames a watch keeps. The window opens at the first frame that differs from the picture
 *  before the action, not when the watch was armed, so an action the machine answers late still has its whole motion
 *  kept; a change that lands in one frame is still one frame, so a real pop fails on a slow machine and a fast one. */
class CaptureWindow {
public:
    CaptureWindow(double captureMs, int maxFrames)
        : lengthMs(captureMs)
        , limit(maxFrames) {}

    /** Call for each frame that differs from the one before it, with the time it was presented. True when it is kept.
     */
    bool admit(double nowMs) {
        if (kept >= limit)
            return false;
        if (!opened) {
            opened = true;
            openedMs = nowMs;
        }
        if (nowMs - openedMs > lengthMs)
            return false;
        ++kept;
        return true;
    }

private:
    double lengthMs;
    int limit;
    bool opened = false;
    double openedMs = 0.0;
    int kept = 0;
};

/** Adds popWatchStart and popWatchCheck. */
void registerPopWatchCommands(CommandTable& table);

} // namespace synth::testmode
