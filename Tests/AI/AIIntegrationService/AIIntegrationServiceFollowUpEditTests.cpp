// A follow-up on a track the assistant built: the request reaches the model with that track's real module ids, a
// merge that puts effects in front of the track's channel stages keeps those stages, and the chain still ends on the
// Channel Strip. The setup is a new project holding the track "TB303 Lead" an edit plan built.
#include "../../Mixer/ChannelFlow/ChannelFlowTestFixture.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "UI/Assistant/AIChatComponent/CardReplyContext.h"

#include <algorithm>
#include <map>
#include <set>

namespace {

using synth::AIIntegrationService;

const juce::String kTb303Plan = juce::String(
    R"PLAN({
  "nodes": [],
  "connections": [],
  "mode": "merge",
  "modulations": [
    {
      "source": 3,
      "dest": 2,
      "amount": 0.6,
      "destParam": "cutoff"
    }
  ],
  "timelineOps": [
    {
      "op": "addInstrumentTrack",
      "name": "TB303 Lead",
      "instrument": "Oscillator",
      "instrumentId": 1,
      "instrumentParams": {
        "waveform": "Saw",
        "level": 0.3
      },
      "inserts": [
        {
          "type": "Filter",
          "id": 2,
          "params": {
            "filterType": "LPF24",
            "cutoff": 500,
            "resonance": 0.65
          }
        }
      ],
      "envelope": {
        "id": 3,
        "params": {
          "attack": 0.002,
          "decay": 0.2,
          "sustain": 0.1,
          "release": 0.1
        }
      }
    },
    {
      "op": "placeClips",
      "track": "TB303 Lead",
      "clips": [
        {
          "startBeat": 0,
          "lengthBeats": 4,
          "name": "303 line",
          "notes": [
            {
              "startBeat": 0,
              "lengthBeats": 0.25,
              "pitch": 45,
              "velocity": 110
            },
            {
              "startBeat": 0.5,
              "lengthBeats": 0.25,
              "pitch": 45,
              "velocity": 70
            },
            {
              "startBeat": 0.75,
              "lengthBeats": 0.25,
              "pitch": 57,
              "velocity": 100
            },
            {
              "startBeat": 1,
              "lengthBeats": 0.25,
              "pitch": 48,
              "velocity": 90
            },
            {
              "startBeat": 1.25,
              "lengthBeats": 0.25,
              "pitch": 45,
              "velocity": 75
            },
            {
              "startBeat": 1.5,
              "lengthBeats": 0.5,
              "pitch": 52,
              "velocity": 105
            },
            {
              "startBeat": 2.25,
              "lengthBeats": 0.25,
              "pitch": 45,
              "velocity": 70
            },
            {
              "startBeat": 2.5,
              "lengthBeats": 0.25,
              "pitch": 43,
              "velocity": 90
            },
            {
              "startBeat": 2.75,
              "lengthBeats": 0.25,
              "pitch": 45,
              "velocity": 110
            },
            {
              "startBeat": 3,
              "lengthBeats": 0.25,
              "pitch": 48,
              "velocity": 80
            },
            {
              "startBeat": 3.5,
              "lengthBeats": 0.25,
              "pitch": 52,
              "velocity": 95
            },
            {
              "startBeat": 3.75,
              "lengthBeats": 0.25,
              "pitch": 57,
              "velocity": 115
            }
          ]
        }
      ]
    },
    {
      "op": "writeLane",
      "paramId": "cutoff",
      "points": [
        {
          "beat": 0,
          "value": 300,
          "curve": 1
        },
        {
          "beat": 2,
          "value": 1400,
          "curve": 1
        },
        {
          "beat": 4,
          "value": 400,
          "curve": 0
        }
      ],
      "nodeId": 2
    }
  ]
})PLAN");

// The text the chat sends for a reply on the card that built the track.
juce::String replyOnCard(const juce::String& userText) {
    synth::cardreply::Quote quote;
    quote.title = juce::String::fromUTF8("Edit plan \xc2\xb7 1 change");
    quote.detail = "TB303 Lead added";
    quote.tracks.add("TB303 Lead");
    return synth::cardreply::build(quote, userText);
}

juce::uint32 uidOfType(juce::AudioProcessorGraph& graph, const juce::String& type, int nth = 0) {
    int seen = 0;
    for (auto* node : graph.getNodes())
        if (synth::AIStateMapper::getFactoryTypeName(node->getProcessor()) == type && seen++ == nth)
            return node->nodeID.uid;
    return 0;
}

