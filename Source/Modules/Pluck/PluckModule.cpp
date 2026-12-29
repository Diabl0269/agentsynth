// PluckModule: parameters, note handling, the body resonator and the per-sample mix.
// The string itself is in PluckVoices.h.

#include "PluckModule.h"
#include "Modules/ParameterText.h"
#include "Modules/PitchKey/PitchKeySwitch.h"

#include <cmath>

namespace {

// Peak of one default velocity-1 string before Level. Chosen so a default velocity-100 note peaks where a
// default Drum Kit kick does.
constexpr float kStringPeak = 0.62f;

struct BodyBandSpec {
    double hz, q, weight;
};
// A small guitar-like box: a low air resonance, the top plate, and a bright shimmer.
constexpr std::array<BodyBandSpec, 3> kBodyBands = {{{100.0, 4.0, 0.5}, {250.0, 3.0, 0.45}, {2500.0, 1.5, 0.3}}};

} // namespace

void PluckModule::BodyBand::set(double hz, double q, double sampleRate) noexcept {
    const double w = 2.0 * synth::drums::kPi * std::min(hz, sampleRate * 0.45) / sampleRate;
    const double alpha = std::sin(w) / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = alpha / a0;
    b2 = -alpha / a0;
    a1 = -2.0 * std::cos(w) / a0;
    a2 = (1.0 - alpha) / a0;
}

double PluckModule::BodyBand::process(double x) noexcept {
    const double y = b0 * x + z1; // transposed direct form II
    z1 = z2 - a1 * y;
    z2 = b2 * x - a2 * y;
    return y;
}

juce::AudioParameterFloat* PluckModule::addFloat(const char* id, const char* name, float lo, float hi, float def,
                                                 float skew,
                                                 std::optional<juce::AudioParameterFloatAttributes> attributes) {
    auto* p = new juce::AudioParameterFloat(id, name, juce::NormalisableRange<float>(lo, hi, 0.0f, skew), def,
                                            attributes.value_or((lo == 0.0f && hi == 1.0f)
                                                                    ? synth::fractionPercentAttributes()
                                                                    : juce::AudioParameterFloatAttributes()));
    addParameter(p);
    return p;
}

PluckModule::PluckModule()
    : ModuleBase("Pluck", (int)kModTargets.size(), kNumChannels, StereoAudio::Declared) {
    tuneParam = addFloat("tune", "Tune", -24.0f, 24.0f, 0.0f, 1.0f, synth::semitonesAttributes());
    fineParam = addFloat("fine", "Fine", -100.0f, 100.0f, 0.0f, 1.0f, synth::centsAttributes());
    decayParam = addFloat("decay", "Decay", 0.1f, 20.0f, 3.0f, 0.4f, synth::secondsAttributes());
    decayTrackParam = addFloat("decayTrack", "Decay Tracking", 0.0f, 1.0f, 0.7f);
    brightnessParam = addFloat("brightness", "Brightness", 0.0f, 1.0f, 0.5f);
    pickPositionParam =
        addFloat("pickPosition", "Pick Position", 0.02f, 0.5f, 0.13f, 1.0f, synth::fractionPercentAttributes());
    pickHardnessParam = addFloat("pickHardness", "Pick Hardness", 0.0f, 1.0f, 0.6f);
    bodyParam = addFloat("body", "Body", 0.0f, 1.0f, 0.3f);
    stiffnessParam = addFloat("stiffness", "Stiffness", 0.0f, 1.0f, 0.0f);
    releaseParam = addFloat("release", "Release", 0.01f, 5.0f, 0.3f, 0.4f, synth::secondsAttributes());
    velBrightParam = addFloat("velBright", "Velocity Brightness", 0.0f, 1.0f, 0.5f);
    levelParam = addFloat("level", "Level", 0.0f, 1.0f, 0.8f);
    addMuteParameter();
    addPitchKey("tune", 48.0f); // the knob's -24..24 span
    mods_.bind(*this);
    enableVisualBuffer(true);
}

void PluckModule::applyStoredParamDefaults(const juce::NamedValueSet& storedParams, bool /*trusted*/) {
    restorePitchKey([&](const char* id) { return storedParams.contains(id); });
}

void PluckModule::setStateInformation(const void* data, int sizeInBytes) {
    ModuleBase::setStateInformation(data, sizeInBytes);
    if (auto xml = getXmlFromBinary(data, sizeInBytes); xml != nullptr && xml->hasTagName("ModuleState"))
        restorePitchKey([&](const char* id) { return xml->hasAttribute(id); });
}

void PluckModule::prepareToPlay(double sampleRate, int /*samplesPerBlock*/) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
    for (auto& v : voices_)
        v.prepare(sampleRate_); // the only allocation: one delay line per voice, sized for the lowest pitch
    for (std::size_t i = 0; i < body_.size(); ++i)
        body_[i].set(kBodyBands[i].hz, kBodyBands[i].q, sampleRate_);
    smoothedLevel_.reset(sampleRate_, 0.01);
    smoothedLevel_.setCurrentAndTargetValue(levelParam->get());
    smoothedBody_.reset(sampleRate_, 0.02);
    smoothedBody_.setCurrentAndTargetValue(bodyParam->get());
    stopAll();
}

void PluckModule::stopAll() noexcept {
    publishedVoices_.store(0, std::memory_order_relaxed);
    for (auto& v : voices_)
        v.stop();
    for (auto& band : body_)
        band.reset();
    bodyTail_ = 0;
}

