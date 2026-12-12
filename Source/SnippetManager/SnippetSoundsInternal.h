#pragma once

// Shared by the capture, restore and bundle units of SnippetSounds.

#include <juce_core/juce_core.h>

namespace synth::snippet_sounds_detail {

/** 64 lowercase hex characters. */
bool isHash(const juce::String& text);

/** A recording's file name as stored: bare, safe, and of an audio type the app reads. */
bool isRecordingName(const juce::String& name);

/** A path inside a folder: relative, '/'-separated, no "..", no drive or backslash. */
bool isInnerPath(const juce::String& path);

/** The file a recording copy lives in: libraryDir/Audio/<hash>/<name>. */
juce::File audioFile(const juce::File& libraryDir, const juce::String& hash, const juce::String& name);

} // namespace synth::snippet_sounds_detail
