// EqDirectory.h -- every channel and every EQ of the project as the rows of the EQ list, in the order the list draws
// them (docs/layout/visualizers.md#the-track-list). Plain data: it holds no node, so it can outlive any of them.
#pragma once

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace synth {
class MacroSet;
class TimelineDoc;
} // namespace synth

namespace synth::ui {

struct EqDirectoryRow {
    enum class Kind { Folder, Track, EqChild, Bus, Master, UnlistedTitle, Unlisted };
    Kind kind = Kind::Track;
    /** Stays the same across an edit and its undo: the channel's strip uuid, "folder:<track id>" or the EQ's uuid. */
    juce::String key;
    juce::String name;    // what the row shows; "EQ 2" on a child
    juce::String channel; // the channel a child belongs to, the row's own name otherwise
    juce::Colour colour;
    int depth = 0;
    juce::String strip;            // the channel's strip uuid; empty on a folder and an unlisted EQ
    std::vector<juce::String> eqs; // node uuids in chain order; one on a child
    int trackCount = 0;            // folders: the channels directly in it
    bool takesEq = false;          // a channel with no EQ that one can be added to at the end

    /** The EQ a press on the row edits; empty when it edits none or has a choice of several. */
    juce::String eq() const { return eqs.size() == 1 ? eqs.front() : juce::String(); }
    /** The id EQCompareModel knows the row by; empty when the row stands for no channel. */
    juce::String compareId() const {
        return kind == Kind::EqChild || kind == Kind::UnlistedTitle || kind == Kind::Unlisted ? juce::String() : key;
    }
    /** "Kick"; on a child the channel and the EQ with a middle dot between them. */
    juce::String fullName() const;

    bool operator==(const EqDirectoryRow&) const = default;
};

struct EqDirectory {
    std::vector<EqDirectoryRow> rows;

    /** The row that edits `eq`; null when no row does. */
    const EqDirectoryRow* rowOfEq(const juce::String& eq) const;
    /** Every EQ, top to bottom. */
    std::vector<juce::String> eqs() const;
    /** The EQ `delta` places down from `eq`; empty past either end. An EQ not listed gives the first (or, stepping up,
     *  the last). */
    juce::String step(const juce::String& eq, int delta) const;
    /** The EQ to go to when `gone` is no more: the next one down that `exists`, else the nearest one above; empty when
     *  none is left. An EQ this list never held gives the first that exists. */
    juce::String neighbourOf(const juce::String& gone, const std::function<bool(const juce::String&)>& exists) const;
    /** The rows whose channel or folder name holds `text`, ignoring case, without their indents. A folder does not
     *  bring its tracks, nor a track its folder; a channel brings all its EQs. Everything when `text` is blank. */
    std::vector<EqDirectoryRow> matching(const juce::String& text) const;
};

/** Channels in track order inside their folders, then those no track plays into, the buses and Master; then the EQs no
 *  mixer channel holds, under a title of their own. */
EqDirectory buildEqDirectory(juce::AudioProcessorGraph& graph, const synth::TimelineDoc& doc,
                             const synth::MacroSet& macros);

} // namespace synth::ui
