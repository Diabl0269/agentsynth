// A project whose macros have no snapshots: what it saves and what it renders carry no trace of the feature. The two
// hashes are printed (the text without the ids the load mints), so a build can be compared with an older one; they are
// not asserted, float output differs by platform.
#include "../../UniqueTempDir.h"
#include "MacroSet.h"
#include "ProjectBundle.h"
#include "SnapshotTestRig.h"
#include <bit>
#include <cstdint>
#include <iostream>

namespace {

// Oscillator -> Filter -> Distortion (snapshots of its own, an LFO on their ring) -> out, the first two in a macro.
juce::var project() {
    return juce::JSON::parse(R"({"nodes": [
        {"id": 1, "type": "Audio Output", "uuid": "absent-out", "position": {"x": 900, "y": 100}},
        {"id": 2, "type": "Oscillator", "uuid": "absent-osc", "position": {"x": 0, "y": 100}},
        {"id": 3, "type": "Filter", "uuid": "absent-filter", "position": {"x": 300, "y": 100},
            "params": {"cutoff": 900.0, "resonance": 0.4}},
        {"id": 4, "type": "Distortion", "uuid": "absent-dist", "position": {"x": 600, "y": 100}, "snapshots": {
            "version": 1, "keptOut": [], "items": [
            {"name": "A", "position": [0.0, 0.5, 0.5], "values": {"drive": 0.1, "mix": 0.2}},
            {"name": "B", "position": [1.0, 0.5, 0.5], "values": {"drive": 0.9, "mix": 1.0}}]}},
        {"id": 5, "type": "LFO", "uuid": "absent-lfo", "position": {"x": 300, "y": 500},
            "params": {"mode": false, "rateHz": 3.0}}],
        "connections": [{"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0}, {"src": 3, "srcPort": 0, "dst": 4, "dstPort": 0},
            {"src": 4, "srcPort": 0, "dst": 1, "dstPort": 0}],
        "modulations": [{"source": 5, "sourcePort": 0, "dest": 4, "destPort": 6, "amount": 0.4}]})");
}

synth::MacroSet macrosOf() {
    synth::Macro macro;
    macro.id = "absent-macro";
    macro.name = "Tone";
    macro.collapsed = true;
    macro.bounds = {300, 100, 240, 120};
    macro.members = {"absent-osc", "absent-filter"};
    synth::MacroSet macros;
    macros.add(macro);
    return macros;
}

std::uint64_t hashed(std::uint64_t hash, std::uint32_t word) { return (hash ^ word) * 1099511628211ull; }
constexpr std::uint64_t kHashStart = 1469598103934665603ull;

} // namespace

TEST(MacroSnapshotsAbsentTest, AProjectWithoutThemSavesAndRendersWithoutATrace) {
    snapshot_test::Rig rig(project());
    for (auto* node : rig.engine.getGraph().getNodes()) // the attenuverter's id is a new one in every load
        if (!node->properties["uuid"].toString().startsWith("absent-"))
            node->properties.set("uuid", "minted");
    const auto folder = synth::test::makeUniqueTempDir("macro_snapshots_absent");
    const auto bundle = folder.getChildFile("project.agsproj");
    synth::PatchDocument document;
    ASSERT_TRUE(synth::ProjectBundle::save(bundle, rig.engine.getGraph(), synth::TimelineDoc(), document, macrosOf(),
                                           synth::MidiRemoteProjectDoc())
                    .ok);
    const auto text = bundle.getChildFile(synth::ProjectBundle::kProjectFileName).loadFileAsString();
    folder.deleteRecursively();
    EXPECT_FALSE(text.contains("Macro Snapshots"));
    EXPECT_FALSE(text.contains("snapshotNode"));
    auto textHash = kHashStart;
    for (const auto* c = text.toRawUTF8(); *c != 0; ++c)
        textHash = hashed(textHash, (std::uint32_t)(unsigned char)*c);

    auto audioHash = kHashStart;
    float peak = 0.0f;
    for (int k = 0; k < 400; ++k) {
        const auto audio = rig.driver->renderBlocks(1);
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < audio.getNumSamples(); ++i) {
                audioHash = hashed(audioHash, std::bit_cast<std::uint32_t>(audio.getSample(channel, i)));
                peak = std::max(peak, std::abs(audio.getSample(channel, i)));
            }
    }
    EXPECT_GT(peak, 0.01f);
    std::cout << "[ saved    ] " << textHash << " (" << text.length() << " characters)\n[ rendered ] " << audioHash
              << std::endl;
}
