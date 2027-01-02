// SamplerChordVoices.cpp -- one grain cloud per held note for the Sampler's Granular chords.
//
// Every voice has its own envelope (the same ramps as the single cloud: 64 samples up, kGranularReleaseSeconds down),
// so a note start, a release, a steal and a mode switch all fade rather than click. Grains keep spawning while a
// voice sounds, so a release is the cloud fading and not just its last grains' tails. A stolen voice keeps its envelope
// where it is and its sounding grains (they carry their own pitch and window), so the old note's grains finish under
// the new note's first ones.
#include "Modules/Sampler/SamplerChordVoices.h"
#include "Modules/Sampler/SamplerGrainFeed.h"
#include <juce_core/juce_core.h>

namespace synth::sampler {

namespace {
constexpr float kChordAttackStep = 1.0f / 64.0f;
}

void ChordVoices::reset() noexcept {
    for (auto& v : voices) {
        v.note = -1;
        v.envelope = 0.0f;
        v.target = 0.0f;
        v.scanOffset = 0.0;
        v.cloud.reset();
    }
}

void ChordVoices::setReporter(GrainFeed& feed) noexcept {
    for (int i = 0; i < kMaxVoices; ++i)
        voices[(size_t)i].cloud.setReporter(&feed, i + 1);
}

void ChordVoices::publish(GrainFeed& feed, double position, double regionEnd, double regionLength,
                          double length) const noexcept {
    for (int i = 0; i < kMaxVoices; ++i) {
        const auto& v = voices[(size_t)i];
        feed.publishVoice(i + 1, grainReadCentre(position, v.scanOffset, regionEnd, regionLength, length),
                          v.sounding() ? v.envelope : 0.0f);
    }
}

// Same note first (a retrigger), then a silent voice, then the oldest releasing one, then the oldest held one.
ChordVoices::Voice& ChordVoices::voiceFor(int note) noexcept {
    for (auto& v : voices)
        if (v.note == note && v.sounding())
            return v;
    for (auto& v : voices)
        if (!v.sounding())
            return v;
    Voice* oldest = nullptr;
    for (auto& v : voices)
        if (v.target <= 0.0f && (oldest == nullptr || v.age < oldest->age))
            oldest = &v;
    if (oldest != nullptr)
        return *oldest;
    oldest = &voices[0];
    for (auto& v : voices)
        if (v.age < oldest->age)
            oldest = &v;
    return *oldest;
}

void ChordVoices::noteOn(int note) noexcept {
    Voice& v = voiceFor(note);
    if (!v.sounding())
        v.cloud.reset();
    v.note = note;
    v.target = 1.0f;
    v.scanOffset = 0.0;
    v.cachedSemis = 1.0e9; // a new note: recompute the read rate
    v.age = ++ageCounter;
    v.cloud.restartClock();
}

void ChordVoices::releaseNotesNotIn(const std::bitset<128>& held) noexcept {
    for (auto& v : voices)
        if (v.target > 0.0f && (v.note < 0 || !held.test((size_t)v.note)))
            v.target = 0.0f;
}

void ChordVoices::releaseAll() noexcept {
    for (auto& v : voices)
        v.target = 0.0f;
}

int ChordVoices::heldCount() const noexcept {
    int n = 0;
    for (const auto& v : voices)
        n += v.target > 0.0f ? 1 : 0;
    return n;
}

bool ChordVoices::isHeld(int note) const noexcept {
    for (const auto& v : voices)
        if (v.note == note && v.target > 0.0f)
            return true;
    return false;
}

bool ChordVoices::anySounding() const noexcept {
    for (const auto& v : voices)
        if (v.sounding())
            return true;
    return false;
}

double ChordVoices::newestScanOffset() const noexcept {
    const Voice* newest = nullptr;
    for (const auto& v : voices)
        if (v.sounding() &&
            (newest == nullptr || (v.target > newest->target) || (v.target == newest->target && v.age > newest->age)))
            newest = &v;
    return newest != nullptr ? newest->scanOffset : 0.0;
}

float ChordVoices::render(const ChordFrame& frame, juce::Random& spray, juce::Random& motion, float& left,
                          float& right) noexcept {
    float envelopeSum = 0.0f;
    for (auto& v : voices) {
        if (!v.sounding())
            continue;
        renderVoice(v, frame, spray, motion, left, right);
        envelopeSum += v.envelope;
        if (!v.sounding()) { // faded out: its grains are silent from here on
            v.cloud.reset();
            v.note = -1;
        }
    }
    return envelopeSum;
}

// The read rate is cached per voice and recomputed only when the semitone offset moves (a new note, a knob or CV
// change), so a held chord pays no std::pow per sample.
void ChordVoices::renderVoice(Voice& v, const ChordFrame& frame, juce::Random& spray, juce::Random& motion, float& left,
                              float& right) noexcept {
    const double semis = frame.semisWithoutNote + (double)v.note;
    if (semis != v.cachedSemis) {
        v.cachedSemis = semis;
        v.increment = std::pow(2.0, semis / 12.0) * frame.rateRatio;
    }

    if (!frame.emptyRegion) {
        GrainSpawn next = frame.spawn;
        next.increment = frame.reverse ? -v.increment : v.increment;
        next.scanOffset = v.scanOffset;
        next.heldNote = v.note;
        v.cloud.tick(next, frame.density, frame.sampleRate, spray, motion);
    }

    float l = 0.0f, r = 0.0f;
    v.cloud.render(frame.srcL, frame.srcR, frame.sampleFrames, frame.spawn.regionEnd, l, r);

    v.scanOffset = advanceScan(v.scanOffset, frame.scanStep, frame.spawn.regionLength);

    if (v.envelope < v.target)
        v.envelope = juce::jmin(v.target, v.envelope + kChordAttackStep);
    else if (v.envelope > v.target)
        v.envelope = juce::jmax(v.target, v.envelope - frame.releaseStep);

    left += l * v.envelope;
    right += r * v.envelope;
}

} // namespace synth::sampler
