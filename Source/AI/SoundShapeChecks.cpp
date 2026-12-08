// SoundShapeChecks.cpp -- the shape checks declared in SoundShapeChecks.h.
//
// Everything is read from the response JSON the way the plan reader sees it: node ids, insert ids and
// envelope ids share one namespace, a modulation names its source and dest by those ids, and a param
// the response leaves out stands at the module's own default (read from a real module, never
// restated here), so "sustain left out" is judged as the 0.7 it would build with.
#include "SoundShapeChecks.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/Sequencer/SequencerPattern.h"
#include "Timeline/TimelineOps.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <vector>

namespace synth::soundshape {

namespace {

// Thresholds of the three checks. The pluck ones follow the prompt's sound-design words.
constexpr double kPluckMaxAttack = 0.02;
constexpr double kPluckMaxDecay = 0.5;
constexpr double kPluckMaxSustain = 0.01;
constexpr double kAcidMaxSustain = 0.3;
constexpr double kAcidMinResonanceFraction = 0.6;
constexpr int kMinAccentSpread = 20; // velocity units between the quietest and loudest step
constexpr double kBarBeats = 4.0;
constexpr int kMinPatternNotes = 4;
constexpr double kBeatTolerance = 1e-6;

using IdMap = std::map<juce::int64, juce::var>; // id -> that node's params object (void when it has none)

bool isEnvelopeType(const juce::String& type) { return type == "ADSR" || type == "Amp Env" || type == "Filter Env"; }

bool readId(const juce::var& v, juce::int64& out) {
    if (v.isInt() || v.isInt64()) {
        out = static_cast<juce::int64>(v);
        return true;
    }
    if (v.isDouble() && std::floor(static_cast<double>(v)) == static_cast<double>(v)) {
        out = static_cast<juce::int64>(static_cast<double>(v));
        return true;
    }
    return false;
}

// `params[id]` when the response set it to a number, else the module's own default.
double valueOf(const char* moduleType, const juce::var& params, const char* id) {
    if (params.isObject() && params.hasProperty(id)) {
        const juce::var v = params.getProperty(id, {});
        if (v.isInt() || v.isInt64() || v.isDouble())
            return static_cast<double>(v);
    }
    auto probe = AIStateMapper::createModule(moduleType);
    if (probe != nullptr)
        for (auto* param : probe->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
                ranged != nullptr && ranged->paramID == id)
                return ranged->convertFrom0to1(ranged->getDefaultValue());
    return 0.0;
}

// The raw value `fraction` of the way through a Filter parameter's own range.
double filterRangePoint(const char* paramId, double fraction) {
    auto probe = AIStateMapper::createModule("Filter");
    if (probe != nullptr)
        for (auto* param : probe->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
                ranged != nullptr && ranged->paramID == paramId)
                return ranged->convertFrom0to1(static_cast<float>(fraction));
    return 0.0;
}

int filterCutoffChannel() {
    static const int channel = [] {
        auto probe = AIStateMapper::createModule("Filter");
        auto* module = dynamic_cast<ModuleBase*>(probe.get());
        return module != nullptr ? module->modulationChannelForParam("cutoff") : -1;
    }();
    return channel;
}

// Every envelope and Filter a response or patch names by id: ADSR/Filter nodes, and the envelope and
// Filter inserts of its addInstrumentTrack ops. `trackEnvelopes` also keeps the params of every
// track envelope, id or not, for the checks that do not need to address it.
struct Nodes {
    IdMap envelopes, filters;
    std::vector<juce::var> trackEnvelopes;
    std::vector<juce::var> oscillators; // params of every Oscillator: patch nodes and new tracks' instruments
    // A new track's Filter insert id -> that track's envelope id (-1 when the track gave its envelope none).
    // Only the track's own envelope is triggered by its notes, so it is the only valid source for that Filter.
    std::map<juce::int64, juce::int64> insertOwnEnvelope;
};

void collectPatchNodes(const juce::var& root, Nodes& out) {
    auto* nodes = root.getProperty("nodes", {}).getArray();
    if (nodes == nullptr)
        return;
    for (const auto& node : *nodes) {
        juce::int64 id = 0;
        if (!readId(node.getProperty("id", {}), id))
            continue;
        const juce::String type = node.getProperty("type", {}).toString();
        if (isEnvelopeType(type))
            out.envelopes[id] = node.getProperty("params", {});
        else if (type == "Filter")
            out.filters[id] = node.getProperty("params", {});
        else if (type == "Oscillator")
            out.oscillators.push_back(node.getProperty("params", {}));
    }
}

void collectTrackBuilds(const juce::var& root, Nodes& out) {
    auto* ops = root.getProperty("timelineOps", {}).getArray();
    if (ops == nullptr)
        return;
    for (const auto& op : *ops) {
        if (op.getProperty("op", {}).toString() != "addInstrumentTrack")
            continue;
        if (op.getProperty("instrument", {}).toString() == "Oscillator")
            out.oscillators.push_back(op.getProperty("instrumentParams", {}));
        juce::int64 envelopeId = -1;
        if (!TimelineOps::instrumentOwnsItsEnvelope(op.getProperty("instrument", {}).toString())) {
            const juce::var envelope = op.getProperty("envelope", {});
            const juce::var params = envelope.getProperty("params", {});
            out.trackEnvelopes.push_back(params);
            juce::int64 id = 0;
            if (readId(envelope.getProperty("id", {}), id)) {
                out.envelopes[id] = params;
                envelopeId = id;
            }
        }
        if (auto* inserts = op.getProperty("inserts", {}).getArray())
            for (const auto& insert : *inserts) {
                juce::int64 id = 0;
                if (insert.getProperty("type", {}).toString() == "Filter" && readId(insert.getProperty("id", {}), id)) {
                    out.filters[id] = insert.getProperty("params", {});
                    out.insertOwnEnvelope[id] = envelopeId;
                }
            }
    }
}

// The Oscillator's waveform param as the response sets it (a name, or the choice index), else its default.
bool isSawOrSquare(const juce::var& params) {
    const juce::var waveform = params.getProperty("waveform", {});
    if (waveform.isString())
        return waveform.toString().equalsIgnoreCase("Saw") || waveform.toString().equalsIgnoreCase("Square");
    if (waveform.isInt() || waveform.isDouble()) {
        auto probe = AIStateMapper::createModule("Oscillator");
        for (auto* param : probe->getParameters())
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(param);
                choice != nullptr && choice->paramID == "waveform") {
                const int index = static_cast<int>(static_cast<double>(waveform));
                return index >= 0 && index < choice->choices.size() &&
                       (choice->choices[index] == "Saw" || choice->choices[index] == "Square");
            }
    }
    return false; // left out: the default is a Sine
}

// One modulation from an envelope onto a Filter's cutoff, with both ends' params.
struct CutoffModulation {
    juce::var envelopeParams, filterParams;
};

bool targetsCutoff(const juce::var& modulation) {
    const juce::var destParam = modulation.getProperty("destParam", {});
    if (destParam.isString())
        return destParam.toString() == "cutoff";
    juce::int64 port = 0;
    return readId(modulation.getProperty("destPort", {}), port) && port == filterCutoffChannel();
}

// All cutoff modulations in `response`, or the reason there are none.
juce::String findCutoffModulations(const juce::var& response, const juce::var& existingPatch,
                                   std::vector<CutoffModulation>& found) {
    Nodes nodes;
    collectPatchNodes(existingPatch, nodes);
    collectPatchNodes(response, nodes);
    collectTrackBuilds(response, nodes);

    auto* modulations = response.getProperty("modulations", {}).getArray();
    if (modulations == nullptr || modulations->isEmpty())
        return "the response has no modulation, so no envelope moves a filter";
    juce::String firstProblem;
    for (const auto& modulation : *modulations) {
        juce::int64 source = 0, dest = 0;
        const bool named =
            readId(modulation.getProperty("source", {}), source) && readId(modulation.getProperty("dest", {}), dest);
        const auto envelope = nodes.envelopes.find(source);
        const auto filter = nodes.filters.find(dest);
        juce::String problem;
        if (!named || envelope == nodes.envelopes.end())
            problem = "a modulation's source is not an envelope (an envelope id or an ADSR node)";
        else if (filter == nodes.filters.end())
            problem = "an envelope modulates something that is not a Filter";
        else if (!targetsCutoff(modulation))
            problem = "an envelope modulates a Filter parameter other than cutoff";
        else if (const auto own = nodes.insertOwnEnvelope.find(dest);
                 own != nodes.insertOwnEnvelope.end() && own->second != source)
            problem = "a new track's Filter is moved by another envelope, not the track's own (give the track's "
                      "envelope an id and use it as the source)";
        if (problem.isNotEmpty()) {
            firstProblem = firstProblem.isEmpty() ? problem : firstProblem;
            continue;
        }
        found.push_back({envelope->second, filter->second});
    }
    return found.empty() ? firstProblem : juce::String();
}

bool isSequencerType(const juce::String& type) { return type == "Sequencer" || type == "Poly Sequencer"; }

// The ids of the Sequencer / Poly Sequencer nodes of a response's patch.
std::set<juce::int64> sequencerNodeIds(const juce::var& response) {
    std::set<juce::int64> ids;
    if (auto* nodes = response.getProperty("nodes", {}).getArray())
        for (const auto& node : *nodes) {
            juce::int64 id = 0;
            if (isSequencerType(node.getProperty("type", {}).toString()) && readId(node.getProperty("id", {}), id))
                ids.insert(id);
        }
    return ids;
}

// Names of the new tracks whose instrument a response's sequencer is wired to.
std::set<juce::String> sequencerDrivenTrackNames(const juce::var& response) {
    std::set<juce::String> names;
    const auto sequencers = sequencerNodeIds(response);
    if (sequencers.empty())
        return names;
    std::set<juce::int64> targets;
    if (auto* connections = response.getProperty("connections", {}).getArray())
        for (const auto& connection : *connections) {
            juce::int64 src = 0, dst = 0;
            if (readId(connection.getProperty("src", {}), src) && readId(connection.getProperty("dst", {}), dst) &&
                sequencers.count(src) > 0)
                targets.insert(dst);
        }
    if (auto* ops = response.getProperty("timelineOps", {}).getArray())
        for (const auto& op : *ops) {
            juce::int64 instrumentId = 0;
            if (op.getProperty("op", {}).toString() == "addInstrumentTrack" &&
                readId(op.getProperty("instrumentId", {}), instrumentId) && targets.count(instrumentId) > 0)
                names.insert(op.getProperty("name", {}).toString());
        }
    return names;
}

// The ids of the instruments this response's addInstrumentTrack ops declare.
std::set<juce::int64> newInstrumentIds(const juce::var& response) {
    std::set<juce::int64> ids;
    if (auto* ops = response.getProperty("timelineOps", {}).getArray())
        for (const auto& op : *ops) {
            juce::int64 id = 0;
            if (op.getProperty("op", {}).toString() == "addInstrumentTrack" &&
                readId(op.getProperty("instrumentId", {}), id))
                ids.insert(id);
        }
    return ids;
}

bool asksForAccents(const juce::String& request) {
    const auto lower = request.toLowerCase();
    return lower.contains("accent") || lower.contains("punchy") || lower.contains("groove");
}

struct NewTrack {
    juce::String name;
    bool drumKit = false;
};

// The tracks a response adds, in the order the applier appends them.
std::vector<NewTrack> newTracks(const juce::var& response) {
    std::vector<NewTrack> tracks;
    if (auto* ops = response.getProperty("timelineOps", {}).getArray())
        for (const auto& op : *ops)
            if (const auto opName = op.getProperty("op", {}).toString();
                opName == "addTrack" || opName == "addInstrumentTrack")
                tracks.push_back(
                    {op.getProperty("name", {}).toString(), op.getProperty("instrument", {}).toString() == "Drum Kit"});
    return tracks;
}

// Which of `tracks` an op's "track" selector (a name, or {"index": N}) reaches; -1 for none of them.
int newTrackFor(const juce::var& selector, const std::vector<NewTrack>& tracks, int existingTrackCount) {
    if (selector.isString()) {
        for (size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].name == selector.toString())
                return static_cast<int>(i);
        return -1;
    }
    const juce::var index = selector.getProperty("index", {});
    if (!index.isInt() && !index.isInt64())
        return -1;
    const int at = static_cast<int>(index) - std::max(0, existingTrackCount);
    return at >= 0 && at < static_cast<int>(tracks.size()) ? at : -1;
}

