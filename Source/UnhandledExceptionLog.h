#pragma once

#include <exception>
#include <juce_core/juce_core.h>
#include <vector>

namespace synth {

/** One line describing an exception that escaped a callback: its `what()` (or "unknown exception" for a non-std
 *  throw), the thread it was caught on and the JUCE dispatch site that caught it. */
juce::String describeUnhandledException(const std::exception* e, const juce::String& sourceFile, int line);

/** Frames recorded where `e` was thrown on this thread, innermost first; empty when none were recorded for that
 *  exception or the throw-site hook is not loaded (macOS app and test binary only). */
std::vector<void*> throwSiteFrames(const std::exception* e);

/** One line per frame (image, offset, demangled symbol) after a line naming the executable's UUID and load
 *  address, or "throw site: not recorded" for no frames. */
juce::String describeThrowSite(const std::vector<void*>& frames);

/** Where the app writes them: `<user data>/logs/unhandled-exceptions.log`. */
juce::File unhandledExceptionLogFile();

/** Writes the description and throw-site stack to the JUCE log and appends them, time-stamped, to `logFile` (an
 *  empty File skips the file). Call it from the catch block, before anything else throws on this thread. Only
 *  records: the caller decides what happens next. Never throws. */
void recordUnhandledException(const juce::File& logFile, const std::exception* e, const juce::String& sourceFile,
                              int line) noexcept;

} // namespace synth
