// DrumKitFollowKeyTests.cpp
// The Drum Kit following the song key: which restore paths leave it on (a new kit) or off (anything saved before the
// switch), what each hit plays, the note-offs across a key change, and what the pads save.
#include "../Sampler/SamplerTestWavs.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Transport/TransportService.h"
#include <gtest/gtest.h>

using synth::drums::PadKind;
using synth::drums::Pitched;
using PadParam = DrumKitModule::PadParam;

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 256;

synth::MusicalScale dMinor() { return synth::makeScale(2, 1); } // D E F G A Bb C
synth::MusicalScale eMinor() { return synth::makeScale(4, 1); } // E F# G A B C D

bool follows(juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes())
        if (auto* kit = dynamic_cast<DrumKitModule*>(node->getProcessor()))
            return kit->followsSongKey();
    ADD_FAILURE() << "no Drum Kit in the graph";
    return false;
}

DrumKitModule* kitIn(juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes())
        if (auto* kit = dynamic_cast<DrumKitModule*>(node->getProcessor()))
            return kit;
    return nullptr;
}

juce::var patch(const juce::String& params) {
    return juce::JSON::parse(R"({"nodes":[{"id":1,"type":"Drum Kit")" + params + R"(}],"connections":[]})");
}

// The patch a graph holding one kit saves, with the switch's value removed: what an older build wrote.
juce::var savedWithoutTheSwitch(juce::AudioProcessorGraph& graph) {
    auto json = synth::AIStateMapper::graphToJSON(graph);
    for (auto& node : *json.getProperty("nodes", {}).getArray())
        if (auto* params = node.getProperty("params", {}).getDynamicObject())
            params->removeProperty(DrumKitModule::kFollowSongKeyId);
    return json;
}

void setActual(juce::AudioParameterFloat* p, float value) { p->setValueNotifyingHost(p->convertTo0to1(value)); }

void setFollow(DrumKitModule& kit, bool on) {
    for (auto* p : kit.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p);
            r != nullptr && r->paramID == DrumKitModule::kFollowSongKeyId)
            r->setValueNotifyingHost(on ? 1.0f : 0.0f);
}

std::vector<float> render(bool follow, const std::optional<synth::MusicalScale>& key, int note) {
    synth::TransportService transport;
    transport.setSongKey(key);
    DrumKitModule kit;
    kit.setPlayHead(&transport);
    kit.prepareToPlay(kRate, kBlock);
    setFollow(kit, follow);
    std::vector<float> out;
    for (int i = 0; i < 40; ++i) {
        juce::AudioBuffer<float> block(2, kBlock);
        block.clear();
        juce::MidiBuffer midi;
        if (i == 0)
            midi.addEvent(juce::MidiMessage::noteOn(10, note, 1.0f), 0);
        kit.processBlock(block, midi);
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + kBlock);
    }
    kit.setPlayHead(nullptr);
    return out;
}

struct Note {
    int pitch;
    bool on;
};

// A kit whose pads `pads` play one shared inbox at `pitches`, under a transport the test sets the key of.
struct Rig {
    synth::TransportService transport;
    std::unique_ptr<DrumKitModule> kit = std::make_unique<DrumKitModule>();
    synth::NoteInbox::Ptr inbox = new synth::NoteInbox();

    explicit Rig(std::initializer_list<int> pitches) {
        kit->setPlayHead(&transport);
        kit->prepareToPlay(kRate, kBlock);
        int index = 0;
        for (const int pitch : pitches) {
            auto pad = kit->pad(index);
            pad.kind = PadKind::Instrument;
            pad.instrumentUuid = "target";
            pad.instrumentPitch = pitch;
            pad.note = 60 + index;
            EXPECT_TRUE(kit->setPad(index++, pad));
        }
        kit->linkInstrumentPads([this](const juce::String&) { return inbox; });
    }
    ~Rig() { kit->setPlayHead(nullptr); }

