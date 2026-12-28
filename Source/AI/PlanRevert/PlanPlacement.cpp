#include "PlanPlacement.h"
#include "Transport/BarSpan.h"

#include "PlanTrackRename.h"
#include "Timeline/MidiClipFile.h"
#include "Timeline/TimelineOps.h"
#include "Timeline/UniqueTrackName.h"

#include <algorithm>
#include <cmath>
#include <map>

// Concern: finding where a plan's new parts meet music that is there, and writing the plan each choice runs.
namespace synth::planplace {

namespace {

constexpr double kMaxBeat = 1.0e7; // past anything a plan may place; a wild number is left for validation to name

// One stream of clips the plan writes: onto a track it creates, or onto one that is there.
struct Part {
    bool created = false;
    int track = -1; // the track it lands on (an index into Project::tracks); -1 = one the plan creates
    juce::String name;
    Role role = Role::unknown;
    std::vector<Span> bars;
    std::vector<int> placeOps; // indexes into the plan's timelineOps
    int target = -1;           // the track whose music is in the way; -1 = none
};

juce::String opNameOf(const juce::var& op) { return op.getProperty("op", {}).toString(); }
bool isPlaceOp(const juce::var& op) { return opNameOf(op) == "placeClips" || opNameOf(op) == "placeMidiClip"; }
bool isNewMidiTrackOp(const juce::var& op) {
    return opNameOf(op) == "addInstrumentTrack" ||
           (opNameOf(op) == "addTrack" && op.getProperty("kind", {}).toString() == "midi");
}

const juce::Array<juce::var>& opsOf(const juce::var& plan) {
    static const juce::Array<juce::var> none;
    const auto* ops = plan.getProperty("timelineOps", {}).getArray();
    return ops != nullptr ? *ops : none;
}

bool readSpan(const juce::var& object, const char* endKey, bool endIsLength, Span& out) {
    const auto number = [](const juce::var& v) { return v.isDouble() || v.isInt() || v.isInt64(); };
    const auto start = object.getProperty("startBeat", 0.0), end = object.getProperty(endKey, {});
    if (!number(start) || !number(end))
        return false;
    out.start = (double)start;
    out.end = endIsLength ? out.start + (double)end : (double)end;
    return out.start >= 0.0 && out.end > out.start && out.end < kMaxBeat;
}

// The beats one placeClips or placeMidiClip op puts notes on.
std::vector<Span> spansOf(const juce::var& op) {
    std::vector<Span> spans;
    if (const auto* clips = op.getProperty("clips", {}).getArray()) {
        for (const auto& clip : *clips) {
            const auto* notes = clip.getProperty("notes", {}).getArray();
            if (Span span; notes != nullptr && !notes->isEmpty() && readSpan(clip, "lengthBeats", true, span))
                spans.push_back(span);
        }
        return spans;
    }
    const auto blob = op.getProperty("midBase64", {}).toString();
    juce::MemoryOutputStream decoded;
    if (blob.isEmpty() || blob.length() > TimelineOps::kMaxMidBlobBytes ||
        !juce::Base64::convertFromBase64(decoded, blob))
        return spans;
    juce::MemoryInputStream in(decoded.getData(), decoded.getDataSize(), false);
    const auto start = (double)op.getProperty("startBeat", 0.0);
    double length = 0.0;
    for (const auto& track : MidiClipFile::importFromStream(in).tracks)
        for (const auto& note : track.notes)
            length = juce::jmax(length, note.startBeat + note.lengthBeats);
    if (start >= 0.0 && length > 0.0 && start + length < kMaxBeat)
        spans.push_back({start, start + length});
    return spans;
}

// A section played again carries the notes of its first bars to where it is placed.
void addRepeatedSections(const juce::Array<juce::var>& ops, std::vector<Span>& spans) {
    const auto placed = spans;
    std::map<juce::String, Span> sections;
    for (const auto& op : ops) {
        const auto name = op.getProperty("name", {}).toString();
        if (Span span; opNameOf(op) == "makeSection" && readSpan(op, "endBeat", false, span))
            sections[name] = span;
        const auto found = sections.find(name);
        if (opNameOf(op) != "placeSection" || found == sections.end())
            continue;
        const double shift = (double)op.getProperty("beat", 0.0) - found->second.start;
        for (const auto& span : placed) {
            const double start = juce::jmax(span.start, found->second.start) + shift;
            const double end = juce::jmin(span.end, found->second.end) + shift;
            if (start >= 0.0 && end > start && end < kMaxBeat)
                spans.push_back({start, end});
        }
    }
}

// What the plan writes and where: the working state every choice starts from.
struct Reader {
    juce::var plan; // the plan with its new tracks numbered where a name is taken
    const Project& project;
    const Request& request;
    std::vector<Part> parts;
    std::vector<int> createOps;            // the op that creates each new MIDI track
    std::vector<juce::String> createNames; // and its name in `plan`
    std::vector<juce::String> takenNames;  // every name in the project and in `plan`
    bool numbered = false;