bool isKitPitch(int pitch) { return DrumKitModule::drumForNote(pitch) != DrumKitModule::Drum::None; }

double beatsOf(const juce::var& object, const char* key) { return static_cast<double>(object.getProperty(key, 0.0)); }

bool isFourOnTheFloor(const juce::Array<juce::var>& notes) {
    for (int beat = 0; beat < 4; ++beat) {
        const bool kicked = std::any_of(notes.begin(), notes.end(), [beat](const juce::var& note) {
            return DrumKitModule::drumForNote(static_cast<int>(note.getProperty("pitch", -1))) ==
                       DrumKitModule::Drum::Kick &&
                   std::abs(beatsOf(note, "startBeat") - beat) < kBeatTolerance;
        });
        if (!kicked)
            return false;
    }
    return true;
}

// The first thing wrong with one added track's clips, or empty; `floor` is set when a clip is four-on-the-floor.
juce::String patternProblem(const NewTrack& track, const std::vector<juce::var>& clips, bool& floor) {
    const auto name = "track \"" + track.name + "\"";
    int count = 0;
    for (const auto& clip : clips) {
        auto* notes = clip.getProperty("notes", {}).getArray();
        if (notes == nullptr || notes->isEmpty())
            continue;
        if (beatsOf(clip, "lengthBeats") < kBarBeats - kBeatTolerance)
            return name + " has a clip shorter than a bar";
        count += notes->size();
        for (const auto& note : *notes)
            if (track.drumKit && !isKitPitch(static_cast<int>(note.getProperty("pitch", -1))))
                return name + " has pitch " + note.getProperty("pitch", {}).toString() + ", which no drum plays";
        floor = floor || (track.drumKit && isFourOnTheFloor(*notes));
    }
    if (count < kMinPatternNotes)
        return name + " has " + juce::String(count) + " notes (want at least " + juce::String(kMinPatternNotes) + ")";
    return {};
}