    std::vector<Note> send(const juce::MidiMessage& message) {
        juce::AudioBuffer<float> buffer(2, kBlock);
        buffer.clear();
        juce::MidiBuffer midi;
        midi.addEvent(message, 0);
        kit->processBlock(buffer, midi);
        juce::MidiBuffer out;
        inbox->drainInto(out, kBlock);
        std::vector<Note> notes;
        for (const auto m : out)
            notes.push_back({m.getMessage().getNoteNumber(), m.getMessage().isNoteOn()});
        return notes;
    }
    std::vector<Note> strike(int pad) { return send(juce::MidiMessage::noteOn(10, 60 + pad, 1.0f)); }
    std::vector<Note> release(int pad) { return send(juce::MidiMessage::noteOff(10, 60 + pad)); }
};

} // namespace

// ---- The default on each path that makes or restores a kit ----

TEST(DrumKitFollowKey, ANewKitFollows) { EXPECT_TRUE(DrumKitModule().followsSongKey()); }

TEST(DrumKitFollowKey, AKitTheModelAddsFollows) {
    for (const auto* params : {R"(,"params":{})", "", R"(,"params":{"level":0.5})"}) {
        juce::AudioProcessorGraph graph;
        ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch(params), graph, true, /*trusted=*/false));
        EXPECT_TRUE(follows(graph)) << params;
    }
}

TEST(DrumKitFollowKey, ASavedKitWithoutTheValueLoadsOff) {
    for (const auto* params : {R"(,"params":{})", "", R"(,"params":{"level":0.5})"}) {
        juce::AudioProcessorGraph graph;
        ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch(params), graph, true, /*trusted=*/true));
        EXPECT_FALSE(follows(graph)) << params;
    }
}

TEST(DrumKitFollowKey, BothValuesSurviveASaveAndReload) {
    for (const bool on : {true, false}) {
        juce::AudioProcessorGraph graph;
        graph.addNode(std::make_unique<DrumKitModule>());
        setFollow(*kitIn(graph), on);
        juce::AudioProcessorGraph loaded;
        ASSERT_TRUE(
            synth::AIStateMapper::applyJSONToGraph(synth::AIStateMapper::graphToJSON(graph), loaded, true, true));
        EXPECT_EQ(follows(loaded), on);
    }
}

TEST(DrumKitFollowKey, AnOldSnippetOrPasteInsertsOff) {
    juce::AudioProcessorGraph graph;
    graph.addNode(std::make_unique<DrumKitModule>());
    const auto old = savedWithoutTheSwitch(graph);
    juce::AudioProcessorGraph target;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(old, target, /*clearExisting=*/false, /*trusted=*/true));
    EXPECT_FALSE(follows(target));
}

TEST(DrumKitFollowKey, UndoRestoringARemovedKitKeepsItsValueAndAnOldSnapshotIsOff) {
    juce::AudioProcessorGraph graph;
    graph.addNode(std::make_unique<DrumKitModule>());
    synth::AIStateMapper::ensureNodeUuid(graph.getNodes().getFirst().get());
    const auto withSwitch = synth::AIStateMapper::graphToJSON(graph);
    const auto old = savedWithoutTheSwitch(graph);
    for (const auto& snapshot : {withSwitch, old}) {
        graph.clear();
        ASSERT_TRUE(synth::AIStateMapper::applySnapshotPreservingNodes(snapshot, graph));
        EXPECT_EQ(follows(graph), snapshot == withSwitch);
    }
}

TEST(DrumKitFollowKey, AModelInsertedKitThroughTheTimelineOpsDoorFollows) {
    auto kit = synth::AIStateMapper::createModule("Drum Kit");
    juce::DynamicObject::Ptr params = new juce::DynamicObject();
    params->setProperty("level", 0.5);
    synth::AIStateMapper::applyUntrustedParams(kit.get(), params.get());
    EXPECT_TRUE(dynamic_cast<DrumKitModule&>(*kit).followsSongKey());
}

// ---- What a hit plays ----

