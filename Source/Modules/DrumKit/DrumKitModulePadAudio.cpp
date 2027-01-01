// DrumKitModulePadAudio.cpp -- the Drum Kit's pads on the audio thread: taking up the published pad snapshot, the
// group parameters' automation reaching the pads, striking a pad (built-in drum, recorded kit or file), the hat choke
// and the chunk mix. No allocation and no locks beyond try-locks.
#include "DrumKitModule.h"
#include "Modules/Sampler/SamplerInstrumentPlayer.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Transport/TransportService.h"

namespace synth::drums {

namespace {
constexpr std::array<int, 6> kTomSounds = {41, 43, 45, 47, 48, 50};
// Low floor tom up to high tom, in Hz.
constexpr std::array<float, 6> kTomHz = {82.0f, 98.0f, 117.0f, 140.0f, 165.0f, 196.0f};
constexpr int kNoRank = 99;
} // namespace

int tomIndexForSound(int sound) noexcept {
    for (std::size_t i = 0; i < kTomSounds.size(); ++i)
        if (kTomSounds[i] == sound)
            return static_cast<int>(i);
    return -1;
}

float tomHzForIndex(int index) noexcept { return kTomHz[(std::size_t)std::clamp(index, 0, 5)]; }

int tickRankForSound(int sound) noexcept {
    switch (DrumKitModule::drumForNote(sound)) {
    case DrumKitModule::Drum::Kick:
        return 0;
    case DrumKitModule::Drum::Snare:
        return 1;
    case DrumKitModule::Drum::Rim:
        return 2;
    case DrumKitModule::Drum::Clap:
        return 3;
    case DrumKitModule::Drum::ClosedHat:
        return 4;
    case DrumKitModule::Drum::OpenHat:
        return 5;
    case DrumKitModule::Drum::Crash:
        return 6;
    case DrumKitModule::Drum::Ride:
        return 7;
    case DrumKitModule::Drum::Cowbell:
        return 8;
    case DrumKitModule::Drum::Tom:
        return 9 + tomIndexForSound(sound);
    case DrumKitModule::Drum::None:
        break;
    }
    return kNoRank;
}

// Decay is how long the file holds before a 50 ms fade, so a long recording can be cut short like a drum.
void SampleVoice::trigger(const sampler::SampleData::Ptr& sample, float start, float ratio, float g, float holdSeconds,
                          double sr) noexcept {
    data = sample;
    const int frames = data->audio.getNumSamples();
    pos = (double)std::clamp(start, 0.0f, 1.0f) * (double)juce::jmax(0, frames - 1);
    step = (double)ratio * data->sourceSampleRate / sr;
    gain = g;
    holdLeft = (int)(holdSeconds * sr);
    fade.level = 1.0f;
    fade.setDecay(0.05f, sr);
    active = frames > 0;
}

void SampleVoice::choke(double sr) noexcept {
    holdLeft = 0;
    fade.setDecay(0.003f, sr);
}

void SampleVoice::render(float* left, float* right, int count) noexcept {
    if (!active || data == nullptr)
        return;
    const int frames = data->audio.getNumSamples();
    const float* l = data->audio.getReadPointer(0);
    const float* r = data->audio.getNumChannels() > 1 ? data->audio.getReadPointer(1) : l;
    for (int i = 0; i < count; ++i) {
        if (pos >= (double)frames || !fade.active()) {
            active = false;
            return;
        }
        float amp = gain;
        if (holdLeft > 0)
            --holdLeft;
        else
            amp *= fade.tick();
        left[i] += sampler::interpolateCatmullRom(l, frames, pos) * amp;
        right[i] += sampler::interpolateCatmullRom(r, frames, pos) * amp;
        pos += step;
    }
}

} // namespace synth::drums

namespace {

using synth::drums::kMaxPads;
using synth::drums::PadKind;
using synth::sampler::VoiceParams;

constexpr float kChokeSeconds = 0.012f;
constexpr float kPedalHatGain = 0.8f;
// How much velocity shapes a recording's level on top of the layer it picks (the Sampler's Feel, fixed).
constexpr float kVelocityFeel = 0.5f;
constexpr int kMaxNote = 127;

// Fresh each call: a drum is one-shot, so only the envelope's attack matters and nothing is ever released.
VoiceParams recordedVoiceParams() {
    VoiceParams p;
    p.maxVoices = synth::sampler::VoicePool::kMaxVoices;
    return p;
}

int kitNoteOf(const synth::drums::PadSnapshot::Entry& e) {
    return e.sound != synth::drums::kNoSound ? e.sound : e.note;
}

} // namespace

