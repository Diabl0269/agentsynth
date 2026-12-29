#pragma once

#include "Transport/TempoMap.h"
#include <array>

#include <juce_core/juce_core.h>
#include <optional>
#include <set>
#include <vector>

// Concern: how the new part of an edit plan joins music that is already there: on a second track, in place of the old
// bars, or on top of them. Pure functions over the plan's JSON and a short description of the project; the plan a chat
// keeps is always the model's own, and every variant is made from it (docs/ai/timeline-ops.md#where-a-new-part-goes).
namespace synth::planplace {

enum class Choice { newTrack, replace, merge };

/** The kind of part a track plays, read from its name or its instrument. */
enum class Role { unknown, drums, bass, lead, pad, chords, arp };

/** Beats [start, end). */
struct Span {
    double start = 0.0;
    double end = 0.0;
};

/** One track of the project, in document order. */
struct TrackInfo {
    juce::String name;
    bool midi = true;
    bool automation = false; // the Automation track: new tracks land before it
    bool frozen = false;
    Role role = Role::unknown;
    std::vector<Span> notes;            // its MIDI clips that hold notes
    std::set<juce::uint32> modules;     // the modules only this track plays, by node uid
    std::set<juce::String> moduleUuids; // the same modules, by uuid
    juce::String cannotCopy;            // why a second track with the same sound cannot be made; empty = it can
};

struct Project {
    std::vector<TrackInfo> tracks;
    std::set<juce::uint32> liveModules; // every node uid in the patch
    int maxTracks = 256;
    TempoMapData meter; // the song's bar lines; 4/4 until set
};

struct Request {
    std::optional<Choice> chosen; // the person's pick; without one the starting choice is worked out
    juce::String words;           // what the person asked for
    bool song = false;            // the plan builds a whole song
    double songBeats = 0.0;       // the song's length; 0 = read from the plan's clips
};

/** What one line under the row says happens to the person's project. */
enum class Effect { added, removed, changed };

struct Line {
    Effect effect = Effect::changed;
    juce::String text;
    bool operator==(const Line& other) const { return effect == other.effect && text == other.text; }
    bool operator!=(const Line& other) const { return !(*this == other); }
};

/** The lines as one sentence, for a screen reader, the chat's notes and test mode. No closing full stop. */
juce::String joinedText(const std::vector<Line>& lines);

/** One segment of the row. */
struct Option {
    juce::String label;        // "New track", "Replace", "Merge into Drums"
    std::vector<Line> lines;   // what this choice will do, one effect each, naming the tracks
    std::vector<Line> resting; // what it did, for the applied card
    juce::String whyOff;       // empty = available
    bool available() const { return whyOff.isEmpty(); }
};

/** A second track with the sound of `source` (an index into Project::tracks), made before the plan runs. Only the app
 *  asks for one; it is not a timelineOps operation, so no plan can carry it. */
struct Copy {
    int source = -1;
    juce::String name;
};

struct Placement {
    bool asks = false; // the new part meets music that is there, so the card shows the row
    Choice choice = Choice::newTrack;
    std::array<Option, 3> options; // by Choice
    juce::var plan;                // the plan to run for `choice`
    std::vector<Copy> copies;      // the tracks to copy first for `choice`
    const Option& option(Choice c) const { return options[(size_t)c]; }
    const Option& current() const { return option(choice); }
};

/** Works out whether `plan` meets music in `project`, what each choice would do, and the plan for the choice in force.
 *  A new track whose name is taken with nothing in the way is numbered and asks nothing. `plan` is not changed. */
Placement placePlan(const juce::var& plan, const Project& project, const Request& request);

/** Words in a track's name: "Kick pattern" is drums, "Sub" is bass. */
Role roleOfName(const juce::String& name);

/** What the person's words ask for; nullopt when they do not say. `targets` = the tracks in the way, so "to my drums"
 *  only counts when it means one of them. */
std::optional<Choice> choiceFromWords(const juce::String& words, const std::vector<TrackInfo>& targets);

/** The word a choice is saved as in a chat ("new", "replace", "merge"), and back. */
juce::String keyOf(Choice choice);
std::optional<Choice> choiceForKey(const juce::String& key);

// -- shared by the PlanPlacement units ---------------------------------------------------------------------------

/** Whole bars of `meter` (null = 4/4) covering `spans`, sorted, touching runs joined; bars nothing covers stay out. */
std::vector<Span> wholeBars(std::vector<Span> spans, const TempoMapData* meter = nullptr);
bool overlaps(const std::vector<Span>& a, const std::vector<Span>& b);
/** "bars 1-4 and 9-12", "bar 3". */
juce::String barsText(const std::vector<Span>& bars, const TempoMapData* meter = nullptr);
/** A preview line for a person: "at 16-32" reads "in bars 5-8". What the model is sent stays in beats. */
juce::String beatsAsBars(const juce::String& previewLine, const TempoMapData* meter = nullptr);
/** "Drums, Bass and Lead"; past three names "Drums, Bass and 2 more". */
juce::String nameList(const std::vector<juce::String>& names);

/** Takes out of `root` everything that hung on the modules `gone` (ids of tracks the plan no longer builds): cables,
 *  modulations and lanes that touch them, new modules left without what fed them or what they fed, and a module
 *  request that named one. A patch with nothing left is removed. Modules in `live` are never dropped. */
void dropModules(juce::DynamicObject& root, std::set<juce::uint32> gone, const std::set<juce::uint32>& live);

/** Every module id an addInstrumentTrack op gives out: instrument, envelope, inserts. */
std::set<juce::uint32> moduleIdsOf(const juce::var& trackOp);

/** True when the plan's patch or lanes change a module only `track` plays. */
bool changesSoundOf(const juce::var& plan, const TrackInfo& track);

} // namespace synth::planplace