TEST(DrumKitFollowKey, FollowOffOrNoKeyRendersAsBefore) {
    for (const int note : {36, 38, 45, 42}) {
        const auto plain = render(false, std::nullopt, note);
        EXPECT_EQ(render(false, dMinor(), note), plain) << note;
        EXPECT_EQ(render(true, std::nullopt, note), plain) << note;
    }
}

// G# minor holds neither the kick's G nor the high floor tom's (43), so both move. The snare's F# and the tom's A# (45)
// are in it and stay, as does everything without a pitch.
TEST(DrumKitFollowKey, TonalDrumsMoveAndUnpitchedOnesStayPut) {
    const auto key = synth::makeScale(8, 1); // G# A# B C# D# E F#
    for (const int note : {36, 43})
        EXPECT_NE(render(true, key, note), render(false, key, note)) << note;
    for (const int note : {38, 45, 42, 39, 49, 56, 37})
        EXPECT_EQ(render(true, key, note), render(false, key, note)) << note;
}

TEST(DrumKitFollowKey, AnInstrumentPadPlaysTheNearestKeyNoteHalfwayGoingDown) {
    Rig rig({68, 65}); // G#3 is halfway between G3 and A3 in D minor; F3 is in it
    rig.transport.setSongKey(dMinor());
    EXPECT_EQ(rig.strike(0).back().pitch, 67);
    EXPECT_EQ(rig.strike(1).back().pitch, 65);
    setFollow(*rig.kit, false);
    EXPECT_EQ(rig.strike(0).back().pitch, 68) << "switching off restores the pad's own note";
}

TEST(DrumKitFollowKey, TuneIsAddedBeforeSnapping) {
    Rig rig({60});
    rig.transport.setSongKey(dMinor());
    setActual(rig.kit->padParameter(0, PadParam::Tune), 1.0f); // C#3 -> C3
    EXPECT_EQ(rig.strike(0).back().pitch, 60);
}

TEST(DrumKitFollowKey, ACableOnTuneIsAddedBeforeSnapping) {
    Rig rig({60});
    rig.transport.setSongKey(dMinor());
    const int channel = rig.kit->bindModSlot("pad1Tune");
    ASSERT_GE(channel, 0);
    const auto strikeWith = [&](float cv) {
        juce::AudioBuffer<float> buffer(rig.kit->getTotalNumInputChannels(), kBlock);
        buffer.clear();
        juce::FloatVectorOperations::fill(buffer.getWritePointer(channel), cv, kBlock);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(10, 60, 1.0f), 100);
        rig.kit->processBlock(buffer, midi);
        juce::MidiBuffer out;
        rig.inbox->drainInto(out, kBlock);
        int pitch = -1;
        for (const auto m : out)
            if (m.getMessage().isNoteOn())
                pitch = m.getMessage().getNoteNumber();
        return pitch;
    };
    const int plain = strikeWith(0.0f);
    const int pushed = strikeWith(0.25f);
    EXPECT_EQ(plain, 60);
    EXPECT_GT(pushed, plain) << "the cable still moves the note";
    EXPECT_EQ(dMinor().snapPitch(pushed), pushed) << "and it lands in the key";
    EXPECT_EQ(rig.kit->padParameter(0, PadParam::Tune)->get(), 0.0f) << "nothing is written to the knob";
}

TEST(DrumKitFollowKey, AKeyChangeWhileANoteRingsStillEndsThatNote) {
    Rig rig({65});
    rig.transport.setSongKey(dMinor());
    rig.strike(0);
    rig.transport.setSongKey(eMinor()); // F is not in E minor
    const auto off = rig.release(0);
    ASSERT_EQ(off.size(), 1u);
    EXPECT_EQ(off[0].pitch, 65);
    EXPECT_FALSE(off[0].on);
    EXPECT_EQ(rig.strike(0).back().pitch, 64) << "the next hit follows the new key";
}

TEST(DrumKitFollowKey, TwoPadsOnOneNoteEachSendTheirOwnOff) {
    Rig rig({64, 65});
    rig.transport.setSongKey(eMinor());
    EXPECT_EQ(rig.strike(0).back().pitch, 64);
    EXPECT_EQ(rig.strike(1).back().pitch, 64);
    for (const int pad : {0, 1}) {
        const auto off = rig.release(pad);
        ASSERT_EQ(off.size(), 1u) << pad;
        EXPECT_EQ(off[0].pitch, 64);
    }
}

