#pragma once

#include <cstddef>
#include <functional>
#include <juce_core/juce_core.h>
#include <string>

namespace synth::songsteps {

/** Cuts a byte stream into lines however the network chunked it: a line split across reads is held until its newline
 *  arrives. Bytes, not text, so a multi-byte character cut by a chunk boundary stays whole. */
class LineSplitter {
public:
    using LineHandler = std::function<void(const juce::String& line)>;
    void push(const char* data, std::size_t size, const LineHandler& onLine);
    /** The last line when the stream ended without a final newline. */
    void finish(const LineHandler& onLine);

private:
    std::string pending;
};

} // namespace synth::songsteps