// Once per block, with a try-lock: a block that races a publish keeps the pads it had.
void DrumKitModule::acquirePads() noexcept {
    const juce::SpinLock::ScopedTryLockType lock(padLock_);
    if (!lock.isLocked() || publishedPads_.get() == heldPads_.get())
        return;
    if (publishedPads_ != nullptr)
        releaseMovedInstrumentPads(*publishedPads_);
    heldPads_ = publishedPads_;
}

// Read once a block, lock-free, as the sequencers do: only our own TransportService knows the song key, so a foreign
// host's playhead (or none) leaves every pad on its own note. Writes two plain fields; the name is never touched.
void DrumKitModule::readSongKey() noexcept {
    hasSongKey_ = false;
    if (!followParam_->get())
        return;
    const auto* transport = dynamic_cast<synth::TransportService*>(getPlayHead());
    const std::uint32_t packed = transport != nullptr ? transport->getSongKeyPacked() : 0u;
    if ((packed & (1u << 16)) == 0)
        return;
    songKey_.rootPitchClass = (int)((packed >> 12) & 0xF);
    songKey_.mask = (std::uint16_t)(packed & 0xFFF);
    hasSongKey_ = true;
}

// Whole semitones a hit of a pad sounding `ownNote` moves. A shift, not a retune: a drum already on a key note keeps
// its exact frequency, and with no key it is 0, so the render is bit for bit what it was.
int DrumKitModule::shiftFor(bool padFollows, float ownNote) const noexcept {
    if (!padFollows || !hasSongKey_)
        return 0;
    return synth::drums::keyShift(juce::roundToInt(ownNote), songKey_);
}

// Automation writes a group parameter with setValue, which tells no listener: its new value reaches the pads here,
// the same way the message-thread listener does it. A pad the snapshots blend is the lane's while the group moves, so
// the blend glides it back instead of fighting the lane block by block.
void DrumKitModule::pollGroupLinks() noexcept {
    if (heldPads_ == nullptr)
        return;
    const auto ownByLane = [](synth::ModuleSnapshots* snapshots, const juce::AudioProcessorParameter& pad) {
        if (auto* stamp = snapshots != nullptr ? snapshots->laneStampFor(pad) : nullptr)
            stamp->store(true, std::memory_order_relaxed);
    };
    auto* const own = getSnapshots();
    auto* const share = own != nullptr ? own->share() : nullptr;
    for (int l = 0; l < numLinks_; ++l) {
        auto& link = links_[(size_t)l];
        const float v = link.param->get();
        if (v == link.audioSeen.load(std::memory_order_relaxed))
            continue;
        link.audioSeen.store(v, std::memory_order_relaxed);
        for (int i = 0; i < kMaxPads; ++i)
            if (linkReaches(link, heldPads_->pads[(size_t)i].sound)) {
                auto* p = padParameter(i, link.field);
                static_cast<juce::AudioProcessorParameter*>(p)->setValue(p->convertTo0to1(v));
                ownByLane(own, *p);
                ownByLane(share, *p);
            }
    }
}

// A group knob's cable moves, for this strike only, the matching knob of every pad its group reaches, on top of the
// pad's own value; a pad cable does the same for its one pad. Nothing is written back: the group knob and the pads keep
// what they hold, so a cable never reaches a saved project or a ringing hit.
DrumKitModule::PadValues DrumKitModule::padValuesAt(int index, int sound, const juce::AudioBuffer<float>& cv,
                                                    int sample) const noexcept {
    std::array<float, 4> cable{};
    for (int l = 0; l < numLinks_; ++l) {
        const auto& link = links_[(size_t)l];
        if (linkReaches(link, sound))
            cable[(size_t)link.field] += mods_.cvAt(cv, *link.param, sample);
    }
    // A pad cable moves one knob of its own pad, read on the same sample.
    for (int k = 0; k < kMaxPadModSlots; ++k) {
        const int key = modSlotKeysAudio_[(size_t)k].load(std::memory_order_acquire);
        const int channel = kPadModSlotBase + k;
        if (key >= 0 && (key >> 2) == index && channel < cv.getNumChannels() && cv.getNumSamples() > 0)
            cable[(size_t)(key & 3)] += cv.getReadPointer(channel)[juce::jlimit(0, cv.getNumSamples() - 1, sample)];
    }
    const auto moved = [&](PadParam which) {
        const auto* param = padParameter(index, which);
        return ModuleBase::modulateNormalised(*param, param->get(), cable[(size_t)which]);
    };
    return {moved(PadParam::Level), moved(PadParam::Tune), moved(PadParam::Decay), moved(PadParam::Start)};
}

