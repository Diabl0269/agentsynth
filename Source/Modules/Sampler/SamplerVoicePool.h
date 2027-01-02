#pragma once

// The polyphonic renderer of an Instrument: one voice per sounding region, with envelope, loop, tone and pedal.

#include "Modules/InstrumentVoiceUtil.h"
#include "Modules/Sampler/SamplerInstrument.h"
#include <array>
#include <bitset>
#include <cstdint>
#include <memory>

namespace synth {
struct PitchKey; // Music/PitchMovementSnap.h
}

namespace synth::sampler {

/** The unison knobs after their CV. `count` 1 is no unison. */
struct UnisonSpec {
    int count = 1;
    float detuneCents = 0.0f;
    float blend = 1.0f; // 0..1
    float width = 0.0f; // 0..1
};

/** The read heads of one note beyond its first, and how far they have drifted. */
struct UnisonHeads {
    static constexpr int kMaxHeads = 8;
    double position[kMaxHeads]{};
    float fade[kMaxHeads]{1.0f}; // a copy that ran off a one-shot's end ramps out on its own
    bool ended[kMaxHeads]{};
    int live = 1;         // heads placed; index 0 is the note's own read head
    int driftSamples = 0; // since the heads were last together
    float coherence = 1.0f;

    /** A new note: only the first head, the rest join it. */
    void restart() noexcept {
        live = 1;
        driftSamples = 0;
        coherence = 1.0f;
        ended[0] = false;
        fade[0] = 1.0f;
    }

    /** Places every head up to `count` that is not placed yet on the first one. */
    void join(int count, double at) noexcept {
        if (live >= count) {
            live = count; // a copy that has faded out is placed afresh next time
            return;
        }
        for (int u = live; u < count; ++u) {
            position[u] = at;
            ended[u] = false;
            fade[u] = 1.0f;
        }
        live = count;
        driftSamples = 0;
    }
};

struct UnisonStack;

struct VoiceParams {
    float attackSeconds = 0.001f;
    float releaseSeconds = 0.3f;
    float tone = 1.0f; // 0..1, 1 = fully open (no filter)
    float feel = 0.0f; // 0..1, how much velocity shapes level and brightness
    int maxVoices = 16;
    bool releaseSound = false;     // fire the instrument's release-trigger regions on note-off
    double pitchSemis = 0.0;       // transpose + fine + CV, applied to every voice live
    const PitchKey* key = nullptr; // set: `cableSemis` lands on it, from each voice's own note
    float cableSemis = 0.0f;       // with a key only: the Pitch cable's part, left out of `pitchSemis`
    float glideSeconds = 0.0f;     // a note slides from the previous note's pitch over this long; 0 = jumps
    bool mono = false;             // one note at a time: a key struck while another is held glides to it, no new attack
    UnisonSpec unison;             // detuned copies of every voice; they share its envelope, filter and voice slot
};

class VoicePool {
public:
    static constexpr int kMaxVoices = 32;
    static constexpr int kMonoStack = 16;

    VoicePool();

    /** Stops every voice. */
    void prepare(double sampleRate);

    /** Audio thread, once per block before render. Null = silence; a different instrument stops all voices. */
    void setInstrument(const Instrument* inst);

    /** Audio thread. `velocity01` is mapped to MIDI velocity 1..127. `gain` scales and `extraSemis` repitches the
        voices this note starts (a drum's Level and Tune); both are fixed for the voice's life. */
    void noteOn(int note, float velocity01, const VoiceParams& params, float gain = 1.0f, double extraSemis = 0.0);

    /** Audio thread. Fades every sounding voice of `note` out over `seconds`, whatever its key state. */
    void chokeNote(int note, float seconds);
    void noteOff(int note, const VoiceParams& params);
    void sustainPedal(bool down, const VoiceParams& params);

    /** Releases every voice (pedal ignored) with the release time of the latest call that carried params. */
    void allNotesOff();

    /** Silences every voice at once and forgets held keys and the pedal. */
    void stopAll();

