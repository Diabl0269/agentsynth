// ADSR Min Length: a quicker key press or gate releases only once the note has played that long, counted in samples.

#include "ADSRTestFixture.h"

#include <algorithm>
#include <vector>

namespace {

constexpr double kLengthRate = 44100.0;
constexpr int kLength = 4410; // 100 ms
constexpr float kLengthSeconds = 0.1f;
constexpr int kThresholdCvChannel = 8;
constexpr int kMinLengthCvChannel = 15;

struct FakePlayHead : juce::AudioPlayHead {
    bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(playing);
        info.setBpm(120.0);
        return info;
    }
};

// Events and gate spans are in absolute samples, so the same script renders at any block size.
struct Script {
    std::vector<std::pair<int, juce::MidiMessage>> midi;
    struct Gate {
        int voice, from, to;
    };
    std::vector<Gate> gates;
    float lengthCv = 0.0f;
    int stopAt = -1; // the transport plays until this sample (a block start), then stops

    Script& on(int at, int note = 60) {
        midi.emplace_back(at, juce::MidiMessage::noteOn(1, note, (juce::uint8)100));
        return *this;
    }
    Script& off(int at, int note = 60) {
        midi.emplace_back(at, juce::MidiMessage::noteOff(1, note));
        return *this;
    }
    Script& key(int from, int length, int note = 60) { return on(from, note).off(from + length, note); }
    Script& send(int at, const juce::MidiMessage& message) {
        midi.emplace_back(at, message);
        return *this;
    }
    Script& gate(int from, int length, int voice = 0) {
        gates.push_back({voice, from, from + length});
        return *this;
    }
};

struct LengthRig {
    ADSRModule adsr;
    FakePlayHead playHead;

    explicit LengthRig(float minLength, bool poly = false, bool legato = false) {
        setFloat(adsr, "velocity", 0.0f);
        setFloat(adsr, "attack", 0.05f);
        setFloat(adsr, "decay", 0.05f);
        setFloat(adsr, "sustain", 0.5f);
        setFloat(adsr, "release", 0.02f);
        setFloat(adsr, "minLength", minLength);
        setPoly(adsr, poly);
        setBoolParam(adsr, "legato", legato);
    }

    /** Renders `total` samples and returns voice `voice`'s envelope. */
    std::vector<float> render(const Script& script, int total, int block = 512, int voice = 0) {
        adsr.setPlayHead(&playHead);
        adsr.prepareToPlay(kLengthRate, block);
        std::vector<float> out;
        for (int start = 0; start < total; start += block) {
            const int n = std::min(block, total - start);
            playHead.playing = script.stopAt >= 0 && start < script.stopAt;
            juce::AudioBuffer<float> buffer(adsr.getTotalNumOutputChannels(), n);
            buffer.clear();
            for (const auto& g : script.gates)
                for (int i = std::max(g.from, start); i < std::min(g.to, start + n); ++i)
                    buffer.setSample(g.voice, i - start, 1.0f);
            if (script.lengthCv != 0.0f)
                juce::FloatVectorOperations::fill(buffer.getWritePointer(kMinLengthCvChannel), script.lengthCv, n);
            juce::MidiBuffer midi;
            for (const auto& [at, message] : script.midi)
                if (at >= start && at < start + n)
                    midi.addEvent(message, at - start);
            adsr.processBlock(buffer, midi);
            out.insert(out.end(), buffer.getReadPointer(voice), buffer.getReadPointer(voice) + n);
        }
        return out;
    }
};

std::vector<float> run(float minLength, const Script& script, int total = 16000, int block = 512, bool poly = false,
                       int voice = 0, bool legato = false) {
    LengthRig rig(minLength, poly, legato);
    return rig.render(script, total, block, voice);
}