bool reaches(juce::AudioProcessorGraph& graph, juce::uint32 from, juce::uint32 to) {
    std::set<juce::uint32> seen{from};
    std::vector<juce::uint32> todo{from};
    while (!todo.empty()) {
        const auto at = todo.back();
        todo.pop_back();
        if (at == to)
            return true;
        for (const auto& c : graph.getConnections())
            if (c.source.nodeID.uid == at && seen.insert(c.destination.nodeID.uid).second)
                todo.push_back(c.destination.nodeID.uid);
    }
    return false;
}

bool connected(juce::AudioProcessorGraph& graph, juce::uint32 from, juce::uint32 to) {
    for (const auto& c : graph.getConnections())
        if (c.source.nodeID.uid == from && c.destination.nodeID.uid == to)
            return true;
    return false;
}

std::vector<juce::AudioProcessorGraph::Connection> cablesFrom(juce::AudioProcessorGraph& graph, juce::uint32 id) {
    std::vector<juce::AudioProcessorGraph::Connection> out;
    for (const auto& c : graph.getConnections())
        if (c.source.nodeID.uid == id)
            out.push_back(c);
    return out;
}

bool bodyHasNode(const juce::var& body, juce::uint32 id) {
    if (const auto* nodes = body["currentPatch"].getProperty("nodes", {}).getArray())
        for (const auto& n : *nodes)
            if (static_cast<juce::int64>(n.getProperty("id", -1)) == id)
                return true;
    return false;
}

// `fromId` -> `type` -> what `fromId` fed, with the channels the existing cable(s) used.
juce::String insertAfter(juce::AudioProcessorGraph& graph, juce::uint32 fromId, const juce::String& type,
                         const juce::String& params, int newId) {
    std::vector<juce::AudioProcessorGraph::Connection> out;
    for (const auto& c : graph.getConnections())
        if (c.source.nodeID.uid == fromId)
            out.push_back(c);
    std::sort(out.begin(), out.end(),
              [](const auto& a, const auto& b) { return a.source.channelIndex < b.source.channelIndex; });
    juce::String cables;
    for (size_t i = 0; i < out.size() && i < 2; ++i) {
        const auto port = juce::String((int)i);
        const auto at = juce::String(newId);
        cables += (i ? ", " : "") + juce::String("{\"src\": ") + juce::String((int)fromId) +
                  ", \"srcPort\": " + juce::String(out[i].source.channelIndex) + ", \"dst\": " + at +
                  ", \"dstPort\": " + port + "}, {\"src\": " + at + ", \"srcPort\": " + port +
                  ", \"dst\": " + juce::String((int)out[i].destination.nodeID.uid) +
                  ", \"dstPort\": " + juce::String(out[i].destination.channelIndex) + "}";
    }
    return "{\"mode\": \"merge\", \"nodes\": [{\"id\": " + juce::String(newId) + ", \"type\": \"" + type +
           "\", \"params\": " + params + "}], \"connections\": [" + cables + "]}";
}

// One project with the TB303 track built from the plan, optionally with a second track next to it.
struct Rig {
    explicit Rig(bool secondTrack)
        : mc(std::make_unique<MockProviderCFT>()) {
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
        mc.newPatchForTest();
        const auto built = mc.getAiService().applyProjectEdit(juce::JSON::parse(kTb303Plan));
        EXPECT_TRUE(built.ok) << built.message;
        auto& graph = mc.getAudioEngine().getGraph();
        filter = uidOfType(graph, "Filter");
        strip = uidOfType(graph, "Channel Strip");
        if (secondTrack)
            mc.getTimelinePanel().applyAddTrackMenuChoice(
                synth::ui::TimelinePanelComponent::kAddInstrumentOscillatorMenuId);
    }
    juce::AudioProcessorGraph& graph() { return mc.getAudioEngine().getGraph(); }
    AIIntegrationService& service() { return mc.getAiService(); }

    MainComponent mc;
    juce::uint32 filter = 0, strip = 0;
};

} // namespace

