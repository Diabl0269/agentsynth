// A merge plan that swaps a track's tail for new effects: the track's own Gate, Parametric EQ and Compressor are not
// the plan's to delete unless the person asked. Documented in
// docs/ai/timeline-ops.md#one-bad-detail-does-not-sink-the-plan.
#include "AIIntegrationServiceInternal.h"

#include <algorithm>
#include <map>

namespace synth::projectedit {

namespace {

struct Cable {
    juce::uint32 src = 0, dst = 0;
    int srcPort = 0, dstPort = 0;
};

bool isStageType(const juce::String& type) { return type == "Gate" || type == "Parametric EQ" || type == "Compressor"; }

juce::String stageWord(const juce::String& type) { return type == "Parametric EQ" ? juce::String("EQ") : type; }

bool asksToRemove(const juce::String& request) {
    const auto words = userWordsOf(request).toLowerCase();
    for (const char* verb : {"remove", "delete", "get rid", "take out", "drop ", "without", "strip out", "replace"})
        if (words.contains(verb))
            return true;
    return false;
}

std::vector<Cable> liveCables(const juce::AudioProcessorGraph& graph) {
    std::vector<Cable> cables;
    for (const auto& c : graph.getConnections())
        cables.push_back(
            {c.source.nodeID.uid, c.destination.nodeID.uid, c.source.channelIndex, c.destination.channelIndex});
    return cables;
}

// The stage ids a plan's "remove" names, with their types.
std::map<juce::uint32, juce::String> removedStages(const juce::var& root, const juce::AudioProcessorGraph& graph) {
    std::map<juce::uint32, juce::String> stages;
    if (const auto* removes = root.getProperty("remove", {}).getArray())
        for (const auto& id : *removes) {
            if (!id.isInt() && !id.isInt64() && !id.isDouble())
                continue;
            const auto uid = static_cast<juce::uint32>(static_cast<juce::int64>(id));
            if (auto* node = graph.getNodeForId(juce::AudioProcessorGraph::NodeID(uid)))
                if (const auto type = AIStateMapper::getFactoryTypeName(node->getProcessor()); isStageType(type))
                    stages[uid] = type;
        }
    return stages;
}

struct Run {
    std::vector<juce::uint32> order; // first stage first
    juce::uint32 after = 0;          // the one node the last stage feeds
};

// The removed stages as one run: each feeds only the next, only the first is fed from outside, the last feeds one node.
std::optional<Run> stageRun(const std::map<juce::uint32, juce::String>& stages, const std::vector<Cable>& cables) {
    auto inRun = [&](juce::uint32 id) { return stages.count(id) != 0; };
    std::vector<juce::uint32> starts;
    for (const auto& [id, type] : stages) {
        const bool fedByStage =
            std::any_of(cables.begin(), cables.end(), [&](const Cable& c) { return c.dst == id && inRun(c.src); });
        if (!fedByStage)
            starts.push_back(id);
    }
    if (starts.size() != 1)
        return std::nullopt;
    Run run;
    run.order.push_back(starts.front());
    for (;;) {
        const auto current = run.order.back();
        std::set<juce::uint32> inside, outside;
        for (const auto& c : cables)
            if (c.src == current)
                (inRun(c.dst) ? inside : outside).insert(c.dst);
        if (inside.empty()) {
            if (outside.size() != 1)
                return std::nullopt;
            run.after = *outside.begin();
            break;
        }
        if (inside.size() != 1 || !outside.empty() || std::count(run.order.begin(), run.order.end(), *inside.begin()))
            return std::nullopt;
        run.order.push_back(*inside.begin());
    }
    if (run.order.size() != stages.size())
        return std::nullopt;
    for (size_t i = 1; i < run.order.size(); ++i) // a later stage is fed by the one before it alone
        for (const auto& c : cables)
            if (c.dst == run.order[i] && c.src != run.order[i - 1])
                return std::nullopt;
    return run;
}

// Points every new cable that ends on `run.after` at the first stage instead, on the channel the last stage fed it
// from. False (and nothing changed) when a cable has no such channel.
bool rewireIntoFirstStage(juce::var& root, const Run& run, const std::vector<Cable>& cables,
                          const juce::AudioProcessorGraph& graph) {
    auto* list = root.getProperty("connections", {}).getArray();
    if (list == nullptr)
        return false;
    std::vector<std::pair<juce::DynamicObject*, int>> edits;
    for (const auto& entry : *list) {
        auto* object = entry.getDynamicObject();
        if (object == nullptr || static_cast<juce::int64>(object->getProperty("dst")) != run.after)
            continue;
        if (graph.getNodeForId(juce::AudioProcessorGraph::NodeID(
                static_cast<juce::uint32>(static_cast<juce::int64>(object->getProperty("src"))))) != nullptr)
            continue; // a live module's own cable into it stays as it is
        const int port = static_cast<int>(object->getProperty("dstPort"));
        const auto fed = std::find_if(cables.begin(), cables.end(), [&](const Cable& c) {
            return c.src == run.order.back() && c.dst == run.after && c.dstPort == port;
        });
        if (fed == cables.end())
            return false;
        edits.emplace_back(object, fed->srcPort);
    }
    if (edits.empty())
        return false;
    for (const auto& [object, port] : edits) {
        object->setProperty("dst", static_cast<juce::int64>(run.order.front()));
        object->setProperty("dstPort", port);
    }
    return true;
}

} // namespace

// The user's own words: the reply-context block a card reply adds in front of them is not part of what was asked.
juce::String userWordsOf(const juce::String& request) {
    static const juce::String kEnd = "[End reply context]\n";
    const int at = request.indexOf(kEnd);
    return at >= 0 ? request.substring(at + kEnd.length()) : request;
}

juce::var keepChannelStages(const juce::var& root, const juce::AudioProcessorGraph& graph, const juce::String& request,
                            std::vector<PlanNote>& notes) {
    if (asksToRemove(request))
        return root;
    const auto stages = removedStages(root, graph);
    if (stages.empty())
        return root;
    const auto cables = liveCables(graph);
    const auto run = stageRun(stages, cables);
    if (!run)
        return root;

    juce::var kept = juce::JSON::parse(juce::JSON::toString(root));
    if (!rewireIntoFirstStage(kept, *run, cables, graph))
        return root;
    auto* removes = kept.getProperty("remove", {}).getArray();
    removes->removeIf([&](const juce::var& id) {
        return stages.count(static_cast<juce::uint32>(static_cast<juce::int64>(id))) != 0;
    });
    if (removes->isEmpty())
        kept.getDynamicObject()->removeProperty("remove");

    juce::StringArray words;
    for (const auto id : run->order)
        words.add(stageWord(stages.at(id)));
    const auto last = words[words.size() - 1];
    words.remove(words.size() - 1);
    const auto names = words.isEmpty() ? last : words.joinIntoString(", ") + " and " + last;
    notes.push_back(
        {PlanNote::Kind::Repaired,
         {},
         "kept the track's " + names + " and put the new effects before " + (run->order.size() == 1 ? "it" : "them")});
    return kept;
}

} // namespace synth::projectedit
