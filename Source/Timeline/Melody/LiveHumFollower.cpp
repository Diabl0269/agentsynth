#include "Timeline/Melody/LiveHumFollower.h"

#include <algorithm>
#include <cmath>

namespace synth::melody {

namespace {

// Live settings: a short window (32 ms at 16 kHz) so the first notes arrive quickly, no gate relative to the loudest
// frame (a quiet voice must track), and an absolute gate low enough for a hum a long way from the mic.
PitchTrackerSettings liveSettings() {
    PitchTrackerSettings settings;
    settings.window = 512;
    settings.minHz = 65.0;
    settings.minClarity = 0.7f;
    settings.relativeGateDb = 1000.0f;
    settings.absoluteGateDb = -55.0f;
    return settings;
}

constexpr int kOnsetFrames = 5; // voiced frames in a row, all within kOnsetSpread and not still sliding, start a note
constexpr float kOnsetSpread = 0.4f;      // semitones
constexpr float kOnsetSlide = 0.2f;       // the last two frames' mean may differ this much from the first two's
constexpr int kReleaseFrames = 4;         // unvoiced frames in a row end it
constexpr float kChangeDistance = 0.6f;   // semitones from the sung note before the voice counts as moving
constexpr float kWobbleDistance = 0.35f;  // only frames this close to the sung centre move it (vibrato, drift)
constexpr float kChangeSpread = 0.5f;     // the moving frames agree within this
constexpr float kCentreSmoothing = 0.08f; // the sung centre follows the voice over about 12 frames
constexpr int kChangeFrames = 5;          // and hold for this many frames
constexpr double kMinKeyNoteSec = 0.15;   // shorter notes do not count towards the key

int clampPitch(int pitch) { return std::clamp(pitch, 0, 127); }

// Loudness -45..-12 dBFS onto velocity 60..120, the same ramp as Convert to melody.
int velocityFor(float rmsDb) {
    const double t = std::clamp(((double)rmsDb + 45.0) / 33.0, 0.0, 1.0);
    return (int)std::lround(60.0 + t * 60.0);
}

} // namespace

LiveHumFollower::LiveHumFollower()
    : tracker_(liveSettings()) {
    frames_.reserve(16);
}

void LiveHumFollower::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 1.0 ? sampleRate : 44100.0;
    frames_.reserve(16);
    reset();
}

// The tracker's reset re-sizes buffers to the size they already have, which never reallocates.
void LiveHumFollower::reset() noexcept {
    tracker_.reset(sampleRate_);
    frames_.clear();
    clock_ = 0;
    voicedRun_ = 0;
    unvoicedRun_ = 0;
    sounding_ = false;
    candidateRun_ = 0;
}

void LiveHumFollower::clearKeyWeights() noexcept {
    weights_.fill(0.0);
    ++weightsVersion_;
}

int LiveHumFollower::process(const float* mono, int n, const std::int8_t* snapTable, LiveNoteEvent* out,
                             int maxOut) noexcept {
    int count = 0;
    if (mono == nullptr || out == nullptr)
        return 0;
    for (int i = 0; i < n; ++i) {
        frames_.clear();
        tracker_.push(mono + i, 1, frames_); // one sample at a time, so a frame knows the sample it completed on
        ++clock_;
        for (const auto& frame : frames_)
            onFrame(frame, i, snapTable, out, maxOut, count);
    }
    return count;
}

int LiveHumFollower::release(int sampleOffset, LiveNoteEvent* out, int maxOut) noexcept {
    int count = 0;
    if (sounding_ && maxOut >= 1)
        endNote(sampleOffset, out, count);
    voicedRun_ = 0;
    unvoicedRun_ = 0;
    return count;
}

void LiveHumFollower::onFrame(const PitchFrame& frame, int offset, const std::int8_t* snapTable, LiveNoteEvent* out,
                              int maxOut, int& count) noexcept {
    if (!frame.voiced) {
        voicedRun_ = 0;
        candidateRun_ = 0;
        if (sounding_ && ++unvoicedRun_ >= kReleaseFrames && count < maxOut)
            endNote(offset, out, count);
        return;
    }
    unvoicedRun_ = 0;
    std::rotate(recent_.begin(), recent_.begin() + 1, recent_.end());
    recent_.back() = frame.midi;
    voicedRun_ = std::min(voicedRun_ + 1, 1000);
    onsetLevelDb_ = voicedRun_ == 1 ? frame.rmsDb : std::max(onsetLevelDb_, frame.rmsDb);
    if (maxOut - count < 2)
        return; // no room for an off and an on: this frame decides nothing, the next one retries
    onVoiced(frame, offset, snapTable, out, count);
}