// Regression test for FRO2810: a follow-up on the track the assistant built reached the model with the track
// collapsed, so it guessed module ids and the plan was refused.
TEST_F(ChannelFlowTest, AReplyOnTheTrackCardShowsThatTrackWithItsModuleIds) {
    for (const char* ask : {"add reverb", "add delay", "make it darker"}) {
        Rig rig(false);
        auto& svc = rig.service();
        const auto body = svc.buildProjectRequestBody(replyOnCard(ask));
        EXPECT_FALSE(svc.lastContextWasCollapsed()) << ask;
        EXPECT_TRUE(bodyHasNode(body, rig.filter)) << ask;
        EXPECT_TRUE(bodyHasNode(body, rig.strip)) << ask;

        const juce::String plan =
            juce::String(ask) == "make it darker"
                ? "{\"mode\": \"merge\", \"nodes\": [{\"id\": " + juce::String((int)rig.filter) +
                      ", \"type\": \"Filter\", \"params\": {\"cutoff\": 300}}], \"connections\": []}"
                : insertAfter(rig.graph(), rig.filter, juce::String(ask) == "add delay" ? "Delay" : "Reverb",
                              "{\"mix\": 0.25}", 900);
        const auto before = rig.graph().getNodes().size();
        const auto oldCables = cablesFrom(rig.graph(), rig.filter);
        std::set<juce::uint32> ids;
        for (auto* node : rig.graph().getNodes())
            ids.insert(node->nodeID.uid);
        const auto preview = svc.previewProjectEdit(juce::JSON::parse(plan));
        ASSERT_TRUE(preview.ok) << ask << ": " << preview.message;
        const auto applied = svc.applyProjectEdit(juce::JSON::parse(plan));
        ASSERT_TRUE(applied.ok) << ask << ": " << applied.message;
        for (const auto id : ids)
            EXPECT_NE(rig.graph().getNodeForId(juce::AudioProcessorGraph::NodeID(id)), nullptr)
                << ask << ": module " << id << " was removed";
        EXPECT_GE(rig.graph().getNodes().size(), before) << ask;
        for (const auto& cable : oldCables) {
            const bool effect = juce::String(ask) != "make it darker";
            EXPECT_EQ(rig.graph().isConnected(cable), !effect) << ask << ": the cable the effect sits on";
        }
        if (juce::String(ask) != "make it darker") {
            rig.mc.simulateUndoClick();
            for (const auto& cable : oldCables)
                EXPECT_TRUE(rig.graph().isConnected(cable)) << ask << ": undo restores the cable";
        }
    }
}

// Regression test for FRO2810: with a second track in the project, the reply names the first and expands only it.
TEST_F(ChannelFlowTest, AReplyExpandsTheTrackItNamesWhileAPlainRequestStillCollapsesBoth) {
    Rig rig(true);
    auto& svc = rig.service();
    const auto otherFilter = uidOfType(rig.graph(), "Filter", 1);
    ASSERT_NE(otherFilter, 0u);

    const auto reply = svc.buildProjectRequestBody(replyOnCard("add reverb"));
    EXPECT_TRUE(svc.lastContextWasCollapsed()) << "the other track stays collapsed";
    EXPECT_TRUE(bodyHasNode(reply, rig.filter));
    EXPECT_TRUE(bodyHasNode(reply, rig.strip));
    EXPECT_FALSE(bodyHasNode(reply, otherFilter));

    const auto plain = svc.buildProjectRequestBody("add reverb");
    EXPECT_TRUE(svc.lastContextWasCollapsed());
    EXPECT_FALSE(bodyHasNode(plain, rig.filter));
    EXPECT_FALSE(bodyHasNode(plain, otherFilter));
}

