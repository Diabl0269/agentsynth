#pragma once

// TestClipboard.h -- the one way a test reads the system clipboard (header-only, included relatively like TestWait.h).
// On a Windows runner another process can hold the clipboard for a moment, so one copy-then-read comes back empty even
// though the code under test copied correctly. copyAndRead() runs the copy again, with short sleeps between tries,
// until the clipboard holds what the test expects, and returns what it last read, so the assertion stays exact.

#include <juce_core/juce_core.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace synth::test {

constexpr int kClipboardTries = 8;
constexpr int kClipboardSleepMs = 40;

/** Runs `doCopy` (which must put text on the clipboard), then reads the clipboard; retries `doCopy` while the read
 *  differs from `expected`, up to kClipboardTries times. Returns the last text read. */
inline juce::String copyAndRead(const std::function<void()>& doCopy, const juce::String& expected) {
    juce::String got;
    for (int i = 0; i < kClipboardTries; ++i) {
        doCopy();
        got = juce::SystemClipboard::getTextFromClipboard();
        if (got == expected)
            break;
        juce::Thread::sleep(kClipboardSleepMs);
    }
    return got;
}

/** True when a copy reads back on this machine; false on a headless runner with no system clipboard. */
inline bool clipboardRoundTrips() {
    return copyAndRead([] { juce::SystemClipboard::copyTextToClipboard("probe"); }, "probe") == "probe";
}

} // namespace synth::test
