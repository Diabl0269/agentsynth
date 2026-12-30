// EqDirectory.cpp -- building the EQ list's rows from the mixer's columns and the timeline's folders.
#include "EqDirectory.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ModuleBase.h"
#include "Timeline/TrackFolderNesting.h"
#include "UI/Layout/SearchMatch.h"
#include "UI/Mixer/MixerInsertList/MixerChainAdd.h"
#include <algorithm>
#include <map>
#include <set>

namespace synth::ui {

namespace {
class DirectoryBuilder {
    using Row = EqDirectoryRow;
    using NodeID = juce::AudioProcessorGraph::NodeID;
    using Columns = std::vector<const synth::MixerColumn*>;

public:
    DirectoryBuilder(juce::AudioProcessorGraph& graph, const synth::TimelineDoc& doc, const synth::MacroSet& macros)
        : graph_(graph)
        , doc_(doc)
        , mixer_(synth::buildMixerSnapshot(graph, doc, macros)) {}

    EqDirectory build() {
        using ColumnKind = synth::MixerColumn::Kind;
        addTracks();
        for (const auto kind : {ColumnKind::Strip, ColumnKind::Bus, ColumnKind::Master})
            for (const auto& column : mixer_.columns)
                if (column.kind == kind && placed_.count(column.uuid) == 0)
                    addColumn(column, 0);
        addUnlisted();
        return std::move(result_);
    }

private:
    juce::String eqUuid(NodeID id) const {
        const auto* node = graph_.getNodeForId(id);
        const auto* module = node != nullptr ? dynamic_cast<const ModuleBase*>(node->getProcessor()) : nullptr;
        return module != nullptr && module->getModuleType() == ModuleType::ParametricEQ
                   ? node->properties["uuid"].toString()
                   : juce::String();
    }

    // A channel sits at its first track.
    Columns columnsOf(synth::TrackId track) const {
        Columns found;
        for (const auto& column : mixer_.columns)
            if (column.kind == synth::MixerColumn::Kind::Strip && !column.feedingTracks.empty() &&
                column.feedingTracks.front() == track)
                found.push_back(&column);
        return found;
    }

    void addTracks() {
        const auto& tracks = doc_.getTracks();
        for (const auto& track : tracks) {
            if (track.kind == synth::TrackKind::Folder)
                addFolder(track);
            else
                for (const auto* column : columnsOf(track.id))
                    addColumn(*column, synth::folderDepthOf(tracks, track));
        }
    }

    // A folder with no channel anywhere in it has no row.
    void addFolder(const synth::Track& folder) {
        const auto& tracks = doc_.getTracks();
        int direct = 0;
        bool holdsAny = false;
        for (const auto& track : tracks) {
            if (!synth::isInsideFolder(tracks, track, folder.id))
                continue;
            const int count = (int)columnsOf(track.id).size();
            holdsAny |= count > 0;
            if (track.folder == folder.id)
                direct += count;
        }
        if (!holdsAny)
            return;
        Row row;
        row.kind = Row::Kind::Folder;
        row.key = "folder:" + juce::String((juce::int64)folder.id.value);
        row.name = row.channel = folder.name;
        row.colour = juce::Colour(folder.colourArgb);
        row.depth = synth::folderDepthOf(tracks, folder);
        row.trackCount = direct;
        result_.rows.push_back(std::move(row));
    }

    void addColumn(const synth::MixerColumn& column, int depth) {
        if (column.uuid.isEmpty())
            return;
        placed_.insert(column.uuid);
        Row row;
        row.kind = column.kind == synth::MixerColumn::Kind::Bus      ? Row::Kind::Bus
                   : column.kind == synth::MixerColumn::Kind::Master ? Row::Kind::Master
                                                                     : Row::Kind::Track;
        row.key = row.strip = column.uuid;
        row.name = row.channel = column.name;
        row.colour = column.colour;
        row.depth = depth;
        const auto take = [this, &row](NodeID id) {
            // An EQ two channels share belongs to the first of them.
            if (const auto uuid = eqUuid(id); uuid.isNotEmpty() && listedEqs_.insert(uuid).second)
                row.eqs.push_back(uuid);
        };
        for (const auto& entry : column.inserts)
            if (entry.kind == synth::MixerInsertEntry::Kind::Module)
                take(entry.nodeId);
        for (const auto& entry : column.dangling)
            take(entry.nodeId);
        row.takesEq = row.eqs.empty() && addAtEnd(&graph_, chainOf(column)).has_value();
        result_.rows.push_back(row);
        if (row.eqs.size() > 1)
            addChildren(row);
    }