// Regression test for FRO2810: a merge that removed the track's Gate, EQ and Compressor to put effects before the
// Channel Strip deleted the track's own stages.
TEST_F(ChannelFlowTest, AMergeThatRemovesTheChannelStagesKeepsThemAndPutsTheEffectsBeforeThem) {
    Rig rig(false);
    auto& graph = rig.graph();
    const auto gate = uidOfType(graph, "Gate");
    const auto eq = uidOfType(graph, "Parametric EQ");
    const auto comp = uidOfType(graph, "Compressor");
    ASSERT_NE(gate, 0u);
    ASSERT_NE(eq, 0u);
    ASSERT_NE(comp, 0u);

    std::vector<juce::AudioProcessorGraph::Connection> intoStrip;
    for (const auto& c : graph.getConnections())
        if (c.destination.nodeID.uid == rig.strip && c.source.nodeID.uid == comp)
            intoStrip.push_back(c);
    ASSERT_EQ(intoStrip.size(), 2u);
    std::sort(intoStrip.begin(), intoStrip.end(),
              [](const auto& a, const auto& b) { return a.source.channelIndex < b.source.channelIndex; });
    const auto n = [](juce::uint32 id) { return juce::String((int)id); };
    const juce::String plan =
        "{\"mode\": \"merge\", \"nodes\": [{\"id\": 900, \"type\": \"Delay\"}, {\"id\": "
        "901, \"type\": \"Reverb\"}], \"connections\": [{\"src\": " +
        n(rig.filter) +
        ", \"srcPort\": 0, \"dst\": 900, \"dstPort\": 0}, {\"src\": 900, \"srcPort\": 0, \"dst\": 901, "
        "\"dstPort\": 0}, {\"src\": 901, \"srcPort\": 0, \"dst\": " +
        n(rig.strip) + ", \"dstPort\": " + juce::String(intoStrip[0].destination.channelIndex) +
        "}, {\"src\": 901, \"srcPort\": 1, \"dst\": " + n(rig.strip) +
        ", \"dstPort\": " + juce::String(intoStrip[1].destination.channelIndex) + "}], \"remove\": [" + n(gate) + ", " +
        n(eq) + ", " + n(comp) + "]}";

    auto& svc = rig.service();
    const auto preview = svc.previewProjectEdit(juce::JSON::parse(plan));
    ASSERT_TRUE(preview.ok) << preview.message;
    const bool noted = std::any_of(preview.notes.begin(), preview.notes.end(), [](const auto& note) {
        return note.contains("kept the track's Gate, EQ and Compressor");
    });
    EXPECT_TRUE(noted) << preview.notes.joinIntoString(" | ");

    const auto applied = svc.applyProjectEdit(juce::JSON::parse(plan));
    ASSERT_TRUE(applied.ok) << applied.message;
    for (const auto id : {gate, eq, comp})
        EXPECT_NE(graph.getNodeForId(juce::AudioProcessorGraph::NodeID(id)), nullptr);
    const auto delay = uidOfType(graph, "Delay");
    const auto reverb = uidOfType(graph, "Reverb");
    ASSERT_NE(delay, 0u);
    ASSERT_NE(reverb, 0u);
    EXPECT_TRUE(connected(graph, reverb, gate)) << "the new effects feed the first kept stage";
    EXPECT_TRUE(connected(graph, gate, eq));
    EXPECT_TRUE(connected(graph, eq, comp));
    EXPECT_TRUE(connected(graph, comp, rig.strip));
    EXPECT_TRUE(reaches(graph, rig.filter, delay));
    EXPECT_TRUE(reaches(graph, delay, reverb));
    EXPECT_TRUE(reaches(graph, reverb, rig.strip));
    EXPECT_FALSE(connected(graph, rig.filter, gate)) << "the effects sit in the chain, not beside it";
    EXPECT_TRUE(connected(graph, rig.filter, delay));
}

// Regression test for FRO3345: an effect the plan wired from the Filter's left output alone left the Filter's right
// output on its old cable, so the right side skipped the effect.
TEST_F(ChannelFlowTest, AnEffectWiredFromTheLeftOutputAloneTakesTheRightSideAlong) {
    using Channel = juce::AudioProcessorGraph::NodeAndChannel;
    Rig rig(false);
    auto& graph = rig.graph();
    auto* filter =
        dynamic_cast<ModuleBase*>(graph.getNodeForId(juce::AudioProcessorGraph::NodeID(rig.filter))->getProcessor());
    ASSERT_NE(filter, nullptr);
    const int right = filter->rightAudioLegChannel();
    const auto gate = uidOfType(graph, "Gate");
    const auto at = [](juce::uint32 id, int channel) {
        return Channel{juce::AudioProcessorGraph::NodeID(id), channel};
    };
    ASSERT_TRUE(graph.isConnected({at(rig.filter, right), at(gate, 1)})) << "the track is stereo after the Filter";

    const auto n = [](juce::uint32 id) { return juce::String((int)id); };
    const juce::String plan =
        "{\"mode\": \"merge\", \"nodes\": [{\"id\": 900, \"type\": \"Delay\"}, {\"id\": 901, \"type\": "
        "\"Reverb\"}], \"connections\": [{\"src\": " +
        n(rig.filter) +
        ", \"srcPort\": 0, \"dst\": 900, \"dstPort\": 0}, {\"src\": 900, \"srcPort\": 0, \"dst\": 901, "
        "\"dstPort\": 0}, {\"src\": 901, \"srcPort\": 0, \"dst\": " +
        n(gate) + ", \"dstPort\": 0}]}";
    const auto applied = rig.service().applyProjectEdit(juce::JSON::parse(plan));
    ASSERT_TRUE(applied.ok) << applied.message;
    const auto delay = uidOfType(graph, "Delay");
    const auto reverb = uidOfType(graph, "Reverb");
    EXPECT_FALSE(connected(graph, rig.filter, gate)) << "neither side skips the effects";
    EXPECT_TRUE(graph.isConnected({at(rig.filter, 0), at(delay, 0)}));
    EXPECT_TRUE(graph.isConnected({at(rig.filter, right), at(delay, 1)}));
    EXPECT_TRUE(graph.isConnected({at(delay, 0), at(reverb, 0)}));
    EXPECT_TRUE(graph.isConnected({at(delay, 1), at(reverb, 1)}));
    EXPECT_TRUE(graph.isConnected({at(reverb, 0), at(gate, 0)}));
    EXPECT_TRUE(graph.isConnected({at(reverb, 1), at(gate, 1)}));

    rig.mc.simulateUndoClick();
    EXPECT_TRUE(graph.isConnected({at(rig.filter, right), at(gate, 1)})) << "undo restores the right cable";
}