    Reader(const juce::var& original, const Project& p, const Request& r)
        : project(p)
        , request(r) {
        for (const auto& track : project.tracks)
            takenNames.push_back(track.name);
        auto renamed = planrevert::renameClashingTracks(original, takenNames);
        plan = renamed.plan;
        numbered = !renamed.renames.empty();
        const auto& raw = opsOf(original);
        const auto& ops = opsOf(plan);
        for (int i = 0; i < ops.size(); ++i)
            if (isNewMidiTrackOp(ops[i])) {
                Part part;
                part.created = true;
                part.name = raw[i].getProperty("name", {}).toString();
                part.role = roleOfName(part.name);
                if (part.role == Role::unknown && ops[i].getProperty("instrument", {}).toString() == "Drum Kit")
                    part.role = Role::drums;
                createOps.push_back(i);
                createNames.push_back(ops[i].getProperty("name", {}).toString());
                takenNames.push_back(createNames.back());
                parts.push_back(std::move(part));
            }
        for (int i = 0; i < ops.size(); ++i)
            if (isPlaceOp(ops[i]))
                addPlaceOp(ops, i);
        for (auto& part : parts) {
            addRepeatedSections(ops, part.bars);
            part.bars = wholeBars(part.bars, &project.meter);
        }
        findTargets();
    }

    int existingCount() const {
        return (int)std::count_if(project.tracks.begin(), project.tracks.end(),
                                  [](const auto& t) { return !t.automation; });
    }

    void addPlaceOp(const juce::Array<juce::var>& ops, int index) {
        const auto selector = ops[index].getProperty("track", {});
        int created = -1, existing = -1;
        if (selector.isString()) {
            const auto name = selector.toString();
            const auto at = std::find(createNames.begin(), createNames.end(), name);
            created = at != createNames.end() ? (int)(at - createNames.begin()) : -1;
            if (created < 0 && countNamed(name) == 1)
                for (int i = 0; i < (int)project.tracks.size(); ++i)
                    if (project.tracks[(size_t)i].name == name)
                        existing = i;
        } else if (const auto at = selector.getProperty("index", {}); at.isInt() || at.isInt64()) {
            const int n = (int)at;
            created = n >= existingCount() && n < existingCount() + (int)createNames.size() ? n - existingCount() : -1;
            existing = n >= 0 && n < existingCount() ? n : -1;
        }
        Part* part = created >= 0 ? &parts[(size_t)created] : nullptr;
        if (part == nullptr && existing >= 0 && project.tracks[(size_t)existing].midi) {
            for (auto& have : parts)
                if (have.track == existing)
                    part = &have;
            if (part == nullptr) {
                Part added;
                added.track = existing;
                added.name = project.tracks[(size_t)existing].name;
                added.role = project.tracks[(size_t)existing].role;
                parts.push_back(added);
                part = &parts.back();
            }
        }
        if (part == nullptr)
            return; // validation names the bad track
        part->placeOps.push_back(index);
        for (const auto& span : spansOf(ops[index]))
            part->bars.push_back(span);
    }

    int countNamed(const juce::String& name) const {
        return (int)std::count_if(project.tracks.begin(), project.tracks.end(),
                                  [&name](const auto& t) { return t.name == name; });
    }

    // The same name first, then the first track of the same kind, wherever notes share a bar.
    void findTargets() {
        for (auto& part : parts) {
            if (part.bars.empty())
                continue;
            const auto inTheWay = [&](int i) {
                const auto& track = project.tracks[(size_t)i];
                return track.midi && overlaps(part.bars, track.notes);
            };
            if (!part.created) {
                part.target = inTheWay(part.track) ? part.track : -1;
                continue;
            }
            for (int i = 0; i < (int)project.tracks.size() && part.target < 0; ++i)
                if (project.tracks[(size_t)i].name.equalsIgnoreCase(part.name) && inTheWay(i))
                    part.target = i;
            for (int i = 0; i < (int)project.tracks.size() && part.target < 0; ++i)
                if (part.role != Role::unknown && project.tracks[(size_t)i].role == part.role && inTheWay(i))
                    part.target = i;
        }
    }

