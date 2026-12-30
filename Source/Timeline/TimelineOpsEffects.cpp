// Concern: what each timelineOps op changes, as one card row's worth of words. Read from the op after TimelineOps has
// accepted it, so fields are taken as they are; a row never names a place in beats.
#include "TimelineOpsEffects.h"

#include "AI/SongSteps/SongSteps.h"

#include "InstrumentTrackOpReader.h"
#include "Modules/ModuleBase.h"
#include "TimelineDoc/TimelineDoc.h"
#include "TimelineOps.h"
#include "Transport/BarSpan.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <limits>

namespace synth {

namespace {

using songsteps::StepKind;
using Effect = planplace::Effect;

juce::String countOf(int n, const juce::String& one, const juce::String& many) {
    return juce::String(n) + " " + (n == 1 ? one : many);
}

juce::String barText(const TempoMapData* meter, double beat) {
    return "bar " + juce::String((juce::int64)bars::numberAt(meter, beat));
}

juce::String barsText(const TempoMapData* meter, double start, double end) {
    const auto first = (juce::int64)bars::numberAt(meter, start);
    const auto last = (juce::int64)bars::lastNumber(meter, start, juce::jmax(start, end));
    return first == last ? "bar " + juce::String(first) : "bars " + juce::String(first) + "-" + juce::String(last);
}

juce::String trackName(const juce::var& selector, const TimelineDoc& doc) {
    if (selector.isString())
        return selector.toString();
    const int index = selector.getProperty("index", -1);
    const auto& tracks = doc.getTracks();
    return index >= 0 && index < (int)tracks.size() ? tracks[(size_t)index].name : juce::String("Track");
}

TimelineEffect instrumentTrack(const juce::DynamicObject& op) {
    TimelineEffect out{Effect::added, StepKind::track, op.getProperty("name").toString() + " track", {}};
    InstrumentTrackOpFields fields;
    auto copy = op.clone();
    if (readInstrumentTrackOpFields(*copy, fields).isNotEmpty())
        return out;
    juce::StringArray parts{fields.instrument};
    if (!TimelineOps::instrumentOwnsItsEnvelope(fields.instrument))
        parts.add("envelope");
    for (const auto& insert : fields.inserts)
        parts.add(insert.type);
    out.detail = parts.joinIntoString(", ");
    return out;
}

TimelineEffect placedClips(const juce::DynamicObject& op, const TimelineDoc& doc, const TempoMapData* meter) {
    TimelineEffect out{Effect::added, StepKind::pattern, trackName(op.getProperty("track"), doc), {}};
    const auto* clips = op.getProperty("clips").getArray();
    if (clips == nullptr || clips->isEmpty())
        return out;
    int notes = 0;
    double start = std::numeric_limits<double>::max(), end = 0.0;
    for (const auto& clip : *clips) {
        const double from = clip.getProperty("startBeat", 0.0);
        start = std::min(start, from);
        end = std::max(end, from + (double)clip.getProperty("lengthBeats", 0.0));
        if (const auto* list = clip.getProperty("notes", {}).getArray())
            notes += list->size();
    }
    out.detail = (notes > 0 ? countOf(notes, "note", "notes") : countOf(clips->size(), "clip", "clips")) + ", " +
                 barsText(meter, start, end);
    return out;
}

// "Filter Cutoff", from the node the lane names; the raw ids when the graph has no such node.
juce::String laneTarget(const juce::String& uuid, const juce::String& paramId, const juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes()) {
        auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
        if (module == nullptr || uuid != juce::String(module->getNodeUuid()))
            continue;
        for (auto* parameter : module->getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(parameter);
                withId != nullptr && withId->paramID == paramId)
                return module->getName() + " " + withId->getName(64).toLowerCase();
        return module->getName() + " " + paramId;
    }
    return paramId;
}

TimelineEffect writtenLane(const juce::DynamicObject& op, const TimelineDoc& doc,
                           const juce::AudioProcessorGraph& graph, const TempoMapData* meter) {
    const auto uuid = op.getProperty("nodeUuid").toString();
    const auto paramId = op.getProperty("paramId").toString();
    bool existing = false;
    for (const auto& track : doc.getTracks())
        for (const auto& lane : track.lanes)
            existing = existing || (lane.nodeUuid == uuid && lane.paramId == paramId);
    TimelineEffect out{existing ? Effect::changed : Effect::added, StepKind::automation,
                       laneTarget(uuid, paramId, graph), "automation"};
    const auto* points = op.getProperty("points").getArray();
    if (points == nullptr || points->isEmpty())
        return out;
    double start = std::numeric_limits<double>::max(), end = 0.0;
    for (const auto& point : *points) {
        const double beat = point.getProperty("beat", 0.0);
        start = std::min(start, beat);
        end = std::max(end, beat);
    }
    out.detail << ", " << (start == end ? barText(meter, start) : barsText(meter, start, end));
    return out;
}

TimelineEffect clearedRange(const juce::DynamicObject& op, const TimelineDoc& doc, const TempoMapData* meter) {
    const double start = op.getProperty("startBeat"), end = op.getProperty("endBeat");
    const auto* wanted = op.getProperty("tracks").getArray();
    int clips = 0;
    juce::StringArray names;
    for (const auto& track : doc.getTracks()) {
        if (track.kind != TrackKind::Midi || (wanted != nullptr && !wanted->contains(juce::var(track.name))))
            continue;
        names.add(track.name);
        for (const auto& clip : track.clips)
            if (clip.startBeat < end && clip.startBeat + clip.lengthBeats > start)
                ++clips;
    }
    return {Effect::removed, StepKind::pattern, countOf(clips, "clip", "clips"),
            barsText(meter, start, end) + " on " + names.joinIntoString(", ")};
}

} // namespace

TimelineEffect timelineEffectOf(const juce::DynamicObject& op, const TimelineDoc& doc,
                                const juce::AudioProcessorGraph& graph, const TempoMapData* meter) {
    const auto name = op.getProperty("op").toString();
    const auto label = op.getProperty("name").toString();
    if (name == "addTrack")
        return {Effect::added, StepKind::track, label,
                op.getProperty("kind").toString() == "automation" ? "automation track" : "MIDI track"};
    if (name == "addInstrumentTrack")
        return instrumentTrack(op);
    if (name == "placeClips")
        return placedClips(op, doc, meter);
    if (name == "placeMidiClip")
        return {Effect::added, StepKind::pattern, trackName(op.getProperty("track"), doc),
                "MIDI file at " + barText(meter, op.getProperty("startBeat"))};
    if (name == "writeLane")
        return writtenLane(op, doc, graph, meter);
    if (name == "clearRange")
        return clearedRange(op, doc, meter);
    if (name == "setTempo")
        return {Effect::changed, StepKind::sections, "Tempo", {}};
    if (name == "setSongKey")
        return {Effect::changed, StepKind::sections, "Song key", {}};
    if (name == "addMarker")
        return {Effect::added, StepKind::sections, label, "marker at " + barText(meter, op.getProperty("beat"))};
    if (name == "makeSection")
        return {Effect::added, StepKind::sections, label,
                "section, " + barsText(meter, op.getProperty("startBeat"), op.getProperty("endBeat"))};
    return {Effect::added, StepKind::sections, label, "section at " + barText(meter, op.getProperty("beat"))};
}

void finishTimelineEffect(TimelineEffect& effect, const juce::String& opName, const juce::String& phrase) {
    if (opName == "setTempo" || opName == "setSongKey")
        effect.detail = phrase.fromFirstOccurrenceOf(" to ", false, false);
}

} // namespace synth