// The kit pitch of the first drum `text` names, or -1.
int drumPitchNamedIn(const juce::String& text) {
    static constexpr std::pair<const char*, int> kDrums[] = {
        {"kick", 36}, {"snare", 38}, {"clap", 39}, {"hat", 42}, {"hihat", 42}};
    for (const auto& word : juce::StringArray::fromTokens(text.toLowerCase(), " -_,.!?()\"'", ""))
        for (const auto& [name, pitch] : kDrums)
            if (word.startsWith(name))
                return pitch;
    return -1;
}

// Moves every note of `clips` no drum plays to `drum`; returns the pitches moved.
std::set<int> moveOffKitNotes(juce::Array<juce::var>& clips, int drum) {
    std::set<int> moved;
    for (auto& clip : clips)
        if (auto* notes = clip.getProperty("notes", {}).getArray())
            for (auto& note : *notes) {
                auto* object = note.getDynamicObject();
                if (object == nullptr || !object->hasProperty("pitch"))
                    continue;
                const int pitch = static_cast<int>(object->getProperty("pitch"));
                if (isKitPitch(pitch))
                    continue;
                moved.insert(pitch);
                object->setProperty("pitch", drum);
            }
    return moved;
}

bool isShortClip(const juce::var& clip) {
    const double length = beatsOf(clip, "lengthBeats");
    return clip.getDynamicObject() != nullptr && length > 0.0 && length < kBarBeats - kBeatTolerance;
}