    /** Adds frames [start, end) of every voice into `left` and `right`; the caller clears them first. */
    void render(float* left, float* right, int start, int end, const VoiceParams& params);

    int activeVoiceCount() const;

    /** The notes the player is still holding (key or pedal): voices fading out in Release do not count, and the
        several voices one note starts (layers, round-robin hits) count once. This is the status bar's number;
        `activeVoiceCount` stays the real count for the voice limit. */
    int heldNoteCount() const;
    std::bitset<128> soundingNotes() const;

    /** The notes a keyboard should light: keys held (key or pedal), recordings still playing out, and a release only
        while it is still clearly audible (its envelope above -30 dB). A release-sound (key-up) voice never lights its
        key. `soundingNotes` also counts the whole synthetic fade-out, which a long release makes seconds of near
        silence. */
    std::bitset<128> litNotes() const;

private:
    enum class Stage { Attack, Sustain, Release };

    struct Voice {
        bool active = false;
        bool held = true;
        bool keyDown = false;
        bool pedalHeld = false;
        bool releaseVoice = false;
        std::uint32_t serial = 0;
        int note = 0;
        int regionIndex = 0;
        Stage stage = Stage::Attack;
        double position = 0.0;
        double semis = 0.0;
        double glideOffset = 0.0; // semitones still to slide, moving to 0
        double glideStep = 0.0;   // semitones the offset closes per frame
        int glideFrames = 0;      // frames of sliding left
        double rateRatio = 1.0;
        float gain = 1.0f;
        float velocity01 = 1.0f;
        float env = 0.0f;
        float attackStep = 1.0f;
        float releaseCoef = 0.999f;
        float lowpassL = 0.0f, lowpassR = 0.0f;
        synth::voices::PeakWatch watch;
        UnisonHeads heads; // the unison copies' read positions; `position` is the first one's
    };

    struct BlockContext;

    bool retargetHeldVoices(int note, const VoiceParams& p);
    void retarget(Voice& v, int note, const VoiceParams& p);
    bool returnToHeldKey(int note, const VoiceParams& p);
    void pushMonoKey(int note);
    void removeMonoKey(int note);
    void stepGlide(Voice& v, int frames) const;
    void startVoices(int note, float velocity01, int velocity127, bool releaseTrigger, const VoiceParams& p,
                     float gain = 1.0f, double extraSemis = 0.0);
    Voice* allocateVoice(const VoiceParams& p, bool allowSteal);
    void beginRelease(Voice& v, float seconds);
    void releaseKey(Voice& v, const VoiceParams& p);
    float releaseSecondsFor(const Voice& v, const VoiceParams& p) const;
    bool renderVoice(Voice& v, const BlockContext& ctx, float* left, float* right, int start, int end);
    bool renderUnisonVoice(Voice& v, const BlockContext& ctx, float* left, float* right, int start, int end);

    const Instrument* instrument_ = nullptr;
    double sampleRate_ = 44100.0;
    std::array<Voice, kMaxVoices> voices_{};
    std::array<int, 128> pressedVelocity_{};
    std::bitset<128> noteDown_;
    bool pedalDown_ = false;
    std::array<int, kMonoStack> monoStack_{}; // keys held in mono mode, oldest first
    int monoCount_ = 0;
    int lastNote_ = -1; // the previous key struck, where a glide starts from
    std::uint32_t nextSerial_ = 1;
    // Round-robin turn per key (index 1 = its key-up sounds), so a key's takes alternate whatever else is played
    // between its hits; a new instrument starts every key on its first take.
    std::array<std::array<int, 128>, 2> roundRobin_{};
    float lastReleaseSeconds_ = 0.3f;
    struct UnisonStackDelete {
        void operator()(UnisonStack* stack) const noexcept;
    };
    // One set of copy gains for every voice, advanced once per rendered stretch. Made with the pool.
    std::unique_ptr<UnisonStack, UnisonStackDelete> unison_;
    bool heard_ = false; // a voice was still sounding after the last render, so copies added now fade in
};

} // namespace synth::sampler