    std::vector<int> targets() const {
        std::vector<int> found;
        for (const auto& part : parts)
            if (part.target >= 0 && std::find(found.begin(), found.end(), part.target) == found.end())
                found.push_back(part.target);
        return found;
    }

    // True when `op` clears bars of `part`'s target. A plan that both clears "Drums" and builds a new "Drums" had that
    // name numbered in the clear too, so the new track's name stands for the old one.
    bool clearsTargetOf(const juce::var& op, const Part& part, Span& span) const {
        if (opNameOf(op) != "clearRange" || !readSpan(op, "endBeat", false, span) || !overlaps({span}, part.bars))
            return false;
        const auto* named = op.getProperty("tracks", {}).getArray();
        return named == nullptr || named->contains(juce::var(project.tracks[(size_t)part.target].name)) ||
               (part.created && named->contains(juce::var(createNames[(size_t)(&part - parts.data())])));
    }

    std::vector<juce::String> namesOf(const std::vector<int>& tracks) const {
        std::vector<juce::String> names;
        for (const int i : tracks)
            names.push_back(project.tracks[(size_t)i].name);
        return names;
    }

    double songEnd() const {
        double end = request.songBeats;
        if (end <= 0.0)
            for (const auto& part : parts)
                for (const auto& bar : part.bars)
                    end = juce::jmax(end, bar.end);
        return end > 0.0 ? synth::bars::endOfBarsCovering(&project.meter, 0.0, end) : 0.0;
    }
};

// A copy of the plan being written for one choice. Op indexes stay those of the reader's plan until finish().
struct Writer {
    const Reader& in;
    juce::var plan;
    juce::DynamicObject& root;
    juce::Array<juce::var>& ops;
    std::set<int> dropped;
    std::set<juce::uint32> goneModules;
    std::vector<juce::var> clears; // put before the first op that places clips
    std::vector<Copy> copies;
    juce::String whyOff;

    explicit Writer(const Reader& reader)
        : in(reader)
        , plan(juce::JSON::parse(juce::JSON::toString(reader.plan, true)))
        , root(*plan.getDynamicObject())
        , ops(*root.getProperty("timelineOps").getArray()) {}

    void setTrack(const Part& part, const juce::var& selector) {
        for (const int i : part.placeOps)
            ops.getReference(i).getDynamicObject()->setProperty("track", selector);
    }

    // The plan no longer builds this part's track: its op, its sound and what hung on it go.
    void dropTrackOf(const Part& part) {
        const auto index = in.createOps[(size_t)(&part - in.parts.data())];
        dropped.insert(index);
        const auto ids = moduleIdsOf(ops[index]);
        goneModules.insert(ids.begin(), ids.end());
        const juce::var name = in.createNames[(size_t)(&part - in.parts.data())];
        for (int i = 0; i < ops.size(); ++i)
            if (opNameOf(ops[i]) == "clearRange")
                if (auto* named = ops[i].getProperty("tracks", {}).getArray();
                    named != nullptr && named->contains(name)) {
                    named->removeAllInstancesOf(name);
                    if (named->isEmpty())
                        dropped.insert(i);
                }
    }

    juce::var selectorFor(int track) const {
        const auto& name = in.project.tracks[(size_t)track].name;
        if (in.countNamed(name) == 1)
            return name;
        auto* byIndex = new juce::DynamicObject();
        byIndex->setProperty("index", track);
        return juce::var(byIndex);
    }

    // Takes `track` out of every clear the plan itself makes over `bars`; the other tracks stay cleared.
    void keepMusicOf(int track, const std::vector<Span>& bars) {
        const auto& name = in.project.tracks[(size_t)track].name;
        for (int i = 0; i < ops.size(); ++i) {
            Span span;
            if (dropped.count(i) > 0 || opNameOf(ops[i]) != "clearRange" || !readSpan(ops[i], "endBeat", false, span) ||
                !overlaps({span}, bars))
                continue;
            juce::Array<juce::var> left;
            if (const auto* named = ops[i].getProperty("tracks", {}).getArray()) {
                for (const auto& entry : *named)
                    if (entry.toString() != name)
                        left.add(entry);
                if (left.size() == named->size())
                    continue;
            } else {
                for (int t = 0; t < (int)in.project.tracks.size(); ++t)
                    if (const auto& other = in.project.tracks[(size_t)t]; t != track && other.midi) {
                        if (in.countNamed(other.name) > 1)
                            whyOff = "Two tracks are named " + other.name + ". Rename one first";
                        left.add(other.name);
                    }
            }
            if (left.isEmpty())
                dropped.insert(i);
            else
                ops.getReference(i).getDynamicObject()->setProperty("tracks", left);
        }
    }