// A note's start within its clip. A small model that cuts a pattern into one clip per beat sometimes writes the
// timeline beat instead; such a start lies past the clip's end, where it would never play, so it is read as one.
double startInClip(const juce::var& note, const juce::var& clip) {
    const double start = beatsOf(note, "startBeat"), length = beatsOf(clip, "lengthBeats");
    const double fromTimeline = start - beatsOf(clip, "startBeat");
    const bool absolute = start >= length - kBeatTolerance && fromTimeline >= 0.0 && fromTimeline < length;
    return absolute ? fromTimeline : start;
}

// `run` (back-to-back short clips, in time order) as one clip of whole bars that stops short of `limit`.
juce::var mergedClip(const std::vector<juce::var>& run, double limit) {
    const double start = beatsOf(run.front(), "startBeat");
    const double total = beatsOf(run.back(), "startBeat") + beatsOf(run.back(), "lengthBeats") - start;
    const double wholeBars = std::ceil((total - kBeatTolerance) / kBarBeats) * kBarBeats;
    juce::Array<juce::var> all;
    for (const auto& clip : run)
        if (auto* notes = clip.getProperty("notes", {}).getArray())
            for (const auto& note : *notes) {
                if (auto* object = note.getDynamicObject())
                    object->setProperty("startBeat", startInClip(note, clip) + beatsOf(clip, "startBeat") - start);
                all.add(note);
            }
    juce::var merged = run.front();
    merged.getDynamicObject()->setProperty("lengthBeats", std::max(total, std::min(wholeBars, limit - start)));
    merged.getDynamicObject()->setProperty("notes", all);
    return merged;
}

// Merges each run of back-to-back sub-bar clips; true when any were merged.
bool mergeShortClips(juce::Array<juce::var>& clips) {
    std::vector<juce::var> sorted(clips.begin(), clips.end());
    std::stable_sort(sorted.begin(), sorted.end(), [](const juce::var& a, const juce::var& b) {
        return beatsOf(a, "startBeat") < beatsOf(b, "startBeat");
    });
    juce::Array<juce::var> result;
    bool merged = false;
    for (size_t first = 0; first < sorted.size();) {
        size_t end = first + 1;
        while (isShortClip(sorted[first]) && end < sorted.size() && isShortClip(sorted[end]) &&
               std::abs(beatsOf(sorted[end - 1], "startBeat") + beatsOf(sorted[end - 1], "lengthBeats") -
                        beatsOf(sorted[end], "startBeat")) < kBeatTolerance)
            ++end;
        if (end - first == 1) {
            result.add(sorted[first]);
        } else {
            const double limit =
                end < sorted.size() ? beatsOf(sorted[end], "startBeat") : std::numeric_limits<double>::max();
            result.add(mergedClip({sorted.begin() + static_cast<std::ptrdiff_t>(first),
                                   sorted.begin() + static_cast<std::ptrdiff_t>(end)},
                                  limit));
            merged = true;
        }
        first = end;
    }
    if (merged)
        clips = result;
    return merged;
}

