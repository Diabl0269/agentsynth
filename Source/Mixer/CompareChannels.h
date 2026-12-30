#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <vector>

// CompareChannels.h (docs/architecture/channel-listening.md#what-an-eq-can-be-compared-with): which mixer channels an
// edited module can be compared with, as the rows of a list, and which of them play when it does. Pure queries over
// the live graph and the project; ask again after any change.

namespace synth {

class MacroSet;
class TimelineDoc;
struct TransportDoc;

/** One row: a channel, or a folder or bus standing for the channels in it. */
struct CompareRow {
    enum class Kind { Folder, Bus, Track };
    Kind kind = Kind::Track;
    juce::String id; // the strip's uuid, or "folder:<track id>"; stays the same across an undo
    juce::String name;
    juce::Colour colour;
    /** The channels the row stands for, as strip uuids in mixer order. A bus is never one of them: its sum holds the
     *  sound of every track in it. */
    std::vector<juce::String> strips;

    bool operator==(const CompareRow&) const = default;
};

struct CompareChannels {
    std::vector<CompareRow> groups; // folders in track order, then buses
    std::vector<CompareRow> tracks; // mixer order
    /** The channels that sound while the edited one does, as strip uuids in mixer order. */
    std::vector<juce::String> playingTogether;
    /** The channels, buses and master the module's own sound flows on into after its channel, as strip uuids: they hold
     *  that sound, so none can be compared with. */
    std::vector<juce::String> playsInto;
    /** The edited channel's name; empty when the module plays into none or several. */
    juce::String editedName;
    /** The module plays into no single channel and is not on the master either. */
    bool noSingleChannel = false;

    bool operator==(const CompareChannels&) const = default;
};

/** Beats [start, end). */
struct BeatSpan {
    double start = 0.0;
    double end = 0.0;
};

/** The locators when the user has set them: the loop is on, or its span is not the one a new project starts with. */
std::optional<BeatSpan> setLocators(const TransportDoc& transport);

/** What the module at `edited` can be compared with. Its own channel, and every channel its sound flows on into, are
 *  left out. The channels that feed it (it sits on a bus or the master) are listed but never "playing together": it
 *  already holds their sound.
 *
 *  Playing together: with `locators`, every channel with a clip in that span; without, every channel with a clip that
 *  overlaps a clip of the edited channel's own tracks, or any clip at all when those have none. Muted clips, tracks,
 *  folders and strips do not count. A channel driven by a sequencer plays all the time. */
CompareChannels findCompareChannels(juce::AudioProcessorGraph& graph, const TimelineDoc& doc, const MacroSet& macros,
                                    juce::AudioProcessorGraph::NodeID edited, const std::optional<BeatSpan>& locators);

} // namespace synth
