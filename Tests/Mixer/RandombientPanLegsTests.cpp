// RandombientPanLegsTests.cpp
//
// Kind: jack-raw-mismatch / leg-asymmetry. A saved project (Tests/fixtures/randombient-saw.agsproj: a poly Oscillator
// with unison 7, width 1.0 and random phase -> VCA -> bypassed Filter/Gate/EQ/Compressor -> a Stereo Channel Strip ->
// EQ -> Macro Out -> Master) sounded full with the strip's pan hard left and much quieter hard right. A stereo strip's
// pan is a balance, so the strip's Left output at pan -1 must mirror its Right output at pan +1.
//
// The project opens through the app's own open path (so repairSavedJackEdges runs), a note is held on the Track In, and
// a probe sink per node of the chain reads every output channel offline. The first test LOGS the edges after load and,
// with AGENTSYNTH_PRINT_MEASUREMENTS set, a per-node per-channel level and band table.
// The guards: per-leg level of the mirrored pans within 1.5 dB, the same band spectrum at every node, and both legs at
// the same pitch (a unison layout that put the sharp voices on one leg passed the level and band checks).

#include "../FakeAudioIODevice.h"
#include "../UniqueTempDir.h"
#include "../fixtures/saved-project/SavedProjectFixture.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/StereoPanMode.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/OscillatorModule.h"
#include "Modules/TimelineMidiSourceModule.h"
#include "TestPaths.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <juce_dsp/juce_dsp.h>
#include <map>
#include <string>
#include <vector>

namespace {
using Node = juce::AudioProcessorGraph::Node;

// Project node id (in the saved file) -> uuid; the loaded graph reassigns node ids.
const std::vector<std::pair<int, const char*>> kChain = {
    {18, "5dd854ee-3736-4b47-b75d-97a5ede7c2e6"}, // Oscillator
    {20, "64dda5ca-3405-4576-a138-9c0ce3df8f33"}, // VCA
    {21, "74e729a6-696d-454c-bafd-2f5e67cbc755"}, // Filter (bypassed)
    {22, "9591f378-9c7d-40e0-9abc-bd27c992facf"}, // Gate (bypassed)
    {23, "63de82eb-456e-4923-b1f0-8813cbf0c343"}, // EQ (bypassed)
    {24, "61e241b1-71ea-43ad-9948-cb2e8a44126d"}, // Compressor (bypassed)
    {25, "cf849b6f-5fe0-4328-915b-97f40131fcee"}, // Channel Strip
    {88, "6a924254-a353-43e7-a895-1a3dcc37261a"}, // EQ, bands off
    {27, "22c2171a-2bc9-4799-b4af-b96c0d8e0b8c"}, // Macro Out
};
constexpr const char* kTrackInUuid = "5014d5ca-6fa2-4602-9b36-f04789fdbd7d";

// Band edges in Hz for the per-leg spectrum: below 500, 0.5-2 k, 2-5 k, 5-10 k, 10-20 k.
constexpr std::array<double, 6> kBandEdges = {0.0, 500.0, 2000.0, 5000.0, 10000.0, 20000.0};
constexpr int kBands = (int)kBandEdges.size() - 1;
using Bands = std::array<double, kBands>; // mean power per band, same scale for every channel

/** Streaming Hann-windowed spectrum of one channel (4096-point frames, half overlap) summed into kBandEdges. */
class BandMeter {
public:
    void push(const float* p, int n) {
        pending_.insert(pending_.end(), p, p + n);
        while ((int)pending_.size() >= kSize) {
            frame();
            pending_.erase(pending_.begin(), pending_.begin() + kSize / 2);
        }
    }
    void reset() {
        pending_.clear();
        sums_.fill(0.0);
        frames_ = 0;
    }
    Bands bands() const {
        Bands out{};
        for (int b = 0; b < kBands; ++b)
            out[(size_t)b] = frames_ > 0 ? sums_[(size_t)b] / frames_ : 0.0;
        return out;
    }

private:
    static constexpr int kOrder = 12, kSize = 1 << kOrder;
    void frame() {
        ++frames_;
        double energy = 0.0;
        for (int i = 0; i < kSize; ++i)
            energy += (double)pending_[(size_t)i] * pending_[(size_t)i];
        if (energy <= 0.0)
            return;
        static juce::dsp::FFT fft(kOrder);
        std::vector<float> buf((size_t)kSize * 2, 0.0f);
        for (int i = 0; i < kSize; ++i)
            buf[(size_t)i] =
                pending_[(size_t)i] * (0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * i / kSize));
        fft.performFrequencyOnlyForwardTransform(buf.data());
        const double binHz = synth::test::kFakeDeviceSampleRate / kSize;
        for (int k = 1; k < kSize / 2; ++k) {
            const double hz = k * binHz;
            for (int b = 0; b < kBands; ++b)
                if (hz >= kBandEdges[(size_t)b] && hz < kBandEdges[(size_t)b + 1])
                    sums_[(size_t)b] += (double)buf[(size_t)k] * buf[(size_t)k];
        }
    }
    std::vector<float> pending_;
    Bands sums_{};
    int frames_ = 0;
};

/** True when the print-only measurements were asked for. */
bool printingMeasurements() {
    return juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_PRINT_MEASUREMENTS", {}).isNotEmpty();
}