// Every pad on the note strikes, in pad order.
void DrumKitModule::triggerNote(int note, float velocity, const juce::AudioBuffer<float>& cv, int sample) noexcept {
    if (heldPads_ == nullptr)
        return;
    for (int i = 0; i < kMaxPads; ++i)
        if (heldPads_->pads[(size_t)i].note == note)
            triggerPad(i, velocity, cv, sample);
}

void DrumKitModule::triggerPad(int index, float velocity, const juce::AudioBuffer<float>& cv, int sample) noexcept {
    if (heldPads_ == nullptr)
        return;
    const auto& e = heldPads_->pads[(size_t)index];
    lastPlayedPad_.store(index, std::memory_order_relaxed);
    // The one place every strike passes, whatever the pad plays. Only the audio thread writes these words.
    auto& hits = padHits_[(size_t)index];
    hits.store(synth::drums::nextPadHit(hits.load(std::memory_order_relaxed), velocity), std::memory_order_relaxed);
    const auto values = padValuesAt(index, e.sound, cv, sample);
    switch (e.kind) {
    case PadKind::Instrument:
        strikeInstrumentPad(index, e, velocity, values);
        return;
    case PadKind::File: {
        if (e.sample == nullptr)
            return;
        if (synth::drums::chokesOpenHat(e.sound))
            chokeOpenHats();
        const int shift = e.root < 0 ? 0 : shiftFor(e.followsKey, (float)e.root + values.tune);
        const float ratio = synth::drums::semitoneRatio(values.tune + (float)shift);
        voices_[(size_t)index].sample.trigger(e.sample, values.start, ratio,
                                              values.level * juce::jlimit(0.0f, 1.0f, velocity), values.decay,
                                              sampleRate_);
        return;
    }
    case PadKind::Kit: {
        const int kitNote = juce::jlimit(0, kMaxNote, kitNoteOf(e));
        if (poolKit_ != nullptr && covered_.test((size_t)kitNote)) {
            triggerRecordedPad(kitNote, e.sound, velocity, values);
            return;
        }
        break;
    }
    case PadKind::BuiltIn:
        break;
    }
    triggerSynth(index, e.sound, velocity, values);
}

void DrumKitModule::triggerSynth(int index, int sound, float velocity, const PadValues& values) noexcept {
    using synth::drums::MetallicKind;
    using synth::drums::VoiceType;
    auto& v = voices_[(size_t)index];
    synth::drums::Hit hit;
    hit.velocity = juce::jlimit(0.0f, 1.0f, velocity);
    hit.gain = values.level;
    const int tom = synth::drums::tomIndexForSound(sound);
    const float hz = synth::drums::builtInHz(sound, tom, synth::drums::tomHzForIndex(tom));
    const bool follows = heldPads_->pads[(size_t)index].followsKey && hz > 0.0f;
    const int shift = follows ? shiftFor(true, synth::drums::midiOfHz(hz) + values.tune) : 0;
    hit.tune = synth::drums::semitoneRatio(values.tune + (float)shift);
    hit.decay = values.decay;
    switch (drumForNote(sound)) {
    case Drum::Kick:
        v.type = VoiceType::Kick;
        v.kick.trigger(hit, sampleRate_);
        break;
    case Drum::Snare:
    case Drum::Rim:
        v.type = VoiceType::Snare;
        v.snare.trigger(hit, drumForNote(sound) == Drum::Rim, sampleRate_);
        break;
    case Drum::Clap:
        v.type = VoiceType::Clap;
        v.clap.trigger(hit, sampleRate_);
        break;
    case Drum::ClosedHat: {
        // The pedal hat (44) is a little shorter and softer than the closed hat (42).
        const bool pedal = sound == 44;
        hit.decay *= pedal ? 0.8f : 1.0f;
        if (pedal)
            hit.gain *= kPedalHatGain;
        chokeOpenHats();
        v.type = VoiceType::Metal;
        v.metal.trigger(hit, MetallicKind::ClosedHat, sampleRate_);
        break;
    }
    case Drum::OpenHat:
        v.type = VoiceType::Metal;
        v.metal.trigger(hit, MetallicKind::OpenHat, sampleRate_);
        break;
    case Drum::Tom:
        v.type = VoiceType::Tom;
        v.tom.trigger(hit, synth::drums::tomHzForIndex(synth::drums::tomIndexForSound(sound)), sampleRate_);
        break;
    case Drum::Crash:
        v.type = VoiceType::Metal;
        v.metal.trigger(hit, MetallicKind::Crash, sampleRate_);
        break;
    case Drum::Ride:
        hit.decay *= 0.8f;
        v.type = VoiceType::Metal;
        v.metal.trigger(hit, MetallicKind::Ride, sampleRate_);
        break;
    case Drum::Cowbell:
        v.type = VoiceType::Cowbell;
        v.cowbell.trigger(hit, sampleRate_);
        break;
    case Drum::None:
        break;
    }
}