// The name of the track an op targets, for a plan note.
juce::String trackLabel(const juce::var& selector, const std::vector<NewTrack>& tracks, int at) {
    if (at >= 0)
        return tracks[static_cast<size_t>(at)].name;
    return selector.isString() ? selector.toString() : "at index " + selector.getProperty("index", {}).toString();
}

// Whether repairNotePatterns would change anything: a note no drum plays on a new kit track, or two back-to-back
// sub-bar clips. Read-only, so a plan that needs nothing (a full song is megabytes) is never copied.
bool needsPatternRepair(const juce::var& response, const std::vector<NewTrack>& tracks, int existingTrackCount) {
    auto* ops = response.getProperty("timelineOps", {}).getArray();
    if (ops == nullptr)
        return false;
    for (const auto& op : *ops) {
        auto* clips = op.getProperty("clips", {}).getArray();
        if (op.getProperty("op", {}).toString() != "placeClips" || clips == nullptr)
            continue;
        const int at = newTrackFor(op.getProperty("track", {}), tracks, existingTrackCount);
        const bool kit = at >= 0 && tracks[static_cast<size_t>(at)].drumKit;
        std::vector<std::pair<double, double>> spans; // start, length of every clip
        for (const auto& clip : *clips) {
            spans.emplace_back(beatsOf(clip, "startBeat"), beatsOf(clip, "lengthBeats"));
            if (auto* notes = clip.getProperty("notes", {}).getArray(); notes != nullptr && kit)
                for (const auto& note : *notes)
                    if (note.hasProperty("pitch") && !isKitPitch(static_cast<int>(note.getProperty("pitch", -1))))
                        return true;
        }
        std::stable_sort(spans.begin(), spans.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        const auto isShort = [](double length) { return length > 0.0 && length < kBarBeats - kBeatTolerance; };
        for (size_t i = 1; i < spans.size(); ++i)
            if (isShort(spans[i - 1].second) && isShort(spans[i].second) &&
                std::abs(spans[i - 1].first + spans[i - 1].second - spans[i].first) < kBeatTolerance)
                return true;
    }
    return false;
}

} // namespace

juce::var repairNotePatterns(const juce::var& response, const juce::String& request, juce::StringArray& notes,
                             int existingTrackCount) {
    const auto tracks = newTracks(response);
    if (!needsPatternRepair(response, tracks, existingTrackCount))
        return response;
    juce::var fixed = juce::JSON::parse(juce::JSON::toString(response));
    auto* ops = fixed.getProperty("timelineOps", {}).getArray();
    if (ops == nullptr)
        return response;
    bool repaired = false;
    for (auto& op : *ops) {
        auto* clips = op.getProperty("clips", {}).getArray();
        if (op.getProperty("op", {}).toString() != "placeClips" || clips == nullptr)
            continue;
        const juce::var selector = op.getProperty("track", {});
        const int at = newTrackFor(selector, tracks, existingTrackCount);
        const auto name = trackLabel(selector, tracks, at);
        if (at >= 0 && tracks[static_cast<size_t>(at)].drumKit) {
            int drum = drumPitchNamedIn(name);
            drum = drum >= 0 ? drum : drumPitchNamedIn(request);
            drum = drum >= 0 ? drum : 36;
            juce::StringArray moved;
            for (const int pitch : moveOffKitNotes(*clips, drum))
                moved.add(juce::String(pitch));
            if (!moved.isEmpty()) {
                notes.add("Notes on \"" + name + "\" used a pitch no drum plays (" + moved.joinIntoString(", ") +
                          "), so they were moved to drum note " + juce::String(drum));
                repaired = true;
            }
        }
        if (mergeShortClips(*clips)) {
            notes.add("Clips shorter than a bar on \"" + name + "\" were joined into one clip");
            repaired = true;
        }
    }
    return repaired ? fixed : response;
}

ShapeCheck checkPattern(const juce::var& response, bool fourOnTheFloor) {
    const auto tracks = newTracks(response);
    if (tracks.empty())
        return {false, "the response adds no track"};
    std::vector<std::vector<juce::var>> clipsOf(tracks.size());
    if (auto* ops = response.getProperty("timelineOps", {}).getArray())
        for (const auto& op : *ops) {
            if (op.getProperty("op", {}).toString() != "placeClips")
                continue;
            const int at = newTrackFor(op.getProperty("track", {}), tracks, 0);
            if (auto* clips = op.getProperty("clips", {}).getArray(); clips != nullptr && at >= 0)
                for (const auto& clip : *clips)
                    clipsOf[static_cast<size_t>(at)].push_back(clip);
        }
    bool floor = false;
    for (size_t i = 0; i < tracks.size(); ++i)
        if (const auto problem = patternProblem(tracks[i], clipsOf[i], floor); problem.isNotEmpty())
            return {false, problem};
    if (fourOnTheFloor && !floor)
        return {false, "no Drum Kit clip has a kick on beats 0, 1, 2 and 3"};
    return {true, "every added track plays a pattern of at least a bar"};
}