/** A sink that accumulates the sum of squares of every input channel it is given, and its band spectrum when asked. */
class ProbeSink : public juce::AudioProcessor {
public:
    ProbeSink(int channels, bool measureBands)
        : juce::AudioProcessor(
              BusesProperties().withInput("in", juce::AudioChannelSet::discreteChannels(channels), true))
        , sums_((size_t)channels, 0.0)
        , meters_((size_t)channels)
        , measureBands_(measureBands) {}
    const juce::String getName() const override { return "ProbeSink"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override {
        for (int ch = 0; ch < b.getNumChannels() && ch < (int)sums_.size(); ++ch) {
            const float* p = b.getReadPointer(ch);
            for (int i = 0; i < b.getNumSamples(); ++i)
                sums_[(size_t)ch] += (double)p[i] * p[i];
            if (measureBands_)
                meters_[(size_t)ch].push(p, b.getNumSamples());
        }
        samples_ += b.getNumSamples();
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    void reset() {
        std::fill(sums_.begin(), sums_.end(), 0.0);
        for (auto& m : meters_)
            m.reset();
        samples_ = 0;
    }
    std::vector<Bands> bands() const {
        std::vector<Bands> out;
        for (const auto& m : meters_)
            out.push_back(m.bands());
        return out;
    }
    std::vector<double> powers() const {
        std::vector<double> out;
        for (double s : sums_)
            out.push_back(samples_ > 0 ? s / (double)samples_ : 0.0);
        return out;
    }

private:
    std::vector<double> sums_;
    std::vector<BandMeter> meters_;
    bool measureBands_ = false;
    long samples_ = 0;
};

using Powers = std::vector<double>; // mean square per channel

/** The hand-built fixture (EQ 23 bypassed, an extra EQ 88 with its bands off) and a copy of the user's own saved
 * Randombient project (EQ 23 active: +10.7 dB at 258 Hz, no EQ 88). */
constexpr const char* kHandBuilt = "randombient-saw.agsproj";
constexpr const char* kRealProject = "randombient-real.agsproj";

struct Rig {
    juce::File bundle = synth::test::uniqueTempPath("randombient", ".agsproj");
    std::unique_ptr<MainComponent> mc;
    std::map<int, ProbeSink*> probes; // by saved-project node id
    std::map<juce::String, int> idByUuid;
    Node* trackIn = nullptr;
    synth::test::FakeAudioIODevice fake{0, 2};
    std::map<int, std::vector<Bands>>
        bands; // band spectrum per channel of the last play() / playAveraged(); 0 = master

    size_t expectedProbes = 0; // chain nodes the fixture holds
    bool measureBands = false; // `bands` is all zero without it: set it in every test that reads them

    explicit Rig(const char* fixture = kHandBuilt, bool withBands = false)
        : measureBands(withBands) {
        const juce::File src(juce::String(TESTS_ROOT_DIR) + "/fixtures/" + fixture);
        if (!src.copyDirectoryTo(bundle))
            return;
        mc = std::make_unique<MainComponent>(std::make_unique<synth::test::SavedProjectFixtureProvider>());
        mc->setSize(1400, 900);
        mc->getAudioEngine().suspendDeviceCallback();
        mc->getTimelinePanel().setSize(1400, 360);
        if (!mc->openProjectForTest(bundle)) {
            mc.reset();
            return;
        }
        auto& g = graph();
        for (auto& [id, uuid] : kChain)
            idByUuid[uuid] = id;
        expectedProbes = juce::String(fixture) == kRealProject ? kChain.size() - 1 : kChain.size();
        std::vector<std::pair<Node::Ptr, int>> targets; // collected first: addNode invalidates getNodes() iteration
        for (auto* n : g.getNodes()) {
            const auto uuid = synth::AIStateMapper::ensureNodeUuid(n);
            if (uuid == kTrackInUuid)
                trackIn = n;
            if (auto it = idByUuid.find(uuid); it != idByUuid.end())
                targets.emplace_back(n, it->second);
        }
        for (auto& [n, id] : targets) {
            const int outs = n->getProcessor()->getTotalNumOutputChannels();
            auto probeNode = g.addNode(std::make_unique<ProbeSink>(outs, measureBands));
            probes[id] = dynamic_cast<ProbeSink*>(probeNode->getProcessor());
            for (int ch = 0; ch < outs; ++ch)
                g.addConnection({{n->nodeID, ch}, {probeNode->nodeID, ch}});
        }
    }
    ~Rig() {
        mc.reset();
        bundle.deleteRecursively();
    }
    juce::AudioProcessorGraph& graph() { return mc->getAudioEngine().getGraph(); }
    Node* byProjectId(int id) {
        for (auto* n : graph().getNodes())
            if (auto it = idByUuid.find(synth::AIStateMapper::ensureNodeUuid(n));
                it != idByUuid.end() && it->second == id)
                return n;
        return nullptr;
    }
    bool setParam(int projectId, const juce::String& paramId, float actual) {
        auto* n = byProjectId(projectId);
        if (n == nullptr)
            return false;
        for (auto* p : n->getProcessor()->getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p); r && r->getParameterID() == paramId) {
                r->setValueNotifyingHost(r->convertTo0to1(actual));
                return true;
            }
        return false;
    }
    /** Edges between the chain nodes after load, as "18:3 -> 20:3" with project ids. */
    std::vector<std::string> edges() {
        std::vector<std::string> out;
        for (const auto& c : graph().getConnections()) {
            if (c.source.isMIDI() || c.destination.isMIDI())
                continue;
            auto* s = graph().getNodeForId(c.source.nodeID);
            auto* d = graph().getNodeForId(c.destination.nodeID);
            if (s == nullptr || d == nullptr)
                continue;
            auto si = idByUuid.find(synth::AIStateMapper::ensureNodeUuid(s));
            auto di = idByUuid.find(synth::AIStateMapper::ensureNodeUuid(d));
            if (si == idByUuid.end() || di == idByUuid.end())
                continue;
            out.push_back(std::to_string(si->second) + ":" + std::to_string(c.source.channelIndex) + " -> " +
                          std::to_string(di->second) + ":" + std::to_string(c.destination.channelIndex));
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    /** Holds `pitch` and returns the mean-square per channel at every probe plus the master output (key 0). */
    std::map<int, Powers> play(int root, int chordSize) {
        auto& engine = mc->getAudioEngine();
        engine.audioDeviceAboutToStart(&fake);
        auto* tin = dynamic_cast<TimelineMidiSourceModule*>(trackIn->getProcessor());
        const int intervals[] = {0, 4, 7, 11, 14, 17, 21, 24};
        for (int i = 0; i < chordSize; ++i)
            tin->pushAuditionNote(root + intervals[i], 100, true);
        const int n = synth::test::kFakeDeviceBlockSize;
        std::vector<float> l((size_t)n), r((size_t)n);
        float* outs[] = {l.data(), r.data()};
        double sl = 0, sr = 0;
        long cnt = 0;
        std::array<BandMeter, 2> master;
        const int warm = 100, measure = 200; // sustained, past the attack
        for (int b = 0; b < warm + measure; ++b) {
            if (b == warm)
                for (auto& [id, p] : probes)
                    p->reset();
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outs, 2, n, {});
            if (b >= warm) {
                for (int i = 0; i < n; ++i) {
                    sl += (double)l[(size_t)i] * l[(size_t)i];
                    sr += (double)r[(size_t)i] * r[(size_t)i];
                }
                cnt += n;
                if (measureBands) {
                    master[0].push(l.data(), n);
                    master[1].push(r.data(), n);
                }
            }
        }
        std::map<int, Powers> out;
        bands.clear();
        for (auto& [id, p] : probes) {
            out[id] = p->powers();
            bands[id] = p->bands();
        }
        bands[0] = {master[0].bands(), master[1].bands()};
        out[0] = {sl / (double)cnt, sr / (double)cnt};
        for (int i = 0; i < chordSize; ++i)
            tin->pushAuditionNote(root + intervals[i], 0, false);
        for (int b = 0; b < 60; ++b)
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outs, 2, n, {});
        engine.audioDeviceStopped();
        return out;
    }

    /** Renders the master output of `chord` (default a 4-note chord) held `holdSeconds`, then released for 0.5 s, at
     * the given strip pan (left leg then right leg, one sample per frame). */
    std::array<std::vector<float>, 2> renderMaster(float pan, double holdSeconds,
                                                   const std::vector<int>& chord = {48, 52, 55, 59}) {
        setParam(25, "pan", pan);
        auto& engine = mc->getAudioEngine();
        engine.audioDeviceAboutToStart(&fake);
        auto* tin = dynamic_cast<TimelineMidiSourceModule*>(trackIn->getProcessor());
        for (int note : chord)
            tin->pushAuditionNote(note, 100, true);
        const int n = synth::test::kFakeDeviceBlockSize;
        std::vector<float> l((size_t)n), r((size_t)n);
        float* outs[] = {l.data(), r.data()};
        std::array<std::vector<float>, 2> out;
        const auto render = [&](double seconds) {
            const int blocks = (int)std::ceil(seconds * synth::test::kFakeDeviceSampleRate / n);
            for (int b = 0; b < blocks; ++b) {
                engine.audioDeviceIOCallbackWithContext(nullptr, 0, outs, 2, n, {});
                out[0].insert(out[0].end(), l.begin(), l.end());
                out[1].insert(out[1].end(), r.begin(), r.end());
            }
        };
        render(holdSeconds);
        for (int note : chord)
            tin->pushAuditionNote(note, 0, false);
        render(0.5);
        engine.audioDeviceStopped();
        return out;
    }

    /** Undoes the load repair for the poly Oscillator -> VCA right fan: removes right-leg voice cables 1..7. */
    int removeRightVoiceCables() {
        auto* osc = byProjectId(18);
        auto* vca = byProjectId(20);
        auto* oscMod = osc != nullptr ? dynamic_cast<ModuleBase*>(osc->getProcessor()) : nullptr;
        if (oscMod == nullptr || vca == nullptr)
            return -1;
        const int right = oscMod->rightAudioLegChannel();
        int removed = 0;
        for (const auto& c : graph().getConnections())
            if (c.source.nodeID == osc->nodeID && c.destination.nodeID == vca->nodeID &&
                c.source.channelIndex > right && c.source.channelIndex < right + 8)
                if (graph().removeConnection(c))
                    ++removed;
        return removed;
    }

    /** Mean over several roots (a chord of `chordSize` notes on each) so random phase cannot fake a left/right
     * difference. */
    std::map<int, Powers> playAveraged(int chordSize) {
        std::map<int, Powers> acc;
        std::map<int, std::vector<Bands>> bandAcc;
        const int pitches[] = {48, 55, 60, 67, 72};
        for (int p : pitches) {
            for (auto& [id, pw] : play(p, chordSize)) {
                auto& a = acc[id];
                a.resize(pw.size(), 0.0);
                for (size_t i = 0; i < pw.size(); ++i)
                    a[i] += pw[i] / 5.0;
            }
            for (auto& [id, bs] : bands) {
                auto& a = bandAcc[id];
                a.resize(bs.size(), Bands{});
                for (size_t ch = 0; ch < bs.size(); ++ch)
                    for (int b = 0; b < kBands; ++b)
                        a[ch][(size_t)b] += bs[ch][(size_t)b] / 5.0;
            }
        }
        bands = bandAcc;
        return acc;
    }
};

double db(double meanSquare) { return meanSquare > 1e-20 ? 10.0 * std::log10(meanSquare) : -200.0; }

/** One "ch:dB" cell per audible channel. */
std::string describe(const Powers& p) {
    std::string s;
    for (size_t ch = 0; ch < p.size(); ++ch)
        if (p[ch] > 1e-14) {
            char buf[40];
            std::snprintf(buf, sizeof buf, " %zu:%.1f", ch, db(p[ch]));
            s += buf;
        }
    return s.empty() ? " (silent)" : s;
}

/** One line per audible channel: its band powers in dB (<0.5k, 0.5-2k, 2-5k, 5-10k, 10-20k). */
std::string describeBands(const std::vector<Bands>& bs, const Powers& p) {
    std::string s;
    for (size_t ch = 0; ch < bs.size() && ch < p.size(); ++ch)
        if (p[ch] > 1e-14) {
            char buf[120];
            std::snprintf(buf, sizeof buf, "      ch%-2zu bands %6.1f %6.1f %6.1f %6.1f %6.1f\n", ch, db(bs[ch][0]),
                          db(bs[ch][1]), db(bs[ch][2]), db(bs[ch][3]), db(bs[ch][4]));
            s += buf;
        }
    return s;
}

/** Every test runs on the hand-built fixture and on the copy of the user's saved project. */
class RandombientPanLegs : public ::testing::TestWithParam<const char*> {};

double leg(const std::map<int, Powers>& m, int node, int ch) {
    auto it = m.find(node);
    return it != m.end() && (size_t)ch < it->second.size() ? it->second[(size_t)ch] : 0.0;
}
constexpr int kR = ChannelStripModule::kRightBase;
} // namespace

