// DrumLanes: the drum machine's row table. Names and pitches follow DrumKitModule::drumForNote, which is what the
// drum kit module plays for each note; colours group the rows by instrument family.

#include "DrumLanes.h"

#include "Modules/DrumKit/DrumKitModule.h"
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <iterator>
#include <set>

namespace synth::ui {

namespace {

const juce::Colour kKick{0xffe08a3c};
const juce::Colour kSnare{0xffd9c44a};
const juce::Colour kClap{0xffe86a8a};
const juce::Colour kHat{0xff58c4a8};
const juce::Colour kTom{0xff7f8cf0};
const juce::Colour kCymbal{0xffc27adf};
const juce::Colour kCowbell{0xff9ac35a};
const juce::Colour kUnknown{0xff8a93a0};

std::vector<DrumLane> makeDefaults() {
    return {{36, "Kick", kKick},    {38, "Snare", kSnare}, {39, "Clap", kClap},     {42, "Closed hat", kHat},
            {46, "Open hat", kHat}, {45, "Tom", kTom},     {49, "Cymbal", kCymbal}, {56, "Cowbell", kCowbell}};
}

std::vector<DrumLane> makeExtras() {
    return {{37, "Rim", kSnare},          {44, "Pedal hat", kHat},   {41, "Low floor tom", kTom},
            {43, "High floor tom", kTom}, {47, "Low-mid tom", kTom}, {48, "Hi-mid tom", kTom},
            {50, "High tom", kTom},       {51, "Ride", kCymbal},     {35, "Kick 2", kKick},
            {40, "Snare 2", kSnare},      {57, "Crash 2", kCymbal},  {59, "Ride 2", kCymbal}};
}

} // namespace

const std::vector<DrumLane>& defaultDrumLanes() {
    static const std::vector<DrumLane> lanes = makeDefaults();
    return lanes;
}

const std::vector<DrumLane>& extraDrumLanes() {
    static const std::vector<DrumLane> lanes = makeExtras();
    return lanes;
}

DrumLane drumLaneForPitch(int pitch) {
    for (const auto* table : {&defaultDrumLanes(), &extraDrumLanes()})
        for (const auto& lane : *table)
            if (lane.pitch == pitch)
                return lane;
    return {pitch, "Note " + juce::String(pitch), kUnknown};
}

juce::Colour defaultPadColour(int index) {
    // Every slot has a drum of its own: the one a new kit gives it, or the one the count gives a free pad.
    const auto fresh = synth::drums::defaultPad(index);
    return drumLaneForPitch(fresh.sound >= 0 ? fresh.sound : synth::drums::revealSoundFor(index)).colour;
}

juce::Colour padColour(int index, const synth::drums::Pad& pad) {
    return pad.colour != 0 ? juce::Colour(pad.colour) : defaultPadColour(index);
}

DrumLane drumLaneFor(const KitRows* kit, int pitch) {
    if (kit != nullptr)
        for (const auto& lane : kit->lanes)
            if (lane.pitch == pitch)
                return lane;
    return drumLaneForPitch(pitch);
}

bool KitRows::operator==(const KitRows& other) const {
    if (total != other.total || hiddenCount != other.hiddenCount || revealedCount != other.revealedCount ||
        hidden != other.hidden || pads != other.pads || lanes.size() != other.lanes.size())
        return false;
    for (size_t i = 0; i < lanes.size(); ++i)
        if (lanes[i].pitch != other.lanes[i].pitch || lanes[i].name != other.lanes[i].name ||
            lanes[i].colour != other.lanes[i].colour)
            return false;
    return true;
}

KitRows kitRowsFor(const DrumKitModule& kit) {
    KitRows rows;
    rows.total = kit.padCount();
    rows.hitSource = &kit;
    rows.padHits = [weak = juce::WeakReference<DrumKitModule>(const_cast<DrumKitModule*>(&kit))](int index) {
        return weak != nullptr ? weak->padHitWord(index) : 0u;
    };
    std::set<int> shownNotes;
    std::set<int> laneNotes;
    for (int i = 0; i < synth::drums::kMaxPads; ++i) {
        const auto& pad = kit.pad(i);
        if (pad.shown)
            shownNotes.insert(pad.note);
        else
            rows.hidden.insert(pad.note);
        if (i >= rows.total)
            continue;
        rows.hiddenCount += pad.shown ? 0 : 1;
        rows.revealedCount += pad.revealed ? 1 : 0;
        rows.pads.push_back({i, pad.note, pad.name, pad.shown, pad.colour != 0});
        if (pad.shown && laneNotes.insert(pad.note).second) {
            rows.lanes.push_back({pad.note, pad.name, padColour(i, pad)});
        }
    }
    for (int note : shownNotes)
        rows.hidden.erase(note);
    return rows;
}

std::vector<int> KitRows::shownPadsOn(int note) const {
    std::vector<int> out;
    for (const auto& pad : pads)
        if (pad.shown && pad.note == note)
            out.push_back(pad.index);
    return out;
}

std::vector<KitRows::Pad> KitRows::hiddenPads() const {
    std::vector<Pad> out;
    std::copy_if(pads.begin(), pads.end(), std::back_inserter(out), [](const Pad& pad) { return !pad.shown; });
    return out;
}

std::vector<DrumLane> visibleDrumLanes(const synth::Clip* clip, bool showAll, const KitRows* kit) {
    std::set<int> held;
    if (clip != nullptr)
        for (const auto& note : clip->notes)
            held.insert(note.pitch);

    if (kit != nullptr) {
        std::vector<DrumLane> lanes = kit->lanes;
        std::set<int> listed;
        for (const auto& lane : lanes)
            listed.insert(lane.pitch);
        for (int pitch : held)
            if (listed.count(pitch) == 0 && kit->hidden.count(pitch) == 0)
                lanes.push_back(drumLaneForPitch(pitch));
        return lanes;
    }

    // Canonical order, a subset of it shown: defaults, then extras, then pitches outside the table by number.
    std::vector<DrumLane> lanes = defaultDrumLanes();
    std::set<int> listed;
    for (const auto& lane : lanes)
        listed.insert(lane.pitch);
    for (const auto& lane : extraDrumLanes()) {
        listed.insert(lane.pitch);
        if (showAll || held.count(lane.pitch) > 0)
            lanes.push_back(lane);
    }
    for (int pitch : held)
        if (listed.count(pitch) == 0)
            lanes.push_back(drumLaneForPitch(pitch));
    return lanes;
}

} // namespace synth::ui