juce::var repairSequencerWiring(const juce::var& response, juce::StringArray& notes) {
    const auto sequencers = sequencerNodeIds(response);
    const auto instruments = newInstrumentIds(response);
    if (sequencers.empty() || instruments.empty())
        return response;
    juce::var fixed = juce::JSON::parse(juce::JSON::toString(response));
    bool rewired = false;
    std::set<juce::int64> started;
    std::set<std::pair<juce::int64, juce::int64>> drives; // sequencer id -> new instrument id
    bool gated = false;
    if (auto* connections = fixed.getProperty("connections", {}).getArray()) {
        for (auto& connection : *connections) {
            auto* object = connection.getDynamicObject();
            juce::int64 src = 0, dst = 0;
            if (object == nullptr || !readId(object->getProperty("src"), src) ||
                !readId(object->getProperty("dst"), dst) || sequencers.count(src) == 0 || instruments.count(dst) == 0)
                continue;
            // A port left out reads as 0 when the patch is applied.
            if (static_cast<int>(object->getProperty("srcPort")) >= 0 ||
                static_cast<int>(object->getProperty("dstPort")) >= 0) {
                object->setProperty("srcPort", -1);
                object->setProperty("dstPort", -1);
                rewired = true;
            }
            started.insert(src);
            drives.insert({src, dst});
        }
        // The track's ADSR hears notes only from Track In, which has no clips here: a sequencer that feeds just the
        // instrument leaves the envelope shut and the track silent. Feed the envelope the same notes.
        std::map<juce::int64, juce::int64> envelopeOf; // instrument id -> that track's envelope id
        if (auto* ops = fixed.getProperty("timelineOps", {}).getArray())
            for (const auto& op : *ops) {
                juce::int64 instrumentId = 0, envelopeId = 0;
                if (op.getProperty("op", {}).toString() == "addInstrumentTrack" &&
                    readId(op.getProperty("instrumentId", {}), instrumentId) &&
                    readId(op.getProperty("envelope", {}).getProperty("id", {}), envelopeId))
                    envelopeOf[instrumentId] = envelopeId;
            }
        std::set<std::pair<juce::int64, juce::int64>> cabled;
        for (const auto& connection : *connections) {
            juce::int64 src = 0, dst = 0;
            if (readId(connection.getProperty("src", {}), src) && readId(connection.getProperty("dst", {}), dst))
                cabled.insert({src, dst});
        }
        for (const auto& [sequencer, instrument] : drives) {
            const auto envelope = envelopeOf.find(instrument);
            if (envelope == envelopeOf.end() || !cabled.insert({sequencer, envelope->second}).second)
                continue;
            auto* cable = new juce::DynamicObject();
            cable->setProperty("src", (juce::int64)sequencer);
            cable->setProperty("srcPort", -1);
            cable->setProperty("dst", (juce::int64)envelope->second);
            cable->setProperty("dstPort", -1);
            connections->add(juce::var(cable));
            gated = true;
        }
    }
    if (auto* nodes = fixed.getProperty("nodes", {}).getArray())
        for (auto& node : *nodes) {
            juce::int64 id = 0;
            auto* object = node.getDynamicObject();
            if (object == nullptr || !readId(object->getProperty("id"), id) || started.count(id) == 0)
                continue;
            auto* params = object->getProperty("params").getDynamicObject();
            if (params == nullptr) {
                object->setProperty("params", juce::var(new juce::DynamicObject()));
                params = object->getProperty("params").getDynamicObject();
            }
            if (!params->hasProperty("run")) {
                params->setProperty("run", 1);
                notes.add("A sequencer was set to Run, because it is silent until Run is on");
            }
        }
    if (rewired)
        notes.add("A sequencer's cable to a track's instrument was changed to a MIDI cable, because a sequencer sends "
                  "notes rather than audio");
    if (gated)
        notes.add("A sequencer was also cabled to its track's envelope, because the envelope hears notes only from "
                  "Track In and would stay shut");
    return fixed;
}