// Diagnostic: logs the repaired cables, and with AGENTSYNTH_PRINT_MEASUREMENTS set the per-channel dB at every node,
// for unison width 1 and 0 and strip pan -1/0/+1.
TEST_P(RandombientPanLegs, LogsEdgesAndPerLegLevelsAtEveryNode) {
    const bool print = printingMeasurements(); // the level table is read by eye: rendered only when asked for
    Rig rig(GetParam(), print);
    ASSERT_NE(rig.mc, nullptr);
    ASSERT_NE(rig.trackIn, nullptr);
    if (rig.probes.size() != rig.expectedProbes)
        for (auto* n : rig.graph().getNodes())
            std::printf("  node %d '%s' uuid %s\n", (int)n->nodeID.uid, n->getProcessor()->getName().toRawUTF8(),
                        synth::AIStateMapper::ensureNodeUuid(n).toRawUTF8());
    ASSERT_EQ(rig.probes.size(), rig.expectedProbes);

    std::printf("[edges after load, project ids]\n");
    for (const auto& e : rig.edges())
        std::printf("  %s\n", e.c_str());

    for (const int chord : {1, 4})
        for (const float width : {1.0f, 0.0f})
            for (const float pan : {-1.0f, 0.0f, 1.0f}) {
                EXPECT_TRUE(rig.setParam(18, "width", width));
                EXPECT_TRUE(rig.setParam(25, "pan", pan));
                if (!print)
                    continue;
                const auto m = rig.playAveraged(chord);
                std::printf("[chord %d width %.0f pan %+.0f] per-channel dB (mean of 5 roots)\n", chord, width, pan);
                for (auto& [id, name] : std::vector<std::pair<int, const char*>>{{18, "Osc"},
                                                                                 {20, "VCA"},
                                                                                 {21, "Filter"},
                                                                                 {22, "Gate"},
                                                                                 {23, "EQ"},
                                                                                 {24, "Comp"},
                                                                                 {25, "Strip"},
                                                                                 {88, "EQ88"},
                                                                                 {27, "MacroOut"}}) {
                    if (m.count(id) == 0)
                        continue;
                    std::printf("  %-8s(%2d):%s\n", name, id, describe(m.at(id)).c_str());
                    std::printf("%s", describeBands(rig.bands.at(id), m.at(id)).c_str());
                }
                std::printf("  Master  L %.1f dB  R %.1f dB\n", db(m.at(0)[0]), db(m.at(0)[1]));
                std::printf("%s", describeBands(rig.bands.at(0), m.at(0)).c_str());
            }
}