void LiveHumFollower::onVoiced(const PitchFrame& frame, int offset, const std::int8_t* snapTable, LiveNoteEvent* out,
                               int& count) noexcept {
    if (sounding_) {
        trackChange(frame, offset, snapTable, out, count);
        return;
    }
    if (voicedRun_ < kOnsetFrames)
        return;
    std::array<float, kOnsetFrames> last{};
    std::copy(recent_.end() - kOnsetFrames, recent_.end(), last.begin());
    std::sort(last.begin(), last.end());
    if (last.back() - last.front() > kOnsetSpread)
        return;
    // A scoop up to the note still slides: wait for it to settle so the note starts on the pitch it lands on.
    const float slide = 0.5f * (recent_[recent_.size() - 1] + recent_[recent_.size() - 2]) -
                        0.5f * (recent_[recent_.size() - kOnsetFrames] + recent_[recent_.size() - kOnsetFrames + 1]);
    if (std::abs(slide) > kOnsetSlide)
        return;
    start(clampPitch((int)std::lround((double)last[kOnsetFrames / 2])), velocityFor(onsetLevelDb_), offset, snapTable,
          out, count);
}

// While a note sounds: the voice has moved to another semitone only when several frames in a row sit well away from
// the sung one and agree with each other, so vibrato, a scoop or a wobble never re-articulates. onFrame has already
// made room for an off and an on.
void LiveHumFollower::trackChange(const PitchFrame& frame, int offset, const std::int8_t* snapTable, LiveNoteEvent* out,
                                  int& count) noexcept {
    const int rounded = clampPitch((int)std::lround((double)frame.midi));
    // The centre follows only the wobble inside the note: a frame heading for the next semitone must never drag it
    // along, or a half step (E to F) stays under the change distance and is never heard.
    const float distance = std::abs(frame.midi - centre_);
    if (distance <= kChangeDistance) {
        candidateRun_ = 0;
        if (distance <= kWobbleDistance)
            centre_ += kCentreSmoothing * (frame.midi - centre_);
        return;
    }
    if (candidateRun_ == 0 || rounded != candidate_) {
        candidate_ = rounded;
        candidateRun_ = 1;
        candidateLow_ = candidateHigh_ = frame.midi;
        return;
    }
    candidateLow_ = std::min(candidateLow_, frame.midi);
    candidateHigh_ = std::max(candidateHigh_, frame.midi);
    if (candidateHigh_ - candidateLow_ > kChangeSpread) {
        candidate_ = rounded;
        candidateRun_ = 1;
        candidateLow_ = candidateHigh_ = frame.midi;
        return;
    }
    if (++candidateRun_ < kChangeFrames)
        return;

    candidateRun_ = 0;
    closeSegment();
    rawPitch_ = candidate_;
    centre_ = 0.5f * (candidateLow_ + candidateHigh_);
    segmentStart_ = clock_;
    const int next = outputFor(rawPitch_, snapTable);
    if (next == outPitch_)
        return; // snapped onto the same scale note: the instrument keeps sounding
    out[count++] = {offset, false, outPitch_, 0};
    outPitch_ = next;
    out[count++] = {offset, true, outPitch_, velocity_};
}

int LiveHumFollower::outputFor(int rawPitch, const std::int8_t* snapTable) const noexcept {
    return snapTable != nullptr ? clampPitch((int)snapTable[clampPitch(rawPitch)]) : clampPitch(rawPitch);
}

void LiveHumFollower::start(int rawPitch, int velocity, int offset, const std::int8_t* snapTable, LiveNoteEvent* out,
                            int& count) noexcept {
    sounding_ = true;
    rawPitch_ = rawPitch;
    centre_ = recent_.back();
    outPitch_ = outputFor(rawPitch, snapTable);
    velocity_ = velocity;
    candidateRun_ = 0;
    segmentStart_ = clock_;
    out[count++] = {offset, true, outPitch_, velocity_};
}

void LiveHumFollower::endNote(int offset, LiveNoteEvent* out, int& count) noexcept {
    closeSegment();
    out[count++] = {offset, false, outPitch_, 0};
    sounding_ = false;
    candidateRun_ = 0;
}

// The sung semitone just finished: it counts towards the key if it was held long enough.
void LiveHumFollower::closeSegment() noexcept {
    const double seconds = (double)(clock_ - segmentStart_) / sampleRate_;
    if (seconds < kMinKeyNoteSec)
        return;
    weights_[(std::size_t)(rawPitch_ % 12)] += seconds;
    ++weightsVersion_;
}

} // namespace synth::melody
