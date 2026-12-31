#pragma once

#include "Modules/ModulationLaws.h"
#include "Music/PitchMovementSnap.h"
#include <array>
#include <atomic>
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>

namespace synth {

struct MusicalScale; // Music/MusicalScale.h

namespace pitch_key_ids {
inline constexpr const char* kSwitch = "songKey";
inline constexpr const char* kFollow = "followSongKey";
inline constexpr const char* kRoot = "scaleRoot";
inline constexpr const char* kScale = "scale";
inline constexpr const char* kCustomMask = "scaleNotes";
} // namespace pitch_key_ids

/** The Song key switch of a sound module's pitch: while it is on, what moves the pitch by itself lands on the song key
 *  or on the module's own key. It owns the five parameters behind the switch and the key a block plays in.
 *  docs/modules/pitch-in-key.md. */
class PitchKeySwitch {
public:
    /** `pitchParamId` is the knob the switch belongs to; its cable moves the pitch `semitonesPerCv`. */
    PitchKeySwitch(const char* pitchParamId, float semitonesPerCv)
        : pitchParamId_(pitchParamId)
        , semitonesPerCv_(semitonesPerCv) {}
    const char* pitchParamId() const noexcept { return pitchParamId_; }
    float semitonesPerCv() const noexcept { return semitonesPerCv_; }

    /** Adds the parameters to `module`; call it after the module's own ones, so their order never changes. */
    void addParametersTo(juce::AudioProcessor& module);

    /** The switch does nothing while `applies` is false (the Oscillator's Fixed rate has no note), and its tooltip then
     *  gives `whyNot`. Set once, by the module's constructor; `applies` is called on any thread. */
    void onlyWhile(std::function<bool()> applies, const char* whyNot) {
        applies_ = std::move(applies);
        whyNot_ = whyNot;
    }
    /** Any thread: empty while the switch can do something, else why it does nothing now. */
    const char* idleReason() const { return applies_ == nullptr || applies_() ? "" : whyNot_; }

    /** Audio thread, once per block: reads the switch and the key. A playhead that is not ours has no song key. */
    void beginBlock(juce::AudioPlayHead* playHead) noexcept;
    /** Audio thread: the key this block's movement lands on; inactive when off or when there is no key. */
    const PitchKey& key() const noexcept { return key_; }
    /** Audio thread: key(), or null while it is inactive. */
    const PitchKey* activeKey() const noexcept { return key_.active ? &key_ : nullptr; }
    /** Audio thread: the held note read off poly voice `voice`'s Pitch cable. */
    HeldPitch& heldOn(int voice) noexcept { return held_[(size_t)voice]; }
    /** Audio thread: the note the last movement was measured from, for the card's marks. */
    void noteHeld(int note) noexcept { heldNote_.store(note, std::memory_order_relaxed); }

    /** Audio thread, for a sound that reads its pitch once, at the strike of `note`: the knob at `knob`, plus how far
     * its cable moved it to `moved`, landed on the key. */
    float landStrike(int note, float knob, float moved) noexcept {
        noteHeld(note);
        return key_.active ? knob + snapPitchMovement(note, moved - knob, key_) : moved;
    }

    /** Any thread: the last held note, or -1 before the first one. */
    int lastHeldNote() const noexcept { return heldNote_.load(std::memory_order_relaxed); }
    bool isOn() const noexcept { return switch_->get(); }
    bool followsSongKey() const noexcept { return follow_->get(); }
    /** Message thread: the module's own key; nullopt = No scale. */
    std::optional<MusicalScale> getOwnKey() const;
    /** Message thread: the key in force given the project's `songKey`, whether or not the switch is on. */
    std::optional<MusicalScale> resolvedKey(const std::optional<MusicalScale>& songKey) const;

    /** Message thread: writes the own key and stops following. No gesture: the caller records one undo step. */
    void setOwnKey(const std::optional<MusicalScale>& key);
    /** Message thread: follows the song key again; the own key is kept. */
    void followSongKey();

    /** After a load: a node stored without the switch keeps it off; one with a scale but no follow choice keeps that
     *  scale as its own key. */
    void restoreMissing(const std::function<bool(const char* id)>& stored);

private:
    const char* pitchParamId_;
    float semitonesPerCv_;
    std::function<bool()> applies_;
    const char* whyNot_ = "";
    juce::AudioParameterBool* switch_ = nullptr;
    juce::AudioParameterBool* follow_ = nullptr;
    juce::AudioParameterChoice* root_ = nullptr;
    juce::AudioParameterChoice* scale_ = nullptr;
    juce::AudioParameterInt* customMask_ = nullptr;
    PitchKey key_;
    std::array<HeldPitch, 8> held_{};
    std::atomic<int> heldNote_{-1};
};

/** How far an Octave and a Coarse cable move `heldNote`, in semitones, landed once on their sum in an active `key`.
 *  Coarse goes in unrounded: the landing is what rounds it. */
inline float tuneMovementInKey(float octaveCv, float coarseCv, int heldNote, const PitchKey& key) noexcept {
    return snapPitchMovement(
        heldNote, std::round(octaveCv * modlaw::kOctavesPerCv) * 12.0f + coarseCv * modlaw::kSemitonesPerCv, key);
}

} // namespace synth