// Guard shape: the strip's output legs at pan -1 and +1 mirror each other (Left@-1 vs Right@+1) within 1.5 dB, at every
// node after the strip and at the master, for unison width 1.0 (the project's own setting).
TEST_P(RandombientPanLegs, HardLeftAndHardRightPanMirrorEachOther) {
    Rig rig(GetParam());
    ASSERT_NE(rig.mc, nullptr);
    ASSERT_EQ(rig.probes.size(), rig.expectedProbes);
    ASSERT_TRUE(rig.setParam(18, "width", 1.0f));
    ASSERT_TRUE(rig.setParam(25, "pan", -1.0f));
    const auto left = rig.playAveraged(4);
    ASSERT_TRUE(rig.setParam(25, "pan", 1.0f));
    const auto right = rig.playAveraged(4);
    const auto within = [](double a, double b) { return std::abs(db(a) - db(b)) <= 1.5; };
    EXPECT_TRUE(within(leg(left, 25, 0), leg(right, 25, kR)))
        << "strip: Left@-1 " << db(leg(left, 25, 0)) << " dB vs Right@+1 " << db(leg(right, 25, kR));
    if (left.count(88) > 0)
        EXPECT_TRUE(within(leg(left, 88, 0), leg(right, 88, 1))) << "EQ 88";
    EXPECT_TRUE(within(leg(left, 27, 0), leg(right, 27, 1))) << "Macro Out";
    EXPECT_TRUE(within(left.at(0)[0], right.at(0)[1]))
        << "master: L@-1 " << db(left.at(0)[0]) << " dB vs R@+1 " << db(right.at(0)[1]);
}