juce::var dropDoubledClipNotes(const juce::var& response, juce::StringArray& notes, int existingTrackCount) {
    const auto driven = sequencerDrivenTrackNames(response);
    if (driven.empty())
        return response;
    juce::var fixed = juce::JSON::parse(juce::JSON::toString(response));
    auto* ops = fixed.getProperty("timelineOps", {}).getArray();
    if (ops == nullptr)
        return response;
    // The applier runs every track-adding op before any clip op, and each appends one track after the existing
    // ones (an Automation track stays last, so the count excludes it): a new track's index is the count before it,
    // and an op that targets { "index": N } reaches a new track when N lands on one of them.
    std::map<int, juce::String> newTrackAt;
    int trackCount = std::max(0, existingTrackCount);
    for (const auto& op : *ops)
        if (const auto opName = op.getProperty("op", {}).toString();
            opName == "addTrack" || opName == "addInstrumentTrack")
            newTrackAt[trackCount++] = op.getProperty("name", {}).toString();
    std::set<juce::String> fixedTracks, droppedMidiTracks;
    juce::Array<int> midiClipOps;
    for (int i = 0; i < ops->size(); ++i) {
        auto& op = ops->getReference(i);
        const juce::String opName = op.getProperty("op", {}).toString();
        if (opName != "placeClips" && opName != "placeMidiClip")
            continue;
        juce::String track;
        const juce::var selector = op.getProperty("track", {});
        if (selector.isString()) {
            track = selector.toString();
        } else if (selector.getDynamicObject() != nullptr && selector.hasProperty("index")) {
            const juce::var index = selector.getProperty("index", {});
            if (index.isInt() || index.isInt64()) {
                if (const auto found = newTrackAt.find(static_cast<int>(index)); found != newTrackAt.end())
                    track = found->second;
            }
        }
        if (driven.count(track) == 0)
            continue;
        if (opName == "placeMidiClip") {
            midiClipOps.add(i);
            droppedMidiTracks.insert(track);
            continue;
        }
        auto* clips = op.getProperty("clips", {}).getArray();
        if (clips == nullptr)
            continue;
        for (auto& clip : *clips)
            if (auto* clipObject = clip.getDynamicObject(); clipObject != nullptr && clipObject->hasProperty("notes")) {
                auto* clipNotes = clipObject->getProperty("notes").getArray();
                if (clipNotes != nullptr && !clipNotes->isEmpty())
                    fixedTracks.insert(track);
                clipObject->removeProperty("notes");
            }
    }
    if (fixedTracks.empty() && midiClipOps.isEmpty())
        return response;
    for (int k = midiClipOps.size(); --k >= 0;)
        ops->remove(midiClipOps[k]);
    for (const auto& track : fixedTracks)
        notes.add("Track \"" + track +
                  "\" has a sequencer and clip notes for the same part, so the clip notes were left "
                  "out and the sequencer plays it once");
    for (const auto& track : droppedMidiTracks)
        notes.add("Track \"" + track +
                  "\" has a sequencer and a MIDI clip for the same part, so the MIDI clip was left "
                  "out and the sequencer plays it once");
    return fixed;
}

ShapeCheck checkAccents(const juce::var& response, const juce::String& request) {
    if (!asksForAccents(request))
        return {true, "accents were not asked for"};
    const auto defaultVelocity = static_cast<int>(SequencerStep{}.velocity);
    if (auto* nodes = response.getProperty("nodes", {}).getArray())
        for (const auto& node : *nodes) {
            if (!isSequencerType(node.getProperty("type", {}).toString()))
                continue;
            auto* steps = node.getProperty("state", {}).getProperty("steps", {}).getArray();
            if (steps == nullptr)
                continue;
            int lowest = 128, highest = 0;
            for (const auto& step : *steps) {
                if (step.hasProperty("on") && !static_cast<bool>(step.getProperty("on", true)))
                    continue;
                const auto velocity =
                    step.hasProperty("velocity") ? static_cast<int>(step.getProperty("velocity", {})) : defaultVelocity;
                lowest = std::min(lowest, velocity);
                highest = std::max(highest, velocity);
            }
            if (highest > 0 && highest - lowest < kMinAccentSpread)
                return {false, "The accents came out flat: the sequencer's step velocities only span " +
                                   juce::String(highest - lowest) + " (want at least " +
                                   juce::String(kMinAccentSpread) + "), so the steps sound about equally loud"};
        }
    return {true, "step velocities spread enough, or no sequencer pattern to judge"};
}