// The envelope a LengthRig's settings give when it is triggered at each of `ons` and released at `off`: the reference
// for cases no key or gate script can express, where a second trigger lands before the first was ever released.
std::vector<float> generated(const std::vector<int>& ons, int off, int total = 16000) {
    LengthRig rig(0.0f);
    const auto value = [&rig](const char* id) { return floatParam(rig.adsr, id)->get(); };
    synth::EnvelopeParameters ep;
    ep.attack = value("attack");
    ep.hold = value("hold");
    ep.decay = value("decay");
    ep.sustain = value("sustain");
    ep.release = value("release");
    ep.attackCurve = value("attackCurve");
    ep.decayCurve = value("decayCurve");
    ep.releaseCurve = value("releaseCurve");
    synth::EnvelopeGenerator envelope;
    envelope.setSampleRate(kLengthRate);
    std::vector<float> out;
    for (int i = 0; i < total; ++i) {
        if (std::find(ons.begin(), ons.end(), i) != ons.end())
            envelope.noteOn();
        if (i == off)
            envelope.noteOff();
        out.push_back(envelope.getNextSample(ep));
    }
    return out;
}

// Sample-exact equality, naming the first sample that differs.
void expectSame(const std::vector<float>& actual, const std::vector<float>& expected) {
    ASSERT_EQ(actual.size(), expected.size());
    const auto diff = std::mismatch(actual.begin(), actual.end(), expected.begin());
    EXPECT_EQ(diff.first, actual.end()) << "first difference at sample " << (diff.first - actual.begin());
}

} // namespace

TEST(ADSRMinLength, IsZeroByDefaultAndReadsAsATime) {
    ADSRModule adsr;
    auto* p = floatParam(adsr, "minLength");
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(p->get(), 0.0f);
    const juce::AudioProcessorParameter& host = *p; // the text conversions are public on the base only
    EXPECT_EQ(p->getCurrentValueAsText(), floatParam(adsr, "hold")->getCurrentValueAsText());
    EXPECT_EQ(host.getText(p->convertTo0to1(0.25f), 0), "250 ms");
}

// Off must be the envelope as it was: attack at the note-on's sample, release at the note-off's.
TEST(ADSRMinLength, OffReleasesOnTheNoteOffSample) {
    expectSame(run(0.0f, Script().key(100, 700)), generated({100}, 800));
}

TEST(ADSRMinLength, AQuickTapPlaysAsAKeyHeldForTheLengthAtAnyBlockSize) {
    const auto held = run(0.0f, Script().key(100, kLength));
    for (int block : {1, 64, 512, 4096}) {
        SCOPED_TRACE(block);
        for (int tap : {0, 1, 882, 3087, kLength}) {
            SCOPED_TRACE(tap);
            Script script;
            script.on(100).off(100 + tap);
            expectSame(run(kLengthSeconds, script, 16000, block), held);
        }
    }
}

TEST(ADSRMinLength, AKeyHeldLongerThanTheLengthIsUnchanged) {
    const auto script = Script().key(100, 9000);
    expectSame(run(kLengthSeconds, script), run(0.0f, script));
}

TEST(ADSRMinLength, TappingTheSameKeyAgainIsNotCutByTheFirstTapsRelease) {
    // Second tap inside the first one's minimum: one release, a full length after the second press.
    const auto out = run(kLengthSeconds, Script().key(0, 200).key(2000, 200));
    expectSame(out, generated({0, 2000}, 2000 + kLength));
}

TEST(ADSRMinLength, AGateTapPlaysTheFullLengthAndAGateRetriggerRestartsIt) {
    expectSame(run(kLengthSeconds, Script().gate(100, 200)), run(0.0f, Script().gate(100, kLength)));
    expectSame(run(kLengthSeconds, Script().gate(0, 200).gate(2000, 200)), generated({0, 2000}, 2000 + kLength));
}

TEST(ADSRMinLength, ALegatoOverlapKeepsTheFirstNotesLengthAndATapAfterKeyUpRetriggers) {
    const auto legato = [](float length, const Script& s) { return run(length, s, 16000, 512, false, 0, true); };
    // Overlapping: B neither retriggers nor restarts the minimum, which is counted from A.
    expectSame(legato(kLengthSeconds, Script().on(0).on(100, 64).off(200, 64).off(300)),
               legato(0.0f, Script().key(0, kLength)));
    // B after A is up is a new note, even though A's envelope was still being held open.
    expectSame(legato(kLengthSeconds, Script().key(0, 200).key(2000, 200, 64)), generated({0, 2000}, 2000 + kLength));
}