    void addChildren(const Row& parent) {
        for (size_t i = 0; i < parent.eqs.size(); ++i) {
            Row child = parent;
            child.kind = Row::Kind::EqChild;
            child.key = parent.eqs[i];
            child.name = "EQ " + juce::String((int)i + 1);
            child.eqs = {parent.eqs[i]};
            child.depth = parent.depth + 1;
            result_.rows.push_back(std::move(child));
        }
    }

    void addUnlisted() {
        std::vector<Row> found;
        for (auto* node : graph_.getNodes()) {
            const auto uuid = eqUuid(node->nodeID);
            if (uuid.isEmpty() || !listedEqs_.insert(uuid).second)
                continue;
            Row row;
            row.kind = Row::Kind::Unlisted;
            row.key = uuid;
            row.eqs = {uuid};
            const auto given = node->properties["displayName"].toString();
            row.name = row.channel = given.isNotEmpty() ? given : node->getProcessor()->getName();
            found.push_back(std::move(row));
        }
        if (found.empty())
            return;
        Row title;
        title.kind = Row::Kind::UnlistedTitle;
        title.key = "unlisted";
        title.name = title.channel = "Not in the mixer";
        result_.rows.push_back(std::move(title));
        result_.rows.insert(result_.rows.end(), found.begin(), found.end());
    }

    juce::AudioProcessorGraph& graph_;
    const synth::TimelineDoc& doc_;
    const synth::MixerSnapshot mixer_;
    EqDirectory result_;
    std::set<juce::String> placed_;    // strip uuids
    std::set<juce::String> listedEqs_; // node uuids
};
} // namespace

juce::String EqDirectoryRow::fullName() const {
    return kind == Kind::EqChild ? channel + juce::String::fromUTF8(" \xC2\xB7 ") + name : name;
}

const EqDirectoryRow* EqDirectory::rowOfEq(const juce::String& eq) const {
    if (eq.isNotEmpty())
        for (const auto& row : rows)
            if (row.eq() == eq)
                return &row;
    return nullptr;
}

std::vector<juce::String> EqDirectory::eqs() const {
    std::vector<juce::String> all;
    for (const auto& row : rows)
        if (const auto eq = row.eq(); eq.isNotEmpty())
            all.push_back(eq);
    return all;
}

juce::String EqDirectory::step(const juce::String& eq, int delta) const {
    const auto all = eqs();
    if (all.empty())
        return {};
    const auto held = std::find(all.begin(), all.end(), eq);
    if (held == all.end())
        return delta > 0 ? all.front() : all.back();
    const auto at = (int)(held - all.begin()) + delta;
    return at >= 0 && at < (int)all.size() ? all[(size_t)at] : juce::String();
}

juce::String EqDirectory::neighbourOf(const juce::String& gone,
                                      const std::function<bool(const juce::String&)>& exists) const {
    const auto all = eqs();
    const auto held = std::find(all.begin(), all.end(), gone);
    const auto next = std::find_if(held == all.end() ? all.begin() : held + 1, all.end(), exists);
    if (next != all.end())
        return *next;
    for (auto at = held; at != all.begin();)
        if (exists(*--at))
            return *at;
    return {};
}

std::vector<EqDirectoryRow> EqDirectory::matching(const juce::String& text) const {
    const auto wanted = text.trim();
    if (wanted.isEmpty())
        return rows;
    std::vector<EqDirectoryRow> found;
    for (auto row : rows) {
        if (row.kind == EqDirectoryRow::Kind::UnlistedTitle || !searchMatches(row.channel, wanted))
            continue;
        row.depth = 0;
        found.push_back(std::move(row));
    }
    return found;
}

EqDirectory buildEqDirectory(juce::AudioProcessorGraph& graph, const synth::TimelineDoc& doc,
                             const synth::MacroSet& macros) {
    return DirectoryBuilder(graph, doc, macros).build();
}

} // namespace synth::ui
