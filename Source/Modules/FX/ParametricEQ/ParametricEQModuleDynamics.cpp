// ParametricEQModule's dynamic bands: their parameters, what each one listens to, and handing them to the engine
// (ParametricEQDynamics.h). docs/modules/fx-modules.md#dynamic-bands.
#include "Modules/FX/ParametricEQ/ParametricEQDynamics.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/ModulationLaws.h"
#include "Modules/ParameterText.h"

static_assert(ParametricEQModule::kMaxBands == synth::eq::EqDynamics::kMaxBands);

namespace {

juce::StringArray listenChoices() {
    juce::StringArray out{"This sound"};
    for (int key = 1; key <= ParametricEQModule::kNumKeys; ++key)
        out.add("Key " + juce::String(key));
    return out;
}

} // namespace

// Saved ids and their order, appended after every band's Type and Slope: never reorder. Ratio, Attack and Release are
// the Compressor's.
void ParametricEQModule::addDynamicsParameters(int b) {
    const juce::String id = "band" + juce::String(b + 1);
    const juce::String prefix = "B" + juce::String(b + 1) + " ";
    auto& band = bands[(size_t)b];
    const auto addFloat = [&](juce::AudioParameterFloat*& param, const char* suffix, const char* name,
                              juce::NormalisableRange<float> range, float defaultValue,
                              const juce::AudioParameterFloatAttributes& attributes) {
        addParameter(param =
                         new juce::AudioParameterFloat(id + suffix, prefix + name, range, defaultValue, attributes));
    };
    const auto addChoice = [&](juce::AudioParameterChoice*& param, const char* suffix, const char* name,
                               const juce::StringArray& choices) {
        addParameter(param = new juce::AudioParameterChoice(id + suffix, prefix + name, choices, 0));
    };
    juce::NormalisableRange<float> qRange(kMinQ, kMaxQ);
    qRange.setSkewForCentre(1.0f);
    const auto qText = juce::AudioParameterFloatAttributes().withStringFromValueFunction(
        [](float v, int) { return juce::String(v, 2); });

    addParameter(band.dyn = new juce::AudioParameterBool(id + "Dyn", prefix + "Dynamic", false));
    addFloat(band.start, "Start", "Start", {-kMaxGainDb, kMaxGainDb}, 0.0f, synth::decibelsAttributes());
    addFloat(band.threshold, "Thresh", "Threshold", {-80.0f, 0.0f}, -24.0f, synth::decibelsAttributes());
    addFloat(band.ratio, "Ratio", "Ratio", {1.0f, 20.0f}, 3.0f, synth::ratioAttributes());
    addFloat(band.attack, "Attack", "Attack", {0.1f, 200.0f}, 5.0f, synth::millisecondsAttributes());
    addFloat(band.release, "Release", "Release", {10.0f, 1000.0f}, 120.0f, synth::millisecondsAttributes());
    addChoice(band.when, "When", "When", {"Above", "Below"});
    addChoice(band.listen, "Listen", "Listen", listenChoices());
    addChoice(band.listenRange, "ListenRange", "Listen Range", {"Follow band", "Free"});
    addFloat(band.keyFreq, "KeyFreq", "Key Freq", synth::logFrequencyRange(kMinFreq, kMaxFreq), 1000.0f,
             synth::frequencyAttributes());
    addFloat(band.keyQ, "KeyQ", "Key Q", qRange, kDefaultQ, qText);
}

std::array<juce::RangedAudioParameter*, 11> ParametricEQModule::BandParams::dynamics() const {
    return {dyn, start, threshold, ratio, attack, release, when, listen, listenRange, keyFreq, keyQ};
}

bool ParametricEQModule::canBandBeDynamic(int band) const {
    return isValidBand(band) && synth::eq::canBeDynamic(typeOf(band));
}

bool ParametricEQModule::isBandDynamic(int band) const {
    return canBandBeDynamic(band) && bands[(size_t)band].dyn->get();
}

// With 24 bands these are most of the EQ's parameters, so naming them all would bury the ones in use.
bool ParametricEQModule::isParameterIdle(const juce::String& paramId) const {
    const int band = paramId.startsWith("band") ? paramId.substring(4).getIntValue() - 1 : -1;
    if (!isValidBand(band) || isBandDynamic(band))
        return false;
    for (const auto* param : bands[(size_t)band].dynamics())
        if (param != bands[(size_t)band].dyn && param->paramID == paramId)
            return true;
    return false;
}

int ParametricEQModule::getBandKey(int band) const {
    return isValidBand(band) ? bands[(size_t)band].listen->getIndex() - 1 : -1;
}

void ParametricEQModule::setBandKey(int band, int key) {
    if (!isValidBand(band))
        return;
    auto* listen = bands[(size_t)band].listen;
    listen->setValueNotifyingHost(listen->convertTo0to1((float)juce::jlimit(0, kNumKeys, key + 1)));
}