    void addClear(const std::vector<int>& tracks, const Span& span) {
        auto* clear = new juce::DynamicObject();
        clear->setProperty("op", "clearRange");
        if (!tracks.empty()) {
            juce::Array<juce::var> names;
            for (const auto& name : in.namesOf(tracks))
                names.add(name);
            clear->setProperty("tracks", names);
        }
        clear->setProperty("startBeat", span.start);
        clear->setProperty("endBeat", span.end);
        clears.push_back(juce::var(clear));
    }

    // Selectors by index follow the tracks that are now added or not built; new tracks are named instead.
    void settleIndexes() {
        for (const auto& part : in.parts)
            if (part.created)
                for (const int i : part.placeOps)
                    if (const auto at = ops[i].getProperty("track", {}).getProperty("index", {});
                        !at.isVoid() && (int)at >= in.existingCount())
                        ops.getReference(i).getDynamicObject()->setProperty(
                            "track", in.createNames[(size_t)(&part - in.parts.data())]);
        for (auto& op : ops)
            if (auto* byIndex = op.getProperty("track", {}).getDynamicObject()) {
                const int at = (int)byIndex->getProperty("index");
                const auto before =
                    std::count_if(copies.begin(), copies.end(), [at](const Copy& copy) { return copy.source < at; });
                if (at < in.existingCount())
                    byIndex->setProperty("index", at + (int)before);
            }
    }

