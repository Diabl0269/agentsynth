#pragma once

// Drives one Drum Sequencer the way the graph does: tick the transport, fill its cable channels, process a block. Every
// block's MIDI goes through a held-note count, so any test can end by asking whether a note was left hanging.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/DrumSequencer/DrumSequencerModule.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TransportService.h"
#include <algorithm>
#include <array>
#include <functional>
#include <gtest/gtest.h>
#include <map>
#include <tuple>
#include <vector>

namespace drumseqtest {

namespace ids = synth::drum_sequencer_ids;

inline constexpr double kRate = 48000.0;
inline constexpr int kBeat = 24000; // samples per beat at 120 BPM
inline constexpr int kBar = 4 * kBeat;
inline constexpr int kKick = 36, kSnare = 38, kHat = 42;

/** One note edge at its sample since the first rendered block. */
struct Hit {
    juce::int64 sample = 0;
    int pitch = 0;
    int velocity = 0; // 0 for a note-off
    bool operator==(const Hit&) const = default;
    bool operator<(const Hit& o) const {
        return std::tie(sample, pitch, velocity) < std::tie(o.sample, o.pitch, o.velocity);
    }
};
using Hits = std::vector<Hit>;

inline std::ostream& operator<<(std::ostream& out, const Hit& hit) {
    return out << "{" << hit.sample << ": " << hit.pitch << " v" << hit.velocity << "}";
}

inline Hits onsOf(const Hits& all, int pitch = -1) {
    Hits out;
    std::copy_if(all.begin(), all.end(), std::back_inserter(out),
                 [pitch](const Hit& h) { return h.velocity > 0 && (pitch < 0 || h.pitch == pitch); });
    return out;
}

inline std::vector<juce::int64> samplesOf(const Hits& hits) {
    std::vector<juce::int64> out;
    for (const auto& h : hits)
        out.push_back(h.sample);
    return out;
}

inline Hits sorted(Hits hits) {
    std::sort(hits.begin(), hits.end());
    return hits;
}

/** A drum clip edited through the document, so its settings carry the grid they were written on. */
struct PatternDoc {
    synth::TimelineDoc doc;
    synth::TrackId track = doc.addTrack(synth::TrackKind::Midi, "Drums");
    synth::ClipId clip;

    explicit PatternDoc(double lengthBeats = 4.0)
        : clip(doc.addClip(track, 0.0, lengthBeats, "Beat")) {}

    synth::NoteId add(double beat, int pitch, int velocity = 100, double lengthBeats = 0.1) {
        synth::MidiNote note;
        note.startBeat = beat;
        note.lengthBeats = lengthBeats;
        note.pitch = pitch;
        note.velocity = velocity;
        return doc.addNote(clip, note);
    }
    const synth::Clip& get() const { return *doc.getClip(clip); }
};

/** Kick on every beat, snare on 2 and 4, hats on the eighths: one bar. */
inline synth::Clip basicBeat() {
    PatternDoc p;
    for (int beat = 0; beat < 4; ++beat)
        p.add(beat, kKick, beat == 0 ? 127 : 105);
    p.add(1.0, kSnare, 110);
    p.add(3.0, kSnare, 110);
    for (int eighth = 0; eighth < 8; ++eighth)
        p.add(eighth * 0.5, kHat, eighth % 2 == 0 ? 90 : 60);
    return p.get();
}

struct Rig {
    synth::TransportService transport;
    synth::DrumSequencerModule seq;
    int block;
    juce::int64 position = 0;
    Hits hits;
    std::map<int, int> held;
    int strayOffs = 0;
    std::array<float, synth::DrumSequencerModule::kModTargets.size()> cables{};

    explicit Rig(int blockSize = 512)
        : block(blockSize) {
        transport.prepare(kRate, block);
        seq.setPlayHead(&transport);
        seq.prepareToPlay(kRate, block);
        set(ids::kRun, 1.0f);
    }

    void set(const char* id, float value) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&seq, id));
        ASSERT_NE(p, nullptr) << id;
        p->setValueNotifyingHost(p->convertTo0to1(value));
    }
    void follow() { set(ids::kSync, 1.0f); }

    /** Sets a constant cable on one knob's own channel. */
    void cable(const char* id, float value) {
        for (std::size_t i = 0; i < cables.size(); ++i)
            if (juce::String(synth::DrumSequencerModule::kModTargets[i].paramId) == id)
                cables[i] = value;
    }

    /** Renders one block and returns its events. */
    Hits renderBlock(int numSamples = 0) {
        const int n = numSamples > 0 ? numSamples : block;
        transport.tick(n);
        juce::AudioBuffer<float> buffer((int)cables.size(), n);
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            juce::FloatVectorOperations::fill(buffer.getWritePointer(ch), cables[(std::size_t)ch], n);
        juce::MidiBuffer midi;
        seq.processBlock(buffer, midi);
        EXPECT_EQ(buffer.getMagnitude(0, n), 0.0f) << "a cable must not leave the module as sound";
        Hits out;
        for (const auto meta : midi) {
            const auto message = meta.getMessage();
            const Hit hit{position + meta.samplePosition, message.getNoteNumber(),
                          message.isNoteOn() ? (int)message.getVelocity() : 0};
            EXPECT_TRUE(message.isNoteOnOrOff()) << message.getDescription();
            if (message.isNoteOn())
                ++held[hit.pitch];
            else if (--held[hit.pitch] < 0)
                ++strayOffs;
            out.push_back(hit);
            hits.push_back(hit);
        }
        position += n;
        return out;
    }

    /** Renders up to exactly `sample`; `beforeBlock` may move controls. */
    void renderTo(juce::int64 sample, const std::function<void()>& beforeBlock = {}) {
        while (position < sample) {
            if (beforeBlock)
                beforeBlock();
            renderBlock((int)std::min<juce::int64>(block, sample - position));
        }
    }

    int numHeld() const {
        int n = 0;
        for (const auto& [pitch, count] : held)
            n += count;
        return n;
    }
    void expectNothingHangs() const {
        EXPECT_EQ(numHeld(), 0);
        EXPECT_EQ(strayOffs, 0);
    }
};

} // namespace drumseqtest