bool ParametricEQModule::isBandSourceMissing(int band) const {
    const int key = getBandKey(band);
    return key >= 0 && (getSidechainKeyMask() & (1u << key)) == 0;
}

ParametricEQModule::BandLiveState ParametricEQModule::getBandLiveState(int band) const {
    if (!isValidBand(band))
        return {};
    return {dynamics->gainNowDb(band), dynamics->levelDb(band)};
}

// Only what differs is written, so a plain band's slot costs no host notifications and no automation touches.
void ParametricEQModule::resetBandDynamics(int band) {
    if (!isValidBand(band))
        return;
    for (auto* param : bands[(size_t)band].dynamics())
        if (param->getValue() != param->getDefaultValue())
            param->setValueNotifyingHost(param->getDefaultValue());
}

void ParametricEQModule::copyBandDynamics(int fromBand, int toBand) {
    if (!isValidBand(fromBand) || !isValidBand(toBand))
        return;
    const auto from = bands[(size_t)fromBand].dynamics();
    const auto to = bands[(size_t)toBand].dynamics();
    for (size_t i = 0; i < from.size(); ++i)
        if (from[i]->getValue() != to[i]->getValue())
            to[i]->setValueNotifyingHost(from[i]->getValue());
}

// ---------- audio thread ----------

// A key with no cable is never read: its channel holds silence, or whatever buffer JUCE shares there.
int ParametricEQModule::listenChannelOf(int band) const noexcept {
    const int key = bands[(size_t)band].listen->getIndex() - 1;
    return key >= 0 && (getSidechainKeyMask() & (1u << key)) != 0 ? kFirstKeyChannel + key * 2 : 0;
}

void ParametricEQModule::updateDynamicBand(int b, float freqHz, float gainDb, float q, bool justOn,
                                           int numSamples) noexcept {
    const auto& band = bands[(size_t)b];
    const int source = listenChannelOf(b);
    synth::eq::DynamicBandSettings s;
    s.type = typeOf(b);
    s.freqHz = freqHz;
    s.gainDb = gainDb;
    s.q = q;
    s.dynamic = band.dyn->get();
    s.startDb = band.start->get();
    s.thresholdDb = band.threshold->get();
    s.ratio = band.ratio->get();
    s.attackMs = band.attack->get();
    s.releaseMs = band.release->get();
    s.below = band.when->getIndex() == 1;
    s.sourceChannel = source > 0 ? source : -1;
    s.freeRange = band.listenRange->getIndex() == 1;
    s.detectorHz = band.keyFreq->get();
    s.detectorQ = band.keyQ->get();
    dynamics->setBand(b, s, justOn, numSamples);
    if (!dynamics->isRunning(b))
        dynamics->publishStill(b, gainDb);
}

// Bypassed or muted: nothing is listened to, so the live readings rest.
void ParametricEQModule::restDynamics() noexcept {
    for (int b = 0; b < kMaxBands; ++b)
        dynamics->publishStill(b, bands[(size_t)b].gain->get());
}

// What the user asked to hear, resolved to what `appliedSolo` holds; 0 when none of it can sound now.
std::uint32_t ParametricEQModule::requestedAudition() const noexcept {
    const auto asked = audition.load(std::memory_order_relaxed);
    if (asked == 0 || auditionsOff || soloScratch[0].getNumSamples() == 0)
        return 0;
    if (isListening(asked)) {
        const int band = listenedBand(asked);
        if (!bands[(size_t)band].on->get() || !synth::eq::canBeDynamic(typeOf(band)))
            return 0;
        return asked | (std::uint32_t)listenChannelOf(band) << kListenChannelShift;
    }
    std::uint32_t playing = 0;
    for (int band = 0; band < kMaxBands; ++band)
        if ((asked & bandBit(band)) != 0 && bands[(size_t)band].on->get())
            playing |= bandBit(band);
    return playing;
}

void ParametricEQModule::copyAuditioned(int set, std::uint32_t which, const juce::AudioBuffer<float>& buffer,
                                        int numAudioCh, int start, int numSamples) {
    const int source = isListening(which) ? (int)((which & ~kListenFlag) >> kListenChannelShift) : 0;
    for (int ch = 0; ch < numAudioCh; ++ch)
        if (source + ch < buffer.getNumChannels())
            soloScratch[(size_t)set].copyFrom(ch, 0, buffer, source + ch, start, numSamples);
        else
            soloScratch[(size_t)set].clear(ch, 0, numSamples);
}

// Every dynamic band listens to the whole range before any band filters it: the filters work in place.
void ParametricEQModule::renderBands(juce::AudioBuffer<float>& buffer, int numAudioCh, int start, int numSamples) {
    if (!dynamics->isActive()) {
        filterRange(buffer, numAudioCh, start, numSamples);
        return;
    }
    for (int done = 0; done < numSamples;) {
        const int n = std::min(dynamics->maxRange(), numSamples - done);
        dynamics->analyse(buffer, numAudioCh, start + done, n);
        filterRange(buffer, numAudioCh, start + done, n);
        done += n;
    }
}