namespace {
/** The legs of every node from the Oscillator to the master, as (node, left channel, right channel); the poly nodes
 * are compared on their first voice. */
const std::vector<std::array<int, 3>> kLegs = {{18, 0, 14}, {20, 0, 16}, {21, 0, 11}, {22, 0, 1}, {23, 0, 1},
                                               {24, 0, 1},  {25, 0, kR}, {88, 0, 1},  {27, 0, 1}, {0, 0, 1}};

/** Band spectrum of one channel of one node in a band map from Rig::bands. */
Bands bandsOf(const std::map<int, std::vector<Bands>>& m, int node, int ch) {
    auto it = m.find(node);
    return it != m.end() && (size_t)ch < it->second.size() ? it->second[(size_t)ch] : Bands{};
}

/** Power-weighted mean pitch, in cents against `rootHz`, of the spectrum within 600 cents of it (a Hann FFT of the
 * last 2^16 samples of the hold): room for the +/-100 cent unison spread and the LFO's pitch swing. */
double meanPitchCents(const std::vector<float>& leg, size_t holdEnd, double rootHz) {
    constexpr int order = 16, size = 1 << order;
    if (holdEnd < (size_t)size)
        return 0.0;
    juce::dsp::FFT fft(order);
    std::vector<float> buf((size_t)size * 2, 0.0f);
    for (int i = 0; i < size; ++i)
        buf[(size_t)i] = leg[holdEnd - (size_t)size + (size_t)i] *
                         (0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * i / size));
    fft.performFrequencyOnlyForwardTransform(buf.data());
    double sum = 0.0, weight = 0.0;
    for (int k = 1; k < size / 2; ++k) {
        const double cents = 1200.0 * std::log2(k * synth::test::kFakeDeviceSampleRate / size / rootHz);
        if (std::abs(cents) > 600.0)
            continue;
        const double p = (double)buf[(size_t)k] * buf[(size_t)k];
        sum += p * cents;
        weight += p;
    }
    return weight > 0.0 ? sum / weight : 0.0;
}
} // namespace

// Guard: the mirrored pans give the same spectrum on their leg at every node, each band within 1.5 dB wherever the band
// is within 60 dB of the leg's loudest band (below that it is the numeric floor, -100 dB and under).
TEST_P(RandombientPanLegs, HardLeftAndHardRightPanHaveTheSameBandSpectrumAtEveryNode) {
    Rig rig(GetParam(), true);
    ASSERT_NE(rig.mc, nullptr);
    ASSERT_EQ(rig.probes.size(), rig.expectedProbes);
    ASSERT_TRUE(rig.setParam(18, "width", 1.0f));
    ASSERT_TRUE(rig.setParam(25, "pan", -1.0f));
    rig.playAveraged(4);
    const auto left = rig.bands;
    ASSERT_TRUE(rig.setParam(25, "pan", 1.0f));
    rig.playAveraged(4);
    const auto right = rig.bands;
    for (const auto& [node, lch, rch] : kLegs) {
        if (left.count(node) == 0)
            continue; // a chain node this project lacks
        // Upstream of the strip both legs exist at either pan; downstream only the panned-to leg does.
        const auto l = bandsOf(left, node, lch), r = bandsOf(right, node, rch);
        const double loudest =
            db(std::max(*std::max_element(l.begin(), l.end()), *std::max_element(r.begin(), r.end())));
        for (int b = 0; b < kBands; ++b) {
            if (std::max(db(l[(size_t)b]), db(r[(size_t)b])) < loudest - 60.0)
                continue;
            EXPECT_NEAR(db(l[(size_t)b]), db(r[(size_t)b]), 1.5)
                << "node " << node << " band " << kBandEdges[(size_t)b] << "-" << kBandEdges[(size_t)b + 1] << " Hz";
        }
    }
}