// The status bar counts the keys held: a string fading out after its key came up is not a new voice.
int PluckModule::heldVoiceCount() const noexcept {
    int n = 0;
    for (const auto& v : voices_)
        n += (v.active && v.held) ? 1 : 0;
    return n;
}

int PluckModule::activeVoiceCount() const noexcept {
    int n = 0;
    for (const auto& v : voices_)
        n += v.active ? 1 : 0;
    return n;
}

// Every setting is the knob moved by its cable on the note's own sample, so a cable shapes each new note and never a
// ringing one.
void PluckModule::noteOn(int note, float velocity, const juce::AudioBuffer<float>& cv, int sample) {
    const auto at = [&](const juce::AudioParameterFloat* p) { return mods_.valueAt(cv, *p, sample); };
    const float vel = juce::jlimit(0.0f, 1.0f, velocity);
    // Velocity opens both the pick and the loop damping, scaled by Velocity brightness (neutral at 0.5).
    const float shift = at(velBrightParam) * (vel - 0.5f);
    synth::pluck::Strike s;
    s.hz = synth::voices::noteHz(note, getPitchKey()->landStrike(note, tuneParam->get(), at(tuneParam)), at(fineParam));
    s.velocity = vel;
    // Real strings ring shorter the higher they are: Decay is the T60 at C3, scaled by (f / C3)^-tracking.
    s.decay = juce::jmax(0.05f,
                         at(decayParam) * static_cast<float>(std::pow(s.hz / kDecayReferenceHz, -at(decayTrackParam))));
    s.brightness = juce::jlimit(0.0f, 1.0f, at(brightnessParam) + shift);
    s.pickPosition = at(pickPositionParam);
    s.hardness = juce::jlimit(0.0f, 1.0f, at(pickHardnessParam) + shift);
    s.stiffness = at(stiffnessParam);
    s.sampleRate = sampleRate_;
    voices_[synth::voices::pickVoice(voices_)].trigger(s, noise_, note, ++noteCounter_);
}

void PluckModule::noteOff(int note, const juce::AudioBuffer<float>& cv, int sample) {
    const float release = mods_.valueAt(cv, *releaseParam, sample);
    for (auto& v : voices_)
        if (v.active && v.held && v.note == note)
            v.release(release, sampleRate_);
}

float PluckModule::renderSample() noexcept {
    float string = 0.0f;
    for (auto& v : voices_)
        if (v.active)
            string += v.tick();
    string *= kStringPeak;

    const float bodyMix = smoothedBody_.getNextValue();
    float sum = string;
    if (bodyTail_ > 0) {
        double resonated = 0.0;
        for (std::size_t i = 0; i < body_.size(); ++i)
            resonated += body_[i].process(string) * kBodyBands[i].weight;
        sum = string * (1.0f - 0.35f * bodyMix) + static_cast<float>(resonated) * bodyMix;
        --bodyTail_;
    }
    sum *= smoothedLevel_.getNextValue();
    // Several strings at full velocity can sum past full scale: round only the excess above 0.9.
    const float mag = std::fabs(sum);
    if (mag > 0.9f)
        sum = std::copysign(0.9f + 0.08f * std::tanh((mag - 0.9f) * 12.5f), sum);
    return sum;
}

void PluckModule::processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    const int numSamples = buffer.getNumSamples();
    if (buffer.getNumChannels() == 0 || numSamples <= 0)
        return;

    // The cables arrive on the input channels, and the render overwrites channels 0 and 1 as it goes: the live cables
    // are read before anything writes the buffer, and a note's cables on its own sample, which the render has not
    // reached yet. blockCV reads 0 when a layout has no such channel.
    const float levelCv = blockCV(buffer, kLevelCvChannel);
    const float bodyCv = blockCV(buffer, kBodyCvChannel);

    // A pure source has no dry signal to pass through, so bypass and mute both clear. They stay two
    // branches, and either one cuts every string that is still ringing.
    if (isBypassed()) {
        buffer.clear();
        stopAll();
        return;
    }
    if (isMuted()) {
        buffer.clear();
        stopAll();
        return;
    }

    smoothedLevel_.setTargetValue(modulateNormalised(*levelParam, levelParam->get(), levelCv));
    smoothedBody_.setTargetValue(modulateNormalised(*bodyParam, bodyParam->get(), bodyCv));
    float* left = buffer.getWritePointer(0);
    float* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;

    getPitchKey()->beginBlock(getPlayHead());
    int position = 0;
    const auto renderTo = [&](int end) {
        for (int i = position; i < end; ++i) {
            const float s = renderSample();
            left[i] = s;
            if (right != nullptr)
                right[i] = s;
        }
        position = end;
    };
    for (const auto metadata : midiMessages) {
        const auto message = metadata.getMessage();
        const bool on = message.isNoteOn();
        if (!on && !message.isNoteOff())
            continue;
        const int at = juce::jlimit(position, numSamples, metadata.samplePosition);
        renderTo(at);
        if (on) {
            noteOn(message.getNoteNumber(), message.getFloatVelocity(), buffer, at);
            bodyTail_ = static_cast<int>(sampleRate_); // keep the box ringing one second past the last string
        } else {
            noteOff(message.getNoteNumber(), buffer, at);
        }
    }
    renderTo(numSamples);
    // The cables are spent: none leaves the module on a channel beyond the audio pair.
    for (int ch = kNumChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear(ch, 0, numSamples);
    if (activeVoiceCount() > 0)
        bodyTail_ = std::max(bodyTail_, static_cast<int>(sampleRate_));

    publishedVoices_.store(heldVoiceCount(), std::memory_order_relaxed);

    if (auto* vb = getVisualBuffer())
        vb->pushBlock(left, numSamples);
}