    void finish() {
        settleIndexes();
        juce::Array<juce::var> kept;
        bool clearsPlaced = clears.empty();
        for (int i = 0; i < ops.size(); ++i) {
            if (dropped.count(i) > 0)
                continue;
            if (!clearsPlaced && isPlaceOp(ops[i])) {
                for (const auto& clear : clears)
                    kept.add(clear);
                clearsPlaced = true;
            }
            kept.add(ops[i]);
        }
        ops.swapWith(kept);
        if (ops.size() > TimelineOps::kMaxOps && whyOff.isEmpty())
            whyOff = "This plan is too big to clear the old bars as well";
        // Without its track ops a plan with no "mode" would read as one that replaces the whole patch.
        if (std::any_of(in.createOps.begin(), in.createOps.end(), [this](int i) { return dropped.count(i) > 0; }))
            root.setProperty("mode", "merge");
        if (!goneModules.empty())
            dropModules(root, goneModules, in.project.liveModules);
    }
};

struct Variant {
    Option option;
    juce::var plan;
    std::vector<Copy> copies;
};

Variant finished(Writer& writer, Option option) {
    writer.finish();
    if (option.whyOff.isEmpty())
        option.whyOff = writer.whyOff;
    return {std::move(option), writer.plan, std::move(writer.copies)};
}

// A part with no track of the person's to go to says so on a line of its own.
void addFreshTracks(Option& option, const std::vector<juce::String>& fresh) {
    for (const auto& name : fresh) {
        option.lines.push_back({Effect::added, name + " becomes a new track"});
        option.resting.push_back({Effect::added, name + " became a new track"});
    }
}

Variant onNewTracks(const Reader& in) {
    Writer out(in);
    Option option;
    option.label = "New track";
    std::vector<juce::String> names, taken = in.takenNames;
    std::map<int, juce::String> copyNames;
    bool copied = false;
    for (size_t p = 0; p < in.parts.size(); ++p) {
        const auto& part = in.parts[p];
        if (part.created && (in.request.song || part.target >= 0))
            names.push_back(in.createNames[p]);
        if (part.target < 0 || in.request.song)
            continue;
        const auto& target = in.project.tracks[(size_t)part.target];
        out.keepMusicOf(part.target, part.bars);
        if (part.created)
            continue;
        copied = true;
        if (target.cannotCopy.isNotEmpty())
            option.whyOff = target.cannotCopy;
        else if (changesSoundOf(in.plan, target))
            option.whyOff = "This plan also changes the sound of " + target.name + ", so it has to go on that track";
        const auto name = uniqueNameAmong(target.name, taken);
        taken.push_back(name);
        names.push_back(name);
        out.copies.push_back({part.target, name});
        out.setTrack(part, name);
    }
    if ((int)(in.project.tracks.size() + in.createNames.size() + out.copies.size()) > in.project.maxTracks)
        option.whyOff = "There is no room for another track";
    const auto list = nameList(names);
    const bool one = names.size() == 1;
    option.lines = {{Effect::added, (one ? "A second track " : "New tracks ") + list + " will be added" +
                                        (copied && one ? ", with the same sound" : "")}};
    option.resting = {{Effect::added, (one ? "Added as a second track, " : "Added as new tracks: ") + list}};
    return finished(out, std::move(option));
}

// "Clears bars 1-16 on Drums and bars 1-8 on Bass": tracks cleared over the same bars are said together.
juce::String clearedText(const Reader& in, const std::map<int, std::vector<Span>>& cleared) {
    std::vector<std::pair<juce::String, std::vector<int>>> groups;
    for (const auto& [track, bars] : cleared) {
        const auto text = barsText(bars, &in.project.meter);
        auto found = std::find_if(groups.begin(), groups.end(), [&text](const auto& g) { return g.first == text; });
        if (found == groups.end())
            found = groups.insert(groups.end(), std::make_pair(text, std::vector<int>()));
        found->second.push_back(track);
    }
    std::vector<juce::String> said;
    for (const auto& [text, tracks] : groups)
        said.push_back(text + " on " + nameList(in.namesOf(tracks)));
    return nameList(said);
}

juce::String whyLocked(const Reader& in, int track, bool needsName) {
    const auto& info = in.project.tracks[(size_t)track];
    if (info.frozen)
        return info.name + " is frozen. Unfreeze it first";
    if (needsName && in.countNamed(info.name) > 1)
        return "Two tracks are named " + info.name + ". Rename one first";
    return {};
}

Variant inPlaceOfOldSong(const Reader& in) {
    Writer out(in);
    Option option;
    option.label = "Replace";
    const Span song{0.0, in.songEnd()};
    for (size_t t = 0; t < in.project.tracks.size(); ++t)
        if (const auto& track = in.project.tracks[t]; track.midi && track.frozen && overlaps(track.notes, {song}))
            option.whyOff = whyLocked(in, (int)t, false);
    out.addClear({}, song);
    const auto where = barsText({song}, &in.project.meter) + " on your MIDI tracks";
    option.lines = {{Effect::removed, "Clears " + where}, {Effect::added, "Puts the song there"}};
    option.resting = {{Effect::removed, "Cleared " + where}, {Effect::added, "Put the song there"}};
    return finished(out, std::move(option));
}

Variant inPlace(const Reader& in) {
    Writer out(in);
    Option option;
    option.label = "Replace";
    std::map<int, std::vector<Span>> cleared; // the bars that go, by track
    std::vector<juce::String> fresh;
    for (size_t p = 0; p < in.parts.size(); ++p) {
        const auto& part = in.parts[p];
        if (part.target < 0) {
            if (part.created)
                fresh.push_back(in.createNames[p]);
            continue;
        }
        if (const auto why = whyLocked(in, part.target, true); why.isNotEmpty())
            option.whyOff = why;
        auto& bars = cleared[part.target];
        bars.insert(bars.end(), part.bars.begin(), part.bars.end());
        // The plan's own clear of these bars is folded in, so an old part longer than the new one still goes whole.
        for (const auto& op : opsOf(in.plan))
            if (Span span; in.clearsTargetOf(op, part, span))
                bars.push_back(span);
        out.setTrack(part, out.selectorFor(part.target));
        if (part.created)
            out.dropTrackOf(part);
    }
    for (auto& [track, bars] : cleared) {
        bars = wholeBars(bars, &in.project.meter);
        out.keepMusicOf(track, bars); // one clear per run of bars, made below
    }
    std::map<std::pair<double, double>, std::vector<int>> together;
    for (const auto& [track, bars] : cleared)
        for (const auto& run : bars)
            together[{run.start, run.end}].push_back(track);
    for (const auto& [run, tracks] : together)
        out.addClear(tracks, {run.first, run.second});
    const auto text = clearedText(in, cleared);
    option.lines = {{Effect::removed, "Clears " + text}, {Effect::added, "Puts the new part there"}};
    option.resting = {{Effect::removed, "Cleared " + text}, {Effect::added, "Put the new part there"}};
    addFreshTracks(option, fresh);
    return finished(out, std::move(option));
}

// A song puts one part on each track of yours; an edit may put several on the same one.
std::vector<int> mergeTargets(const Reader& in) {
    std::vector<int> targets;
    std::set<int> used;
    for (const auto& part : in.parts)
        targets.push_back(in.request.song ? -1 : part.target);
    if (!in.request.song)
        return targets;
    for (const bool byName : {true, false})
        for (size_t p = 0; p < in.parts.size(); ++p) {
            const auto& part = in.parts[p];
            for (int t = 0; t < (int)in.project.tracks.size() && targets[p] < 0 && part.created; ++t) {
                const auto& track = in.project.tracks[(size_t)t];
                const bool same = byName ? track.name.equalsIgnoreCase(part.name)
                                         : part.role != Role::unknown && part.role == track.role;
                if (same && track.midi && !track.frozen && used.insert(t).second)
                    targets[p] = t;
            }
        }
    return targets;
}

Variant onTopOfYours(const Reader& in) {
    Writer out(in);
    Option option;
    std::vector<int> onto;
    std::vector<juce::String> fresh;
    const auto targets = mergeTargets(in);
    for (size_t p = 0; p < in.parts.size(); ++p) {
        const auto& part = in.parts[p];
        const int target = targets[p];
        if (target < 0) {
            if (part.created)
                fresh.push_back(in.createNames[p]);
            continue;
        }
        if (const auto why = whyLocked(in, target, false); why.isNotEmpty())
            option.whyOff = why;
        if (std::find(onto.begin(), onto.end(), target) == onto.end())
            onto.push_back(target);
        out.keepMusicOf(target, part.bars);
        out.setTrack(part, out.selectorFor(target));
        if (part.created)
            out.dropTrackOf(part);
    }
    const auto names = in.namesOf(onto);
    if (onto.empty())
        option.whyOff = "None of your tracks plays the same kind of part";
    option.label = onto.size() == 1 ? "Merge into " + names[0] : juce::String("Merge into yours");
    option.lines = {{Effect::changed, "New notes play together with yours on " + nameList(names) +
                                          (onto.size() == 1 ? ", with your sound" : ", with your sounds")}};
    option.resting = {{Effect::changed, "Merged into " + nameList(names)}};
    addFreshTracks(option, fresh);
    return finished(out, std::move(option));
}

// The person's words, then a plan that clears those bars itself, then a new track.
Choice startingChoice(const Reader& in) {
    std::vector<TrackInfo> targets;
    for (const int t : in.targets())
        targets.push_back(in.project.tracks[(size_t)t]);
    if (const auto said = choiceFromWords(in.request.words, in.request.song ? in.project.tracks : targets))
        return *said;
    for (const auto& op : opsOf(in.plan))
        for (const auto& part : in.parts)
            if (Span span; part.target >= 0 && in.clearsTargetOf(op, part, span))
                return Choice::replace;
    return Choice::newTrack;
}

} // namespace

juce::String joinedText(const std::vector<Line>& lines) {
    juce::StringArray said;
    for (const auto& line : lines)
        said.add(line.text);
    return said.joinIntoString(". ");
}

Placement placePlan(const juce::var& plan, const Project& project, const Request& request) {
    Placement result;
    result.plan = plan;
    if (plan.getDynamicObject() == nullptr || opsOf(plan).isEmpty())
        return result;
    const Reader in(plan, project, request);
    if (in.numbered)
        result.plan = in.plan;
    if (request.song)
        for (const auto& track : project.tracks)
            result.asks = result.asks || (track.midi && overlaps(track.notes, {Span{0.0, in.songEnd()}}));
    else
        result.asks = !in.targets().empty();
    if (!result.asks)
        return result;

    std::array<Variant, 3> variants{onNewTracks(in), request.song ? inPlaceOfOldSong(in) : inPlace(in),
                                    onTopOfYours(in)};
    for (size_t i = 0; i < variants.size(); ++i)
        result.options[i] = variants[i].option;

    result.choice = request.chosen.value_or(startingChoice(in));
    if (!result.current().available()) {
        // The next sensible one: what leaves the most of the person's music alone comes first.
        const auto next = result.choice == Choice::newTrack ? std::array<Choice, 2>{Choice::merge, Choice::replace}
                          : result.choice == Choice::merge  ? std::array<Choice, 2>{Choice::newTrack, Choice::replace}
                                                            : std::array<Choice, 2>{Choice::newTrack, Choice::merge};
        for (const auto choice : next)
            if (result.option(choice).available()) {
                result.choice = choice;
                break;
            }
    }
    result.plan = variants[(size_t)result.choice].plan;
    result.copies = variants[(size_t)result.choice].copies;
    return result;
}

} // namespace synth::planplace