// Guard: the two legs sit at the same pitch. The project's Oscillator has Unison 7, Detune 100 cents and Width 1, and
// the band check above cannot see a leg whose voices all lean sharp (that moves energy a few Hz, inside one band); this
// measures the power-weighted pitch of a held C4 on each leg. An LFO moves the Oscillator's pitch, so the legs are
// compared in the same render, at strip pan 0, where the balance passes both legs as they are (the guards above show
// pan -1 and +1 then give each leg alone, mirrored in level and spectrum).
TEST_P(RandombientPanLegs, BothLegsSitAtTheSamePitch) {
    Rig rig(GetParam());
    ASSERT_NE(rig.mc, nullptr);
    const double rootHz = 440.0 * std::pow(2.0, (60 - 69) / 12.0);
    const double hold = 3.0;
    const size_t holdEnd = (size_t)(hold * synth::test::kFakeDeviceSampleRate);
    double worst = 0.0;
    for (int take = 0; take < 3; ++take) { // Rand phase and the LFO differ per take
        const auto legs = rig.renderMaster(0.0f, hold, {60});
        const double l = meanPitchCents(legs[0], holdEnd, rootHz), r = meanPitchCents(legs[1], holdEnd, rootHz);
        std::printf("take %d mean pitch: left leg %+.1f cents, right leg %+.1f cents\n", take, l, r);
        worst = std::max(worst, std::abs(l - r));
    }
    EXPECT_LE(worst, 5.0) << "the legs' mean pitch differs by up to " << worst << " cents";

    // The measure sees a leaning leg: Unison 5 cannot be balanced by any pair split (one pair is left over), and its
    // legs differ by tens of cents at this Detune.
    ASSERT_TRUE(rig.setParam(18, "unison", 5.0f));
    const auto five = rig.renderMaster(0.0f, hold, {60});
    const double l5 = meanPitchCents(five[0], holdEnd, rootHz), r5 = meanPitchCents(five[1], holdEnd, rootHz);
    std::printf("unison 5 mean pitch: left leg %+.1f cents, right leg %+.1f cents\n", l5, r5);
    EXPECT_GT(std::abs(l5 - r5), 15.0) << "the pitch measure no longer sees a leaning leg";
}

namespace {
double rms(const std::vector<float>& v, size_t from, size_t to) {
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
        sum += (double)v[i] * v[i];
    return to > from ? std::sqrt(sum / (double)(to - from)) : 0.0;
}

/** Left half (pan -1), 0.3 s of silence, right half (pan +1), as one stereo 48 kHz 24-bit WAV; prints per-half RMS. */
void writeLeftThenRight(Rig& rig, const juce::File& wav, const char* label,
                        const std::vector<int>& chord = {48, 52, 55, 59}) {
    const auto left = rig.renderMaster(-1.0f, 3.0, chord);
    const auto right = rig.renderMaster(1.0f, 3.0, chord);
    const size_t gap = (size_t)(0.3 * synth::test::kFakeDeviceSampleRate);
    const size_t total = left[0].size() + gap + right[0].size();
    juce::AudioBuffer<float> joined(2, (int)total);
    joined.clear();
    for (int ch = 0; ch < 2; ++ch) {
        joined.copyFrom(ch, 0, left[(size_t)ch].data(), (int)left[(size_t)ch].size());
        joined.copyFrom(ch, (int)(left[0].size() + gap), right[(size_t)ch].data(), (int)right[(size_t)ch].size());
    }
    wav.deleteFile();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::FileOutputStream> stream(wav.createOutputStream());
    ASSERT_NE(stream, nullptr) << wav.getFullPathName();
    std::unique_ptr<juce::AudioFormatWriter> writer(
        format.createWriterFor(stream.get(), synth::test::kFakeDeviceSampleRate, 2, 24, {}, 0));
    ASSERT_NE(writer, nullptr);
    stream.release();
    ASSERT_TRUE(writer->writeFromAudioSampleBuffer(joined, 0, joined.getNumSamples()));
    writer.reset();
    const auto db20 = [](double x) { return x > 1e-9 ? 20.0 * std::log10(x) : -180.0; };
    for (int ch = 0; ch < 2; ++ch) {
        const double l = rms(left[(size_t)ch], 0, left[(size_t)ch].size());
        const double r = rms(right[(size_t)ch], 0, right[(size_t)ch].size());
        std::printf("[%s] %s leg: left-pan half RMS %.5f (%.1f dBFS), right-pan half RMS %.5f (%.1f dBFS)\n", label,
                    ch == 0 ? "L" : "R", l, db20(l), r, db20(r));
    }
}
} // namespace

INSTANTIATE_TEST_SUITE_P(Saved, RandombientPanLegs, ::testing::Values(kHandBuilt, kRealProject),
                         [](const auto& info) { return std::string(info.param) == kHandBuilt ? "HandBuilt" : "Real"; });

// Proof clip: the master at strip pan -1 then +1, once as loaded (repair on) and once with the repair undone.
// Runs only with AGENTSYNTH_PROOF_DIR set; writes pan-left-then-right.wav (the chord), pan-left-then-right-c4.wav (one
// held C4, the pitch guard's note), pan-left-then-right-before-fix.wav, and the chord and C4 from the copy of the
// user's own project (real-pan-left-then-right*.wav).
TEST(RandombientPanProof, RendersHardLeftThenHardRightClip) {
    const auto dir = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_PROOF_DIR", {});
    if (dir.isEmpty())
        GTEST_SKIP() << "AGENTSYNTH_PROOF_DIR not set";
    const juce::File out(dir);
    ASSERT_TRUE(out.createDirectory());
    {
        Rig rig;
        ASSERT_NE(rig.mc, nullptr);
        ASSERT_EQ(rig.probes.size(), rig.expectedProbes);
        writeLeftThenRight(rig, out.getChildFile("pan-left-then-right.wav"), "after-fix");
        writeLeftThenRight(rig, out.getChildFile("pan-left-then-right-c4.wav"), "c4", {60});
    }
    {
        Rig rig(kRealProject); // the user's own saved project
        ASSERT_NE(rig.mc, nullptr);
        writeLeftThenRight(rig, out.getChildFile("real-pan-left-then-right.wav"), "real");
        writeLeftThenRight(rig, out.getChildFile("real-pan-left-then-right-c4.wav"), "real-c4", {60});
    }
    {
        Rig rig;
        ASSERT_NE(rig.mc, nullptr);
        ASSERT_EQ(rig.probes.size(), rig.expectedProbes);
        const int removed = rig.removeRightVoiceCables();
        std::printf("[before-fix] removed %d right-leg voice cables\n", removed);
        ASSERT_EQ(removed, 7);
        writeLeftThenRight(rig, out.getChildFile("pan-left-then-right-before-fix.wav"), "before-fix");
    }
}

