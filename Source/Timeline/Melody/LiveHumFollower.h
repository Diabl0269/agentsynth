// Follows a hummed or sung line live: mono audio in, note on/off events out, a fraction of a second behind the voice.
// Causal (it never looks ahead, unlike NoteCutter), pure DSP with no JUCE or document types, and realtime-safe:
// process() and release() allocate nothing after prepare(). It sits on PitchTracker and holds the one sounding note.
#pragma once

#include "Timeline/Melody/PitchTracker.h"

#include <array>
#include <cstdint>
#include <vector>

namespace synth::melody {

/** One note edge; `sampleOffset` is inside the block (or at the offset given to release()). */
struct LiveNoteEvent {
    int sampleOffset = 0;
    bool noteOn = false;
    int pitch = 0;
    int velocity = 0;
};

class LiveHumFollower {
public:
    LiveHumFollower();

    /** Sets the sample rate and sizes the tracker. May allocate: call it off the audio thread. */
    void prepare(double sampleRate);
    /** Forgets all audio and the sounding note (call release() first if one is owed). Keeps the key weights. */
    void reset() noexcept;
    void clearKeyWeights() noexcept;

    /** Feeds `n` mono samples; writes at most `maxOut` note edges, in time order, and returns how many. With a
     *  `snapTable` (128 entries, MusicalScale::snapTable) every note is moved onto the scale. A note change is an off
     *  then an on at the same offset. */
    int process(const float* mono, int n, const std::int8_t* snapTable, LiveNoteEvent* out, int maxOut) noexcept;
    /** Ends the sounding note at `sampleOffset`: one note-off, or nothing when none sounds. */
    int release(int sampleOffset, LiveNoteEvent* out, int maxOut) noexcept;

    /** The sounding note's pitch, or -1. */
    int soundingPitch() const noexcept { return sounding_ ? outPitch_ : -1; }

    /** Seconds each pitch class C..B was sung (as sung, never snapped), counting only notes held 0.15 s or more. */
    const std::array<double, 12>& keyWeights() const noexcept { return weights_; }
    /** Changes whenever keyWeights() does. */
    std::uint32_t keyWeightsVersion() const noexcept { return weightsVersion_; }

private:
    static constexpr int kRecent = 8;

    void onFrame(const PitchFrame& frame, int offset, const std::int8_t* snapTable, LiveNoteEvent* out, int maxOut,
                 int& count) noexcept;
    void onVoiced(const PitchFrame& frame, int offset, const std::int8_t* snapTable, LiveNoteEvent* out, int maxOut,
                  int& count) noexcept;
    void trackChange(const PitchFrame& frame, int offset, const std::int8_t* snapTable, LiveNoteEvent* out, int maxOut,
                     int& count) noexcept;
    void start(int rawPitch, int velocity, int offset, const std::int8_t* snapTable, LiveNoteEvent* out,
               int& count) noexcept;
    void endNote(int offset, LiveNoteEvent* out, int& count) noexcept;
    void closeSegment() noexcept;
    int outputFor(int rawPitch, const std::int8_t* snapTable) const noexcept;

    PitchTracker tracker_;
    std::vector<PitchFrame> frames_;
    double sampleRate_ = 44100.0;
    std::int64_t clock_ = 0; // input samples since reset()

    std::array<float, kRecent> recent_{}; // the last voiced frames' pitches, newest last
    int voicedRun_ = 0;                   // consecutive voiced frames
    int unvoicedRun_ = 0;                 // consecutive unvoiced frames while a note sounds
    float onsetLevelDb_ = -100.0f;

    bool sounding_ = false;
    float centre_ = 0.0f; // the voice's smoothed pitch while the note sounds; a change is measured from it
    int rawPitch_ = 0;    // the sung semitone the note follows
    int outPitch_ = 0;    // what was sent (rawPitch_ after snapping)
    int velocity_ = 0;
    int candidate_ = 0;    // a different semitone the voice may be moving to
    int candidateRun_ = 0; // frames in a row on it
    float candidateLow_ = 0.0f;
    float candidateHigh_ = 0.0f;
    std::int64_t segmentStart_ = 0; // clock_ when rawPitch_ began

    std::array<double, 12> weights_{};
    std::uint32_t weightsVersion_ = 0;
};

} // namespace synth::melody
