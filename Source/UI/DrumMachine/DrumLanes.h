#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <functional>
#include <juce_graphics/juce_graphics.h>
#include <memory>
#include <set>
#include <vector>

class DrumKitModule;

namespace juce {
class Component;
}
namespace synth {
struct DrumBeatNow; // Timeline/DrumDensity.h
}
namespace synth::drums {
struct Pad;
}

namespace synth::ui {

/** One drum-machine row: exactly one General MIDI pitch. */
struct DrumLane {
    int pitch = 0;
    juce::String name;
    juce::Colour colour;
};

/** The rows shown by default, top to bottom. */
const std::vector<DrumLane>& defaultDrumLanes();
/** The further rows "Show all drums" adds, after the default ones. */
const std::vector<DrumLane>& extraDrumLanes();
/** The table row for `pitch`, or a row named by its note number ("Note 60") when the table has none. */
DrumLane drumLaneForPitch(int pitch);
/** The colour pad `index` has until the person picks one: that of the drum its slot holds in a new kit. */
juce::Colour defaultPadColour(int index);
/** The one colour every surface draws pad `index` in: the picked one, else defaultPadColour. */
juce::Colour padColour(int index, const synth::drums::Pad& pad);
/** The rows a Drum Kit's pads give a clip that plays it: one per shown pad within the pad count, in pad order. A
 *  hidden pad has no row, held notes or not (it still plays them). */
struct KitRows {
    std::vector<DrumLane> lanes;
    std::set<int> hidden;  ///< the notes of pads that are switched off and have no shown pad on the same note
    int total = 0;         ///< the pads within the count
    int hiddenCount = 0;   ///< how many of them are switched off
    int revealedCount = 0; ///< how many of them Show all brought back (its second press hides them again)
    /** One pad within the count, for the row menu's Hide and Show. */
    struct Pad {
        int index = 0;
        int note = 0;
        juce::String name;
        bool shown = true;
        bool ownColour = false; ///< the person picked this pad's colour
        bool operator==(const Pad& o) const {
            return index == o.index && note == o.note && name == o.name && shown == o.shown && ownColour == o.ownColour;
        }
    };
    std::vector<Pad> pads; ///< every pad within the count, in pad order
    /** The owner's colour edits for these pads (empty: not offered); not part of equality. The picker's content, for
     *  the caller to show, and Back to the default colour as one undo step. */
    std::function<std::unique_ptr<juce::Component>(std::vector<int> pads)> makeColourPicker;
    std::function<void(std::vector<int> pads)> useDefaultColour;

    /** Pad `index`'s hit word (DrumPadHits.h) while the kit lives, else 0; not part of equality. */
    std::function<std::uint32_t(int index)> padHits;
    const void* hitSource = nullptr; ///< which kit `padHits` reads
    /** What the clips on this track hear from the kit's Density and Variation knobs, and on which pass (empty: as
     *  drawn); not part of equality. */
    std::function<synth::DrumBeatNow()> beatNow;
    bool operator==(const KitRows& other) const;
    bool operator!=(const KitRows& other) const { return !(*this == other); }
    /** The shown pads on `note` (what hiding its row hides), and the hidden pads (what the row menu can show). */
    std::vector<int> shownPadsOn(int note) const;
    std::vector<Pad> hiddenPads() const;
};
/** The row on `pitch`: the kit's own (its pad's name and colour) when it has one, else the General MIDI one. */
DrumLane drumLaneFor(const KitRows* kit, int pitch);

/** `kit`'s rows, each in its pad's colour (padColour). */
KitRows kitRowsFor(const DrumKitModule& kit);

/** The rows to show for `clip` (null for none). Without `kit`: the default set, plus the extra set when `showAll`,
 *  plus a row for every other pitch the clip holds a note on, so no note is ever invisible. With `kit` (the clip
 *  plays a Drum Kit): the kit's rows, plus a row for every other pitch the clip holds a note on unless a hidden pad
 *  owns it; `showAll` is ignored. */
std::vector<DrumLane> visibleDrumLanes(const synth::Clip* clip, bool showAll, const KitRows* kit = nullptr);

} // namespace synth::ui