namespace {
/** Power spectrum (Hann, the last 2^16 samples before `holdEnd`) of one leg. */
struct Spectrum {
    std::vector<double> power;
    double binHz = 0.0;
};
Spectrum spectrumOf(const std::vector<float>& leg, size_t holdEnd) {
    constexpr int order = 16, size = 1 << order;
    juce::dsp::FFT fft(order);
    std::vector<float> buf((size_t)size * 2, 0.0f);
    for (int i = 0; i < size; ++i)
        buf[(size_t)i] = leg[holdEnd - (size_t)size + (size_t)i] *
                         (0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * i / size));
    fft.performFrequencyOnlyForwardTransform(buf.data());
    Spectrum out{{}, synth::test::kFakeDeviceSampleRate / size};
    for (int k = 0; k < size / 2; ++k)
        out.power.push_back((double)buf[(size_t)k] * buf[(size_t)k]);
    return out;
}
double centsOf(const Spectrum& s, size_t bin, double refHz) { return 1200.0 * std::log2(bin * s.binHz / refHz); }
/** Power of `s` from `lo` to `hi` cents of `refHz`. */
double powerBetween(const Spectrum& s, double refHz, double lo, double hi) {
    double sum = 0.0;
    for (size_t k = 1; k < s.power.size(); ++k)
        if (const double c = centsOf(s, k, refHz); c >= lo && c <= hi)
            sum += s.power[k];
    return sum;
}
/** Power-weighted centre, in cents of `refHz`, of both legs within 150 cents of `around`. */
double centreCents(const Spectrum& l, const Spectrum& r, double refHz, double around) {
    double sum = 0.0, weight = 0.0;
    for (size_t k = 1; k < l.power.size(); ++k)
        if (const double c = centsOf(l, k, refHz); std::abs(c - around) <= 150.0) {
            sum += (l.power[k] + r.power[k]) * c;
            weight += l.power[k] + r.power[k];
        }
    return weight > 0.0 ? sum / weight : around;
}
/** Per leg, dB of the power a semitone above the chord's notes (80-120 cents above each note's centre) over the power
 * a semitone below: where the stack's outermost voices sit. A leg that holds the sharp outer voices tilts up. */
std::array<double, 2> outerTilt(const std::array<std::vector<float>, 2>& legs, size_t holdEnd,
                                const std::vector<int>& chord) {
    const auto l = spectrumOf(legs[0], holdEnd), r = spectrumOf(legs[1], holdEnd);
    std::array<double, 2> above{}, below{};
    for (int note : chord) {
        const double hz = 440.0 * std::pow(2.0, (note - 69) / 12.0);
        const double centre = centreCents(l, r, hz, centreCents(l, r, hz, 0.0));
        above[0] += powerBetween(l, hz, centre + 80.0, centre + 120.0);
        above[1] += powerBetween(r, hz, centre + 80.0, centre + 120.0);
        below[0] += powerBetween(l, hz, centre - 120.0, centre - 80.0);
        below[1] += powerBetween(r, hz, centre - 120.0, centre - 80.0);
    }
    return {db(above[0]) - db(below[0]), db(above[1]) - db(below[1])};
}
} // namespace

// Measure: how far each leg leans sharp. A wide unison stack's legs are mirror images: at Unison 7 the left leg holds
// the sharpest voice (+100 cents here) and the right the flattest, so the legs' mean pitch, level and band spectrum
// match while the left sounds brighter. On the user's project the active EQ (+10.7 dB at 258 Hz) boosts the voices a
// semitone above B3 and C4 more than those below, which makes the lean louder. Measured per leg as the power a
// semitone above the held note over the power a semitone below. Width 0 is the control: the legs are then identical.
// The Width 1 assertion records the lean as it stands; a layout that removes it flips that assertion.
TEST_P(RandombientPanLegs, MeasuresWhichWayEachLegLeans) {
    Rig rig(GetParam());
    ASSERT_NE(rig.mc, nullptr);
    const double hold = 3.0;
    const size_t holdEnd = (size_t)(hold * synth::test::kFakeDeviceSampleRate);
    for (const float width : {1.0f, 0.0f}) {
        ASSERT_TRUE(rig.setParam(18, "width", width));
        for (const std::vector<int> notes : {std::vector<int>{60}, std::vector<int>{48, 52, 55, 59}}) {
            if (width != 0.0f && notes.size() != 1 && !printingMeasurements())
                continue; // the wide chord is only printed
            double gap = 0.0;
            const int takes = 4;
            for (int take = 0; take < takes; ++take) {
                const auto tilt = outerTilt(rig.renderMaster(0.0f, hold, notes), holdEnd, notes);
                std::printf("width %.0f, %zu note(s), take %d: tilt left %+.1f dB, right %+.1f dB\n", width,
                            notes.size(), take, tilt[0], tilt[1]);
                gap += (tilt[0] - tilt[1]) / takes;
            }
            if (width == 0.0f)
                EXPECT_LE(std::abs(gap), 0.5)
                    << notes.size() << " note(s): identical legs measured " << gap << " dB apart";
            else if (notes.size() == 1)
                EXPECT_GT(gap, 6.0) << "a held note's left leg no longer leans sharp (" << gap
                                    << " dB): if the layout changed on purpose, assert the legs match here";
        }
    }
}