ShapeCheck checkPluck(const juce::var& response) {
    Nodes nodes;
    collectPatchNodes(response, nodes);
    collectTrackBuilds(response, nodes);
    std::vector<juce::var> candidates = nodes.trackEnvelopes;
    // Only the ADSR nodes this response itself adds; the track-envelope ids duplicate trackEnvelopes.
    Nodes patchOnly;
    collectPatchNodes(response, patchOnly);
    for (const auto& [id, params] : patchOnly.envelopes)
        candidates.push_back(params);
    if (candidates.empty())
        return {false, "no envelope in the response (no addInstrumentTrack envelope, no ADSR node)"};

    juce::String closest;
    for (const auto& params : candidates) {
        const double attack = valueOf("ADSR", params, "attack");
        const double decay = valueOf("ADSR", params, "decay");
        const double sustain = valueOf("ADSR", params, "sustain");
        if (sustain <= kPluckMaxSustain && decay <= kPluckMaxDecay && attack <= kPluckMaxAttack)
            return {true, "envelope attack " + juce::String(attack) + ", decay " + juce::String(decay) + ", sustain " +
                              juce::String(sustain)};
        if (closest.isEmpty())
            closest = "envelope attack " + juce::String(attack) + ", decay " + juce::String(decay) + ", sustain " +
                      juce::String(sustain) + " is not plucky (want sustain 0, decay <= 0.5, attack <= 0.02)";
    }
    return {false, closest};
}

ShapeCheck checkFilterEnvelope(const juce::var& response, const juce::var& existingPatch) {
    std::vector<CutoffModulation> found;
    if (const auto problem = findCutoffModulations(response, existingPatch, found); problem.isNotEmpty())
        return {false, problem};
    return {true, "an envelope modulates a Filter's cutoff"};
}

ShapeCheck checkWobbleExisting(const juce::var& response, const juce::var& existingPatch) {
    if (auto* ops = response.getProperty("timelineOps", {}).getArray())
        for (const auto& op : *ops) {
            const auto kind = op.getProperty("op", {}).toString();
            if (kind == "addInstrumentTrack" || kind == "addTrack")
                return {false, "a track was added beside the one asked about"};
        }
    Nodes existing;
    collectPatchNodes(existingPatch, existing);
    std::set<juce::int64> lfos;
    for (const auto& root : {existingPatch, response})
        if (auto* nodes = root.getProperty("nodes", {}).getArray())
            for (const auto& node : *nodes) {
                juce::int64 id = 0;
                if (node.getProperty("type", {}).toString() == "LFO" && readId(node.getProperty("id", {}), id))
                    lfos.insert(id);
            }
    if (auto* modulations = response.getProperty("modulations", {}).getArray())
        for (const auto& modulation : *modulations) {
            juce::int64 source = 0, dest = 0;
            if (readId(modulation.getProperty("source", {}), source) &&
                readId(modulation.getProperty("dest", {}), dest) && lfos.count(source) > 0 &&
                existing.filters.count(dest) > 0 && targetsCutoff(modulation))
                return {true, "an LFO modulates the existing Filter's cutoff"};
        }
    return {false, "no LFO moves the cutoff of a Filter already in the patch"};
}

ShapeCheck checkAcid(const juce::var& response, const juce::var& existingPatch) {
    std::vector<CutoffModulation> found;
    if (const auto problem = findCutoffModulations(response, existingPatch, found); problem.isNotEmpty())
        return {false, problem};

    Nodes nodes;
    collectPatchNodes(existingPatch, nodes);
    collectPatchNodes(response, nodes);
    collectTrackBuilds(response, nodes);
    bool sawOrSquare = false;
    for (const auto& params : nodes.oscillators)
        sawOrSquare = sawOrSquare || isSawOrSquare(params);
    if (!sawOrSquare)
        return {false, "no Saw or Square oscillator (set instrumentParams {\"waveform\": \"Saw\"} on the track)"};

    const double minResonance = filterRangePoint("resonance", kAcidMinResonanceFraction);
    juce::String firstProblem;
    for (const auto& match : found) {
        const juce::var filterType = match.filterParams.getProperty("filterType", {});
        const bool lowPass24 =
            filterType.isVoid() || (filterType.isString() && filterType.toString().equalsIgnoreCase("LPF24")) ||
            ((filterType.isInt() || filterType.isDouble()) && static_cast<double>(filterType) == 0.0);
        const double resonance = valueOf("Filter", match.filterParams, "resonance");
        const double sustain = valueOf("ADSR", match.envelopeParams, "sustain");
        juce::String problem;
        if (!lowPass24)
            problem = "the filter is not the 24 dB low-pass (filterType LPF24)";
        else if (resonance < minResonance)
            problem = "filter resonance " + juce::String(resonance) + " is below " + juce::String(minResonance);
        else if (sustain > kAcidMaxSustain)
            problem = "envelope sustain " + juce::String(sustain) + " is above " + juce::String(kAcidMaxSustain);
        else
            return {true,
                    "LPF24, resonance " + juce::String(resonance) + ", envelope sustain " + juce::String(sustain)};
        firstProblem = firstProblem.isEmpty() ? problem : firstProblem;
    }
    return {false, firstProblem};
}

} // namespace synth::soundshape