void DrumKitModule::triggerRecordedPad(int kitNote, int sound, float velocity, const PadValues& values) noexcept {
    if (synth::drums::chokesOpenHat(sound))
        chokeOpenHats();
    const float vel = juce::jlimit(0.0f, 1.0f, velocity);
    float gain = values.level * ((1.0f - kVelocityFeel) + kVelocityFeel * std::pow(vel, 1.6f));
    if (sound == 44)
        gain *= kPedalHatGain;
    recordedPool_.noteOn(kitNote, vel, recordedVoiceParams(), gain, (double)values.tune);
}

// A closed or pedal hat shuts every open hat pad, whichever kind of voice it is playing.
void DrumKitModule::chokeOpenHats() noexcept {
    for (int i = 0; i < kMaxPads; ++i) {
        const auto& e = heldPads_->pads[(size_t)i];
        if (!synth::drums::isOpenHat(e.sound))
            continue;
        auto& v = voices_[(size_t)i];
        if (v.type == synth::drums::VoiceType::Metal)
            v.metal.choke(sampleRate_);
        if (v.sample.active)
            v.sample.choke(sampleRate_);
        recordedPool_.chokeNote(juce::jlimit(0, kMaxNote, kitNoteOf(e)), kChokeSeconds);
    }
}

bool DrumKitModule::samplesActive() const noexcept {
    for (const auto& v : voices_)
        if (v.sample.active)
            return true;
    return false;
}

void DrumKitModule::renderSamples(float* left, float* right, int count) noexcept {
    for (auto& v : voices_)
        v.sample.render(left, right, count);
}

// Mixes `count` samples: the synth drums (mono, onto both sides) plus the recorded and file voices (stereo), then
// the module's Level and the soft limit. Recordings get no extra headroom: unlike the Sampler's chords only a few
// hits overlap, and a -9 dB trim made a recorded kit play about 14 dB below the synth kit at the same settings.
void DrumKitModule::renderChunk(float* left, float* right, int count) noexcept {
    std::array<float, kRenderChunk> recL{}, recR{};
    const bool kit = poolKit_ != nullptr;
    if (kit)
        recordedPool_.render(recL.data(), recR.data(), 0, count, recordedVoiceParams());
    const bool files = samplesActive();
    if (files)
        renderSamples(recL.data(), recR.data(), count);
    const bool stereo = kit || files;
    for (int i = 0; i < count; ++i) {
        const float synthSum = synthSample();
        const float level = smoothedLevel_.getNextValue();
        if (!stereo) {
            left[i] = limited(synthSum * level);
            if (right != nullptr)
                right[i] = left[i];
            continue;
        }
        left[i] = limited((synthSum + recL[(size_t)i]) * level);
        if (right != nullptr)
            right[i] = limited((synthSum + recR[(size_t)i]) * level);
    }
    int sounding = recordedPool_.activeVoiceCount();
    for (const auto& v : voices_)
        sounding += v.sample.active ? 1 : 0;
    recordedVoices_.store(sounding, std::memory_order_relaxed);
}
