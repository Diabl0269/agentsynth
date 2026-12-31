// FakeEqListProject.h -- rows for the EQ list with real EQ modules and no window: it writes down what the list asks
// for.
#pragma once

#include "AI/AIStateMapper/AIStateMapper.h"
#include "UI/ModuleViews/AllEqs/AllEqsTrackList.h"
#include "UI/ModuleViews/AllEqs/EqEditPopover.h"
#include <map>

namespace synth::test {

struct FakeEqListProject : synth::ui::EqTrackListHost {
    juce::AudioProcessorGraph graph;
    std::map<juce::String, juce::AudioProcessorGraph::Node::Ptr> nodes;
    synth::ui::EqDirectory rows;
    juce::String edited;
    std::vector<juce::String> calls;

    synth::ui::EqDirectoryRow& add(const juce::String& name, synth::ui::EqDirectoryRow::Kind kind,
                                   std::vector<juce::String> eqs) {
        using Kind = synth::ui::EqDirectoryRow::Kind;
        synth::ui::EqDirectoryRow row;
        row.kind = kind;
        row.key = row.name = row.channel = name;
        if (kind != Kind::Folder && kind != Kind::Unlisted && kind != Kind::UnlistedTitle)
            row.strip = name;
        row.eqs = eqs;
        for (const auto& eq : eqs)
            if (nodes[eq] == nullptr)
                nodes[eq] = graph.addNode(synth::AIStateMapper::createModule("Parametric EQ"));
        rows.rows.push_back(row);
        return rows.rows.back();
    }
    synth::ui::EqDirectory directory() override { return rows; }
    juce::AudioProcessorGraph::Node::Ptr eqNode(const juce::String& eq) override { return nodes[eq]; }
    juce::String editedEq() override { return edited; }
    void editEq(const juce::String& eq) override { calls.push_back("edit " + eq); }
    void addEq(const juce::String& strip) override { calls.push_back("add " + strip); }
    void toggleEq(const juce::String& eq) override { calls.push_back("power " + eq); }
};

/** The Edit menu of the line above the curve, with more rows than a theme sweep needs and one marked current. */
inline std::unique_ptr<synth::ui::EqEditPopover> makeEqEditPopover() {
    std::vector<synth::ui::EqEditPopover::Entry> entries;
    for (const auto* name : {"Kick", "Vocal", "Bass"})
        entries.push_back({name, name, juce::Colours::orange, nullptr, juce::String(name) == "Vocal"});
    return std::make_unique<synth::ui::EqEditPopover>(std::move(entries), [](const juce::String&) {});
}

} // namespace synth::test
