#pragma once

#include <functional>
#include <juce_core/juce_core.h>

namespace synth {

/** Replaces `file` with `text`, or returns false and leaves it untouched. `beforeReplace` runs once the new content
 *  is complete on disk, just before it takes the file's place. */
inline bool writeTextSafely(const juce::File& file, const juce::String& text,
                            const std::function<void()>& beforeReplace = {}) {
    // juce::File::replaceWithText ignores a failed write and still moves the cut-off temporary file over the target.
    juce::TemporaryFile temp(file, juce::TemporaryFile::useHiddenFile);
    juce::int64 expectedSize = 0;
    {
        juce::FileOutputStream out(temp.getFile());
        if (!out.openedOk() || !out.writeText(text, false, false, "\r\n"))
            return false;
        out.flush();
        if (out.getStatus().failed())
            return false;
        expectedSize = out.getPosition();
    }
    // A full disk can accept part of a write without reporting an error, so the size on disk has the last word.
    if (temp.getFile().getSize() != expectedSize)
        return false;
    if (beforeReplace)
        beforeReplace();
    return temp.overwriteTargetFileWithTemporary();
}

} // namespace synth