// A second Filter shows one or two output jacks by the user's preference; either way both sides pass through it.
TEST_F(ChannelFlowTest, ASecondFilterAfterAStereoFilterLeavesNoSideDry) {
    for (const bool split : {false, true}) {
        Rig rig(false);
        auto& graph = rig.graph();
        rig.mc.getGraphEditor().setDefaultDualIOForNewModules(split);
        const auto gate = uidOfType(graph, "Gate");
        std::set<juce::uint32> old;
        for (auto* node : graph.getNodes())
            old.insert(node->nodeID.uid);
        const auto n = [](juce::uint32 id) { return juce::String((int)id); };
        const juce::String plan =
            "{\"mode\": \"merge\", \"nodes\": [{\"id\": 900, \"type\": \"Filter\"}], \"connections\": [{\"src\": " +
            n(rig.filter) +
            ", \"srcPort\": 0, \"dst\": 900, \"dstPort\": 0}, {\"src\": 900, \"srcPort\": 0, \"dst\": " + n(gate) +
            ", \"dstPort\": 0}]}";
        const auto applied = rig.service().applyProjectEdit(juce::JSON::parse(plan));
        ASSERT_TRUE(applied.ok) << applied.message;
        EXPECT_FALSE(connected(graph, rig.filter, gate)) << "split " << split;
        std::set<int> fedInputs;
        for (const auto& c : graph.getConnections())
            if (c.destination.nodeID.uid == gate && old.count(c.source.nodeID.uid) == 0)
                fedInputs.insert(c.destination.channelIndex);
        EXPECT_EQ(fedInputs.count(0), 1u) << "split " << split;
        EXPECT_EQ(fedInputs.count(1), 1u) << "split " << split;
    }
}

// Regression test for FRO2810: an effect wired between two modules ran beside the old cable, doubling the dry signal.
TEST_F(ChannelFlowTest, AnEffectWiredToAnUnrelatedModuleCutsNothing) {
    Rig rig(false);
    auto& graph = rig.graph();
    const auto gate = uidOfType(graph, "Gate");
    const auto oldCables = cablesFrom(graph, rig.filter);
    ASSERT_FALSE(oldCables.empty());
    // Filter -> Reverb -> Channel Strip: no Filter -> Channel Strip cable exists, so no cable sits under the Reverb.
    const juce::String plan =
        "{\"mode\": \"merge\", \"nodes\": [{\"id\": 900, \"type\": \"Reverb\"}], \"connections\": [{\"src\": " +
        juce::String((int)rig.filter) +
        ", \"srcPort\": 0, \"dst\": 900, \"dstPort\": 0}, {\"src\": 900, \"srcPort\": 0, "
        "\"dst\": " +
        juce::String((int)rig.strip) + ", \"dstPort\": 0}]}";
    const auto applied = rig.service().applyProjectEdit(juce::JSON::parse(plan));
    ASSERT_TRUE(applied.ok) << applied.message;
    for (const auto& cable : oldCables)
        EXPECT_TRUE(graph.isConnected(cable));
    EXPECT_NE(gate, 0u);
}

TEST_F(ChannelFlowTest, AParallelRequestKeepsTheCableTheEffectSitsBeside) {
    Rig rig(false);
    auto& graph = rig.graph();
    rig.service().setHistory({{"user", "add a delay in parallel"}});
    const auto oldCables = cablesFrom(graph, rig.filter);
    const auto applied = rig.service().applyProjectEdit(
        juce::JSON::parse(insertAfter(graph, rig.filter, "Delay", "{\"mix\": 0.25}", 900)));
    ASSERT_TRUE(applied.ok) << applied.message;
    for (const auto& cable : oldCables)
        EXPECT_TRUE(graph.isConnected(cable)) << "asked for parallel";
}