TEST(ADSRMinLength, PolyVoicesKeepTheirOwnLength) {
    const auto script = Script().gate(0, 100, 0).gate(1000, 100, 1);
    expectSame(run(kLengthSeconds, script, 16000, 512, true, 0),
               run(0.0f, Script().gate(0, kLength, 0), 16000, 512, true, 0));
    expectSame(run(kLengthSeconds, script, 16000, 512, true, 1),
               run(0.0f, Script().gate(1000, kLength, 1), 16000, 512, true, 1));
}

// A stolen (or reused) voice drops its gate for Poly MIDI's 1 ms gap and rises again: the new note's length counts.
TEST(ADSRMinLength, AStolenPolyVoiceRestartsTheLengthForTheNewNote) {
    const auto out = run(kLengthSeconds, Script().gate(0, 2000).gate(2044, 100), 16000, 512, true);
    expectSame(out, generated({0, 2044}, 2044 + kLength));
}

TEST(ADSRMinLength, StoppingTheTransportEndsTheNoteAtOnce) {
    Script script;
    script.on(0).off(200);
    script.stopAt = 1024;
    expectSame(run(kLengthSeconds, script), run(0.0f, Script().on(0).off(1024)));

    Script gate;
    gate.gate(0, 200);
    gate.stopAt = 1024;
    expectSame(run(kLengthSeconds, gate, 16000, 512, true), run(0.0f, Script().gate(0, 1024), 16000, 512, true));
}

// With the transport at rest (never started) a live tap still gets the whole length: only the stop itself cuts.
TEST(ADSRMinLength, ATapWithTheTransportStoppedStillGetsTheLength) {
    Script script;
    script.on(2048).off(2100);
    script.stopAt = 1024;
    expectSame(run(kLengthSeconds, script), run(0.0f, Script().key(2048, kLength)));
}

TEST(ADSRMinLength, AllNotesOffAndAllSoundOffEndTheNoteAtOnce) {
    for (const auto& panic : {juce::MidiMessage::allNotesOff(1), juce::MidiMessage::allSoundOff(1)}) {
        SCOPED_TRACE(panic.getControllerNumber());
        expectSame(run(kLengthSeconds, Script().key(0, 200).send(1500, panic)), run(0.0f, Script().key(0, 1500)));
        // With the key still down, the panic releases it now.
        expectSame(run(kLengthSeconds, Script().on(0).send(1500, panic)), run(0.0f, Script().key(0, 1500)));
        expectSame(run(kLengthSeconds, Script().gate(0, 200).send(1500, panic), 16000, 512, true),
                   run(0.0f, Script().gate(0, 1500), 16000, 512, true));
    }
}

// The envelope has never listened to the sustain pedal; a minimum length does not change that.
TEST(ADSRMinLength, TheSustainPedalChangesNothing) {
    Script pedal;
    pedal.send(0, juce::MidiMessage::controllerEvent(1, 64, 127)).key(10, 200);
    pedal.send(6000, juce::MidiMessage::controllerEvent(1, 64, 0));
    expectSame(run(kLengthSeconds, pedal), run(kLengthSeconds, Script().key(10, 200)));
}

TEST(ADSRMinLength, APressAndReleaseOnTheSameSampleIsANoteOfTheLength) {
    expectSame(run(kLengthSeconds, Script().on(100).off(100)), run(0.0f, Script().key(100, kLength)));
}

TEST(ADSRMinLength, TheCvJackMovesTheLength) {
    Script script;
    script.on(0).off(200);
    script.lengthCv = 0.02f; // normalised: 2 % of the 0-5 s range
    expectSame(run(0.0f, script), run(0.0f, Script().key(0, kLength)));
}