// Guard: on the copy of the user's saved project, with the strip switched to Whole pan mode, a held C4
// panned hard left and hard right leans the same way on the side it plays: the power a semitone above the note over the
// power a semitone below matches within 1.5 dB. Balance is the control: there a hard pan plays one leg's voices, so the
// left side leans sharp by more than 6 dB (what the user heard as "the right sounds darker").
TEST_P(RandombientPanLegs, HardLeftAndHardRightSoundTheSameInWholePanMode) {
    Rig rig(GetParam());
    ASSERT_NE(rig.mc, nullptr);
    auto* stripNode = rig.byProjectId(25);
    auto* strip = stripNode != nullptr ? dynamic_cast<ChannelStripModule*>(stripNode->getProcessor()) : nullptr;
    ASSERT_NE(strip, nullptr);
    EXPECT_EQ(strip->getStereoPanMode(), synth::StereoPanMode::Balance)
        << "the saved project loads in the default mode";
    ASSERT_TRUE(rig.setParam(18, "width", 1.0f));
    const double hold = 3.0;
    const size_t holdEnd = (size_t)(hold * synth::test::kFakeDeviceSampleRate);
    const std::vector<int> c4 = {60};
    for (const auto mode : {synth::StereoPanMode::Balance, synth::StereoPanMode::Whole}) {
        strip->setStereoPanMode(mode);
        double gap = 0.0, sideDb = 0.0, centreDb = 0.0;
        const int takes = 4;
        for (int take = 0; take < takes; ++take) {
            const auto left = rig.renderMaster(-1.0f, hold, c4);
            const auto right = rig.renderMaster(1.0f, hold, c4);
            std::array<std::vector<float>, 2> centre; // only printed
            if (printingMeasurements())
                centre = rig.renderMaster(0.0f, hold, c4);
            const double leftTilt = outerTilt(left, holdEnd, c4)[0], rightTilt = outerTilt(right, holdEnd, c4)[1];
            std::printf("%s, take %d: hard left leans %+.1f dB, hard right %+.1f dB\n",
                        synth::stereoPanModeToString(mode).toRawUTF8(), take, leftTilt, rightTilt);
            gap += (leftTilt - rightTilt) / takes;
            const auto meanSquare = [&](const std::vector<float>& leg) {
                double sum = 0.0;
                for (size_t i = holdEnd / 2; i < holdEnd; ++i)
                    sum += (double)leg[i] * leg[i];
                return sum / (double)(holdEnd - holdEnd / 2);
            };
            sideDb += db(meanSquare(left[0])) / takes;
            if (printingMeasurements())
                centreDb += db(meanSquare(centre[0]) + meanSquare(centre[1])) / takes;
        }
        std::printf("%s: lean gap %+.1f dB; hard left side %.1f dB\n", synth::stereoPanModeToString(mode).toRawUTF8(),
                    gap, sideDb);
        if (printingMeasurements())
            std::printf("%s: centre (both sides) %.1f dB\n", synth::stereoPanModeToString(mode).toRawUTF8(), centreDb);
        if (mode == synth::StereoPanMode::Balance)
            EXPECT_GT(gap, 6.0) << "control: a balance pan plays one leg, and the left leg leans sharp";
        else
            EXPECT_LE(std::abs(gap), 1.5) << "Whole: hard left and hard right lean " << gap << " dB apart";
    }
}

// Proof clips for the stereo pan mode, from the copy of the user's own project: the held C4 and the chord, hard left
// then hard right, once in Balance (one leg per side) and once in Whole mode (both legs on the side).
// Runs only with AGENTSYNTH_PROOF_DIR set.
TEST(RandombientPanProof, RendersBalanceAndWholePanModeClips) {
    const auto dir = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_PROOF_DIR", {});
    if (dir.isEmpty())
        GTEST_SKIP() << "AGENTSYNTH_PROOF_DIR not set";
    const juce::File out(dir);
    ASSERT_TRUE(out.createDirectory());
    Rig rig(kRealProject);
    ASSERT_NE(rig.mc, nullptr);
    auto* strip = dynamic_cast<ChannelStripModule*>(rig.byProjectId(25)->getProcessor());
    ASSERT_NE(strip, nullptr);
    for (const auto mode : {synth::StereoPanMode::Balance, synth::StereoPanMode::Whole}) {
        strip->setStereoPanMode(mode);
        const auto name = synth::stereoPanModeToString(mode);
        writeLeftThenRight(rig, out.getChildFile("real-" + name + "-c4.wav"), ("real-" + name + "-c4").toRawUTF8(),
                           {60});
        writeLeftThenRight(rig, out.getChildFile("real-" + name + "-chord.wav"), ("real-" + name).toRawUTF8());
    }
}
