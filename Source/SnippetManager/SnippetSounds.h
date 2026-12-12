#pragma once

// The sounds of a saved snippet (docs/layout/snippets-clipboard.md#sounds-in-a-snippet). A node that holds sounds
// carries a "sounds" key: the module's file state with every path replaced by a reference. A pack sound is
// {"pack": id, "path": path inside the pack}; a recording is {"recording": file name, "audio": sha256} when its copy
// travels with the snippet and {"recording": file name} when it was left out. No snippet file ever holds a path.

#include "Modules/CardViewState.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <map>
#include <vector>

class ModuleBase;

namespace synth {

/** The user's own audio files a snippet's modules hold (pack sounds are not recordings). */
struct SnippetRecordings {
    int count = 0;
    juce::int64 bytes = 0;
    bool tooLarge() const noexcept;
};

class SnippetSounds {
public:
    using NodeID = juce::AudioProcessorGraph::NodeID;

    static constexpr const char* kKey = "sounds";
    /** Folder beside the library's snippets that holds the recordings, as Audio/<sha256>/<file name>. */
    static constexpr const char* kAudioDirName = "Audio";
    static constexpr juce::int64 kMaxRecordingBytes = 200 * 1024 * 1024;
    static constexpr int kMaxRecordings = 256;

    /** What "Include recordings" would copy. `snippet` comes from extractSnippet on `graph`. */
    static SnippetRecordings findRecordings(const juce::var& snippet, juce::AudioProcessorGraph& graph);

    /** Adds "sounds" to every node of `snippet` that holds one, copying the recordings into `libraryDir` when
     *  `includeRecordings`. A snippet with no sounds is left untouched. False, with `error` in plain words, when a
     *  recording could not be copied or the recordings are over the limit. */
    static bool attach(juce::var& snippet, juce::AudioProcessorGraph& graph, const juce::File& libraryDir,
                       bool includeRecordings, juce::String& error);

    /** Loads each node's sounds into its copy in `graph` (`copies`: insertSnippet's outCopies). A node whose "sounds"
     *  is not well formed gets none. Returns the names of the sounds that did not come along. */
    static juce::StringArray restore(const juce::var& snippet, juce::AudioProcessorGraph& graph,
                                     const std::map<int, NodeID>& copies, const juce::File& libraryDir);

    /** The sounds `module` was saved without whose place is still empty, which is what its card names. */
    static std::vector<SavedSound> stillMissing(const ModuleBase& module);

    /** True when every node's "sounds" (if any) is well formed. */
    static bool isValid(const juce::var& snippet);

    /** "<sha256>/<file name>" of every recording copy the snippet refers to, without repeats. */
    static juce::StringArray audioEntries(const juce::var& snippet);
};

/** A snippet file with its recordings: a zip holding snippet.json and audio/<sha256>/<file name>. */
namespace snippet_bundle {

/** True when `file` starts as a zip does. */
bool isBundle(const juce::File& file);

/** Writes `snippet` and the recordings it refers to (found in `libraryDir`) to `destination`. */
bool write(const juce::var& snippet, const juce::File& libraryDir, const juce::File& destination, juce::String& error);

/** Checks every entry of `bundle`, unpacks the recordings into `stagingDir` (laid out as audio/<sha256>/<name>) and
 *  returns the snippet. A void var, with `error` in plain words, when anything about it is wrong. */
juce::var read(const juce::File& bundle, const juce::File& stagingDir, juce::String& error);

/** Moves the recordings `read` unpacked into `libraryDir`'s audio folder. */
bool adopt(const juce::File& stagingDir, const juce::File& libraryDir);

} // namespace snippet_bundle

} // namespace synth
