// Concern: an edit plan's changes as the rows its card lists: the patch diff (or a replacing patch's modules), the
// custom module and the timeline effects, with the app's notes on the rows they explain.
#include "AI/ModuleRequest.h"
#include "AI/PartNames.h"
#include "AI/PatchDiff.h"
#include "AIIntegrationService.h"
#include "AIIntegrationServiceInternal.h"

#include <algorithm>
#include <map>
#include <set>

namespace synth::projectedit {

void collectPhase(const TimelineOpsResult& applied, const std::vector<int>& originalIndex, juce::StringArray& preview,
                  std::vector<TimelineEffect>& effects) {
    if (applied.previewText.isNotEmpty())
        preview.add(applied.previewText);
    for (auto effect : applied.effects) {
        if (effect.op >= 0 && effect.op < (int)originalIndex.size())
            effect.op = originalIndex[(size_t)effect.op];
        effects.push_back(std::move(effect));
    }
}

namespace {

using Effect = planplace::Effect;
using songsteps::StepKind;

constexpr size_t kMaxRows = 24;

/** A row and what a note can find it by. */
struct Built {
    PlanChangeRow row;
    juce::String module; // node uuid
    juce::String paramId;
    int op = -1;
    bool whole = false; // already a total ("Current patch, 6 modules"): the collapsed list keeps it as it is
};

const juce::AudioProcessorParameterWithID* findParam(const juce::AudioProcessorGraph& graph, const juce::String& uuid,
                                                     const juce::String& paramId) {
    for (auto* node : graph.getNodes()) {
        if (node->getProcessor() == nullptr || AIStateMapper::ensureNodeUuid(node) != uuid)
            continue;
        for (auto* param : node->getProcessor()->getParameters())
            if (auto* withId = dynamic_cast<const juce::AudioProcessorParameterWithID*>(param);
                withId != nullptr && withId->paramID == paramId)
                return withId;
    }
    return nullptr;
}

// "2.0 kHz" / "35%": the parameter's own text for the value, when the value is a number it can render.
juce::String valueText(const juce::AudioProcessorGraph& graph, const PatchChange& change, const juce::var& value,
                       const juce::String& fallback) {
    if (!(value.isDouble() || value.isInt() || value.isInt64()))
        return fallback;
    const auto* param = findParam(graph, change.nodeUuid, change.paramId);
    const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(param);
    if (ranged == nullptr)
        return fallback;
    const auto text = ranged->getText(ranged->convertTo0to1((float)(double)value), 24);
    const auto label = ranged->getLabel();
    return text.isEmpty() ? fallback : (label.isNotEmpty() && !text.endsWith(label) ? text + " " + label : text);
}

// "Filter 1" and "Filter 2" whenever one snapshot holds two nodes of one type, numbered by their order in it the way
// the canvas numbers its cards, so a row names the card it changes even when only one of them changed.
class PartNames {
public:
    explicit PartNames(const juce::var& snapshot) {
        const auto* nodes = snapshot.getProperty("nodes", {}).getArray();
        if (nodes == nullptr)
            return;
        std::vector<std::pair<juce::String, juce::String>> all;
        std::set<juce::String> wanted;
        for (const auto& node : *nodes) {
            const auto uuid = node.getProperty("uuid", {}).toString();
            all.emplace_back(uuid, node.getProperty("displayName", node.getProperty("type", {})).toString());
            wanted.insert(uuid);
        }
        names_ = partnames::numbered(all, wanted);
        for (const auto& [uuid, name] : all)
            names_.emplace(uuid, name);
    }
    juce::String of(const juce::String& uuid, const juce::String& fallback) const {
        const auto found = names_.find(uuid);
        return found != names_.end() ? found->second : fallback;
    }

private:
    std::map<juce::String, juce::String> names_;
};

Built moduleRow(const juce::String& name, const juce::String& uuid, Effect effect) {
    PlanChangeRow row{name,
                      effect == Effect::removed ? "Module" : "New module",
                      {},
                      effect == Effect::removed ? "removed" : "added",
                      StepKind::module};
    row.effect = effect;
    return {row, uuid, {}};
}

Built cableRow(const PatchChange& change, bool modulation, Effect effect) {
    auto ends = change.srcType + " -> " + change.dstType;
    if (modulation && change.destParamName.isNotEmpty())
        ends << " " << change.destParamName;
    PlanChangeRow row{modulation ? "Modulation" : "Cable",
                      ends,
                      {},
                      effect == Effect::removed ? "removed" : "added",
                      modulation ? StepKind::modulation : StepKind::connect};
    row.effect = effect;
    return {row, {}, {}};
}

Built rowFor(const PatchChange& change, const PartNames& before, const PartNames& after,
             const juce::AudioProcessorGraph& graph) {
    using Kind = PatchChange::Kind;
    switch (change.kind) {
    case Kind::NodeAdded:
        return moduleRow(after.of(change.nodeUuid, change.nodeType), change.nodeUuid, Effect::added);
    case Kind::NodeRemoved:
        return moduleRow(before.of(change.nodeUuid, change.nodeType), change.nodeUuid, Effect::removed);
    case Kind::ParamChanged:
        return {{after.of(change.nodeUuid, change.nodeType), change.paramName,
                 valueText(graph, change, change.beforeValue, change.beforeText),
                 valueText(graph, change, change.afterValue, change.afterText), StepKind::settings},
                change.nodeUuid,
                change.paramId};
    case Kind::ConnectionAdded:
        return cableRow(change, false, Effect::added);
    case Kind::ConnectionRemoved:
        return cableRow(change, false, Effect::removed);
    case Kind::ModulationAdded:
        return cableRow(change, true, Effect::added);
    case Kind::ModulationRemoved:
        break;
    }
    return cableRow(change, true, Effect::removed);
}

// "and its 2 cables": what went with a removed module is told on its row, not listed beside it.
std::vector<Built> mergeRows(const RunResult& run, const juce::AudioProcessorGraph& graph) {
    using Kind = PatchChange::Kind;
    const auto changes = computeDiff(run.patchBefore, run.patchAfter);
    const PartNames before(run.patchBefore), after(run.patchAfter);
    std::set<juce::String> removed;
    for (const auto& change : changes)
        if (change.kind == Kind::NodeRemoved)
            removed.insert(change.nodeUuid);
    std::map<juce::String, std::pair<int, int>> lost; // module uuid -> cables, modulations
    std::vector<Built> rows;
    for (const auto& change : changes) {
        const bool cable = change.kind == Kind::ConnectionRemoved;
        if (cable || change.kind == Kind::ModulationRemoved) {
            const auto& owner = removed.count(change.srcUuid) > 0 ? change.srcUuid : change.dstUuid;
            if (removed.count(owner) > 0) {
                ++(cable ? lost[owner].first : lost[owner].second);
                continue;
            }
        }
        rows.push_back(rowFor(change, before, after, graph));
    }
    for (auto& built : rows) {
        const auto found = lost.find(built.module);
        if (built.row.effect != Effect::removed || found == lost.end())
            continue;
        const auto [cables, modulations] = found->second;
        const int count = cables + modulations;
        const juce::String noun = modulations > 0 ? "connection" : "cable";
        built.row.setting = "and its " + (count == 1 ? noun : juce::String(count) + " " + noun + "s");
    }
    return rows;
}

// A replacing patch keeps nothing: one row says what goes, then each new module.
std::vector<Built> replaceRows(const RunResult& run) {
    std::vector<Built> rows;
    const auto old = (int)summarizePatch(run.patchBefore).nodeTypes.size();
    if (old > 0) {
        PlanChangeRow gone{
            "Current patch", juce::String(old) + (old == 1 ? " module" : " modules"), {}, {}, StepKind::module};
        gone.effect = Effect::removed;
        rows.push_back({gone, {}, {}, -1, true});
    }
    for (const auto& type : summarizePatch(run.patchAfter).nodeTypes)
        rows.push_back(moduleRow(type, {}, Effect::added));
    return rows;
}

Built plainRow(const juce::String& part, const juce::String& detail, StepKind kind, Effect effect, int op = -1) {
    PlanChangeRow row{part, detail, {}, {}, kind};
    row.effect = effect;
    return {row, {}, {}, op};
}

// The row for a module the app switched on itself: the diff's own row when it has one, else a new one.
void addTurnedOn(std::vector<Built>& rows, const PlanNote& note, const RunResult& run,
                 const juce::AudioProcessorGraph& graph) {
    auto found = std::find_if(rows.begin(), rows.end(), [&](const Built& built) {
        return built.module == note.module && built.paramId == "bypassed";
    });
    if (found == rows.end()) {
        juce::String name = "Filter";
        for (auto* node : graph.getNodes())
            if (node->getProcessor() != nullptr && AIStateMapper::ensureNodeUuid(node) == note.module)
                name = node->getProcessor()->getName();
        Built built =
            plainRow(PartNames(run.patchAfter).of(note.module, name), {}, StepKind::settings, Effect::changed);
        built.module = note.module;
        built.paramId = "bypassed";
        found = rows.insert(rows.end(), built);
    }
    // Read as the card says it: the module was off and is on.
    found->row.setting = {};
    found->row.before = "Off";
    found->row.after = "On";
    if (found->row.reason.isEmpty())
        found->row.reason = note.text;
}

void addNotes(std::vector<Built>& rows, const RunResult& run, const juce::AudioProcessorGraph& graph) {
    for (const auto& note : run.notes) {
        if (note.turnedOn) {
            addTurnedOn(rows, note, run, graph);
            continue;
        }
        if (note.op < 0 || note.kind == PlanNote::Kind::Skipped)
            continue;
        for (auto& built : rows)
            if (built.op == note.op) {
                built.row.reason += (built.row.reason.isEmpty() ? "" : "\n") + note.text; // one line per note
                break;
            }
    }
}

juce::String nounFor(StepKind kind, int count) {
    const juce::String one = kind == StepKind::module       ? "module"
                             : kind == StepKind::connect    ? "cable"
                             : kind == StepKind::settings   ? "setting"
                             : kind == StepKind::modulation ? "modulation"
                             : kind == StepKind::track      ? "track"
                             : kind == StepKind::pattern    ? "note part"
                             : kind == StepKind::automation ? "automation curve"
                                                            : "section or song setting";
    return juce::String(count) + " " + (count == 1 ? one : one + "s");
}

// Past what a card can list, each group says how much of each kind it holds.
std::vector<PlanChangeRow> collapsed(const std::vector<Built>& rows) {
    std::vector<PlanChangeRow> out;
    std::vector<std::pair<PlanChangeRow, int>> totals;
    for (const auto& built : rows) {
        if (built.whole) {
            out.push_back(built.row);
            continue;
        }
        auto found = std::find_if(totals.begin(), totals.end(), [&](const auto& total) {
            return total.first.kind == built.row.kind && total.first.effect == built.row.effect;
        });
        if (found == totals.end()) {
            PlanChangeRow row;
            row.kind = built.row.kind;
            row.effect = built.row.effect;
            found = totals.insert(totals.end(), {row, 0});
        }
        ++found->second;
    }
    for (auto& [row, count] : totals) {
        row.part = nounFor(row.kind, count);
        out.push_back(row);
    }
    return out;
}

} // namespace

std::vector<PlanChangeRow> buildChangeRows(const RunResult& run, const juce::AudioProcessorGraph& scratch) {
    std::vector<Built> built;
    if (!run.patchBefore.isVoid())
        built = run.merge ? mergeRows(run, scratch) : replaceRows(run);
    if (run.module)
        built.push_back(plainRow(describeModule(*run.module), {}, StepKind::module, Effect::added));
    for (const auto& effect : run.effects)
        built.push_back(plainRow(effect.part, effect.detail, effect.kind, effect.effect, effect.op));
    addNotes(built, run, scratch);
    if (built.size() > kMaxRows)
        return collapsed(built);
    std::vector<PlanChangeRow> rows;
    for (const auto& item : built)
        rows.push_back(item.row);
    return rows;
}

} // namespace synth::projectedit
