// MorphVoiceCursors.cpp -- note spotting, shape choice and glide for the per-note modes.
#include "MorphVoiceCursors.h"
#include <cmath>
#include <utility>

namespace synth {

namespace {
constexpr float kStableSemitones = 0.1f;  // a block whose pitch moves less than this is a held note
constexpr float kNewNoteSemitones = 0.5f; // a held pitch this far from the note's is a new note

float semitonesBetween(float a, float b) noexcept { return 12.0f * std::log2(a / b); }
} // namespace

void MorphVoiceCursors::prepare(double sampleRate) noexcept {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    reset();
}

/** The random sequence restarts too, so two renders of the same notes pick the same shapes. */
void MorphVoiceCursors::reset() noexcept {
    voices_ = {};
    random_.setSeed(0x5eed);
}

int MorphVoiceCursors::noteFromHz(float hz) noexcept {
    return juce::jlimit(0, MorphPerNote::kNumKeys - 1, (int)std::lround(69.0f + 12.0f * std::log2(hz / 440.0f)));
}

/** Equal bands of kByPitchLowNote..kByPitchHighNote, lowest band on the leftmost shape. */
int MorphVoiceCursors::shapeByPitch(int note, int count, const int* orderByX) noexcept {
    if (count <= 0)
        return -1;
    constexpr int lo = MorphPerNote::kByPitchLowNote, hi = MorphPerNote::kByPitchHighNote;
    const int clamped = juce::jlimit(lo, hi, note);
    const int band = juce::jmin(count - 1, (clamped - lo) * count / (hi - lo + 1));
    return orderByX != nullptr ? orderByX[band] : band;
}

void MorphVoiceCursors::letGo(Voice& v) noexcept {
    v.shape = -1;
    v.startX = v.x;
    v.startY = v.y;
    v.startZ = v.z;
    v.startExtra = v.extra;
    v.elapsed = 0.0;
}

void MorphVoiceCursors::remapShapes(const int* movedTo, int count) noexcept {
    for (auto& v : voices_) {
        if (v.shape < 0)
            continue;
        const int now = v.shape < count ? movedTo[v.shape] : -1;
        if (now >= 0)
            v.shape = now;
        else
            letGo(v);
    }
}

void MorphVoiceCursors::glideToShared() noexcept {
    for (auto& v : voices_)
        letGo(v);
}

/** No MIDI here, only each voice's Pitch (Hz) and its audio or its gate. A note starts when:
    - the pitch settles (moves less than kStableSemitones across the block) more than kNewNoteSemitones away
      from the note's pitch, or
    - the audio comes back after a silent block; this waits for the pitch to settle when there is one, so a
      Poly MIDI note (whose pitch glides for 5 ms while its sound starts) counts once, with its final pitch.
    A repeat of the same note on the same voice into a module whose input never falls silent is not seen, unless there
    is a gate: then its rise takes the place of the audio coming back. A pitch that moves while the gate is still down
    belongs to the note that gate is about to start, so that rise does not start a second one. */
bool MorphVoiceCursors::detectNote(Voice& v, const VoiceInput& in, int& note) noexcept {
    if (in.hasGate) {
        if (in.gateRose && !std::exchange(v.startedByPitch, false))
            v.pendingOnset = true;
    } else if (in.audible && !v.wasAudible)
        v.pendingOnset = true;
    v.wasAudible = in.audible;

    // A voice's first note rises from a pitch of 0 (Poly MIDI glides its pitch up from rest), so a block that
    // starts at 0 and ends on a pitch has one but is not yet settled.
    const bool hasPitch = in.pitchEndHz > 0.0f;
    const bool stable = hasPitch && in.pitchStartHz > 0.0f &&
                        std::abs(semitonesBetween(in.pitchEndHz, in.pitchStartHz)) < kStableSemitones;
    const bool moved =
        stable && (v.noteHz <= 0.0f || std::abs(semitonesBetween(in.pitchEndHz, v.noteHz)) > kNewNoteSemitones);
    const bool fire = moved || (v.pendingOnset && (stable || !hasPitch));
    if (!fire)
        return false;
    if (in.hasGate && !in.gateRose && !in.gateHigh && !v.pendingOnset)
        v.startedByPitch = true;
    v.pendingOnset = false;
    if (stable)
        v.noteHz = in.pitchEndHz;
    note = stable ? noteFromHz(in.pitchEndHz) : -1;
    return true;
}

/** Random never repeats the voice's previous shape when there is another to go to, so every new note is heard
    to move. */
int MorphVoiceCursors::pickShape(const Voice& v, int note, const Settings& settings, const ShapeMap& map) noexcept {
    using Mode = MorphPerNote::Mode;
    switch (settings.mode) {
    case Mode::ByHand: {
        if (note < 0 || settings.keys == nullptr)
            return -1;
        const int shape = settings.keys[note];
        return shape >= 0 && shape < map.count ? shape : -1;
    }
    case Mode::ByPitch:
        return note < 0 ? -1 : shapeByPitch(note, map.count, map.orderByX);
    case Mode::Random: {
        if (map.count <= 1)
            return map.count - 1;
        if (v.shape < 0 || v.shape >= map.count)
            return random_.nextInt(map.count);
        const int pick = random_.nextInt(map.count - 1);
        return pick >= v.shape ? pick + 1 : pick;
    }
    case Mode::Off:
    default:
        return -1;
    }
}

/** A note glides linearly in time from where the voice's cursor was to its shape: progress = time since the note
    started / (smoothness x kMaxGlideSeconds), counted at the block's end so smoothness 0 lands in the note's first
    block. The target is read every block, so dragging the shape (or Morph X/Y, for a note with no shape) moves a
    held note with it. A shape index that no longer exists (the shape was deleted) aims at the shared cursor. */
void MorphVoiceCursors::update(const VoiceInput* in, int numVoices, int numSamples, const Settings& settings,
                               const ShapeMap& map, float sharedX, float sharedY, float sharedZ,
                               const ExtraValues& sharedExtra) noexcept {
    const double glideSamples =
        (double)juce::jlimit(0.0f, 1.0f, settings.smoothness) * MorphPerNote::kMaxGlideSeconds * sampleRate_;
    for (int i = 0; i < juce::jmin(numVoices, kMaxVoices); ++i) {
        Voice& v = voices_[(size_t)i];
        v.noteStarted = false;
        int note = -1;
        if (detectNote(v, in[i], note)) {
            if (!v.engaged) {
                v.x = sharedX;
                v.y = sharedY;
                v.z = sharedZ;
                v.extra = sharedExtra;
            }
            v.shape = pickShape(v, note, settings, map);
            v.note = note;
            v.startX = v.x;
            v.startY = v.y;
            v.startZ = v.z;
            v.startExtra = v.extra;
            v.elapsed = 0.0;
            v.engaged = true;
            v.noteStarted = true;
        }
        if (!v.engaged) {
            v.x = sharedX;
            v.y = sharedY;
            v.z = sharedZ;
            v.extra = sharedExtra;
            continue;
        }
        v.elapsed += numSamples;
        const bool onShape = v.shape >= 0 && v.shape < map.count;
        const float tx = onShape ? map.x[v.shape] : sharedX;
        const float ty = onShape ? map.y[v.shape] : sharedY;
        const float tz = onShape ? (map.z != nullptr ? map.z[v.shape] : 0.5f) : sharedZ;
        const float t = glideSamples <= 0.0 ? 1.0f : (float)juce::jmin(1.0, v.elapsed / glideSamples);
        v.x = v.startX + (tx - v.startX) * t;
        v.y = v.startY + (ty - v.startY) * t;
        v.z = v.startZ + (tz - v.startZ) * t;
        for (size_t k = 0; k < v.extra.size(); ++k) {
            const float target = !onShape ? sharedExtra[k] : (map.extra[k] != nullptr ? map.extra[k][v.shape] : 0.5f);
            v.extra[k] = v.startExtra[k] + (target - v.startExtra[k]) * t;
        }
    }
}

} // namespace synth