TEST(DrumKitFollowKey, APadCanOptOut) {
    Rig rig({68});
    rig.transport.setSongKey(dMinor());
    EXPECT_TRUE(rig.kit->setPadFollowsKey(0, false));
    EXPECT_EQ(rig.strike(0).back().pitch, 68);
    EXPECT_EQ(rig.kit->soundingNote(0, dMinor()), 68);
}

TEST(DrumKitFollowKey, TheCardReadsTheSameNotes) {
    DrumKitModule kit;
    const auto key = dMinor();
    EXPECT_EQ(kit.padPitch(0).own, 31);                   // kick, 50 Hz: G0
    EXPECT_EQ(kit.soundingNote(5, eMinor()), 45);         // tom 110 Hz is A1, in E minor
    EXPECT_EQ(kit.padPitch(3).pitched, Pitched::NoPitch); // closed hat
    EXPECT_EQ(kit.padPitch(7).pitched, Pitched::NoPitch); // cowbell
    setActual(kit.padParameter(0, PadParam::Tune), 1.0f); // G#0: halfway between G and A
    EXPECT_EQ(kit.soundingNote(0, key), 31);
}

// ---- File pads and what is saved ----

TEST(DrumKitFollowKey, ARootNoteIsReadFromTheFileNameOnly) {
    EXPECT_EQ(synth::drums::rootNoteInName("vox A#3"), 70);
    EXPECT_EQ(synth::drums::rootNoteInName("bass_c2_soft"), 48);
    EXPECT_EQ(synth::drums::rootNoteInName("808 take 38"), -1);
    EXPECT_EQ(synth::drums::rootNoteInName("kick"), -1);
}

TEST(DrumKitFollowKey, AFilePadWithoutARootStaysPut) {
    sampler_test::TempDir dir;
    const auto wav = dir.file("vox.wav");
    sampler_test::writeWav(wav, 2000, 1, kRate, [](int, int) { return 0.5f; });
    DrumKitModule kit;
    ASSERT_TRUE(kit.setPadFile(0, wav));
    EXPECT_EQ(kit.padPitch(0).pitched, Pitched::NoRoot);
    EXPECT_TRUE(kit.setPadRoot(0, 70));
    EXPECT_EQ(kit.soundingNote(0, dMinor()), 70); // A#3 is Bb, in D minor
    EXPECT_EQ(kit.soundingNote(0, eMinor()), 69);
}

TEST(DrumKitFollowKey, AnUntouchedKitStillSavesNoPadState) { EXPECT_TRUE(DrumKitModule().getExtraState().isVoid()); }

TEST(DrumKitFollowKey, ThePadSwitchAndRootAreSavedOnlyWhenSet) {
    DrumKitModule kit;
    kit.setPadCount(12);
    const auto plain = juce::JSON::toString(kit.getExtraState());
    EXPECT_FALSE(plain.contains("followsKey"));
    EXPECT_FALSE(plain.contains("\"root\""));
    kit.setPadFollowsKey(2, false);
    kit.setPadRoot(2, 50);
    DrumKitModule loaded;
    loaded.setExtraState(kit.getExtraState());
    EXPECT_FALSE(loaded.pad(2).followsKey);
    EXPECT_EQ(loaded.pad(2).root, 50);
    EXPECT_TRUE(loaded.pad(1).followsKey);
}

// Every way of rewriting a pad keeps the pad's switch.
TEST(DrumKitFollowKey, RewritingAPadKeepsItsSwitch) {
    DrumKitModule kit;
    kit.setPadFollowsKey(0, false);
    kit.resetPad(0);
    kit.fillPadsWithKit();
    kit.setPadCount(16);
    EXPECT_FALSE(kit.pad(0).followsKey);
    EXPECT_TRUE(kit.followsSongKey());
}
