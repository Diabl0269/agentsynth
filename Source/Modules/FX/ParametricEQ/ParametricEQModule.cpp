// ParametricEQModule: parameters, ports and the band model. Rendering is in ParametricEQModuleProcess.cpp, the
// band maths in ParametricEQFilterDesign.cpp. docs/modules/fx-modules.md#parametric-eq-module.
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/FX/ParametricEQ/ParametricEQDynamics.h"
#include "Modules/FX/ParametricEQ/ParametricEQFilterDesign.h"
#include "Modules/FX/ParametricEQ/ParametricEQPreview.h"
#include "Modules/ModulationLaws.h"
#include "Modules/ParameterText.h"
#include "Modules/Snapshots/RestingValue.h"

#include <algorithm>
#include <cmath>

namespace {

juce::NormalisableRange<float> freqRange() {
    return synth::logFrequencyRange(ParametricEQModule::kMinFreq, ParametricEQModule::kMaxFreq);
}

juce::NormalisableRange<float> gainRange() { return {-ParametricEQModule::kMaxGainDb, ParametricEQModule::kMaxGainDb}; }

juce::NormalisableRange<float> qRange() {
    juce::NormalisableRange<float> range(ParametricEQModule::kMinQ, ParametricEQModule::kMaxQ);
    range.setSkewForCentre(1.0f);
    return range;
}

// Q is a quality factor with no unit: it reads as a plain number ("0.71").
juce::AudioParameterFloatAttributes plainAttributes(int decimals) {
    return juce::AudioParameterFloatAttributes().withStringFromValueFunction(
        [decimals](float v, int) { return juce::String(v, decimals); });
}

// The Type choice lists the types in BandType order, so a choice index is the enum value.
juce::StringArray typeChoices() {
    return {"Low Shelf", "Bell", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass", "Tilt"};
}

juce::StringArray slopeChoices() {
    juce::StringArray out;
    for (int slope : synth::eq::kSlopesDbPerOct)
        out.add(juce::String(slope) + " dB/oct");
    return out;
}

void setFloat(juce::AudioParameterFloat* param, float value) {
    if (param != nullptr)
        param->setValueNotifyingHost(param->convertTo0to1(value));
}

void setChoice(juce::AudioParameterChoice* param, int index) {
    if (param != nullptr)
        param->setValueNotifyingHost(param->convertTo0to1((float)juce::jlimit(0, param->choices.size() - 1, index)));
}

} // namespace

// Parameter order is the saved model's contract for positional lookups (ModuleBase::addOutputLevelParameter): the
// four shown bands' On/Freq/Gain/Q, Output, Muted, Mix and Pan keep the indices the four-band module gave them, and
// everything this module grew is appended after Pan: bands 5-24's On/Freq/Gain/Q (band by band), then every band's
// Type and Slope (band1Type, band1Slope, band2Type, ...), then every band's eleven dynamic settings
// (addDynamicsParameters), band by band. An old patch has none of the appended keys, so each keeps
// its default: slots 1-4 default to the types they always had, so the old patch loads and sounds the same.
// Inputs: 0-1 audio, 2-14 CV (2-5 the bells' bespoke curves), 15 Mix, 16 Pan, 17-76 bands 5-24's CV, 77-92 the keys;
// the Snap channels follow.
ParametricEQModule::ParametricEQModule()
    : ModuleBase("Parametric EQ", kTotalInputChannels, 2, synth::WithSnapshots{})
    , preview(std::make_unique<synth::eq::EqPreview>())
    , dynamics(std::make_unique<synth::eq::EqDynamics>()) {
    for (int b = 0; b < kOriginalBands; ++b)
        addBandParameters(b);
    addParameter(outputGainParam = new juce::AudioParameterFloat("outputGain", "Output", gainRange(), 0.0f,
                                                                 synth::decibelsAttributes()));
    addMuteParameter();
    addMixParameter(kMixCvChannel);
    addPanParameter(kPanCvChannel);
    for (int b = kOriginalBands; b < kMaxBands; ++b)
        addBandParameters(b);
    for (int b = 0; b < kMaxBands; ++b)
        addTypeAndSlopeParameters(b);
    for (int b = 0; b < kMaxBands; ++b)
        addDynamicsParameters(b);
    addSnapshotParameters();
    for (auto& band : bands)
        band.on->addListener(this);
    enableVisualBuffer(true);
}

ParametricEQModule::~ParametricEQModule() {
    for (auto& band : bands)
        band.on->removeListener(this);
}

bool ParametricEQModule::setPreview(const void* owner, const std::vector<synth::eq::EqSuggestedBand>& bandsToTry,
                                    float amount) {
    return preview->set(owner, bandsToTry, amount);
}

void ParametricEQModule::clearPreview(const void* owner) { preview->clear(owner); }

bool ParametricEQModule::isPreviewShowing() const noexcept { return preview->isShowing(); }

// The on/off parameter's display name doubles as the card's row label ("1 Low Shelf", not "Band 1 On").
void ParametricEQModule::addBandParameters(int b) {
    const juce::String id = "band" + juce::String(b + 1);
    const juce::String prefix = "B" + juce::String(b + 1) + " ";
    auto& band = bands[(size_t)b];
    addParameter(band.on = new juce::AudioParameterBool(id + "On", rowLabelFor(b), false));
    addParameter(band.freq = new juce::AudioParameterFloat(id + "Freq", prefix + "Freq", freqRange(), defaultFreqFor(b),
                                                           synth::frequencyAttributes()));
    addParameter(band.gain = new juce::AudioParameterFloat(id + "Gain", prefix + "Gain", gainRange(), 0.0f,
                                                           synth::decibelsAttributes()));
    addParameter(band.q =
                     new juce::AudioParameterFloat(id + "Q", prefix + "Q", qRange(), kDefaultQ, plainAttributes(2)));
}

void ParametricEQModule::addTypeAndSlopeParameters(int b) {
    const juce::String id = "band" + juce::String(b + 1);
    const juce::String prefix = "B" + juce::String(b + 1) + " ";
    auto& band = bands[(size_t)b];
    addParameter(band.type = new juce::AudioParameterChoice(id + "Type", prefix + "Type", typeChoices(),
                                                            static_cast<int>(bandTypeFor(b))));
    addParameter(band.slope = new juce::AudioParameterChoice(id + "Slope", prefix + "Slope", slopeChoices(),
                                                             synth::eq::kDefaultSlopeIndex));
}

float ParametricEQModule::bandMagnitudeDb(BandType type, float centreHz, float gainDb, float q, float freq,
                                          int slopeDbPerOct) noexcept {
    return synth::eq::bandMagnitudeDb(type, centreHz, gainDb, q, freq, slopeDbPerOct);
}

void ParametricEQModule::writeBiquad(BandType type, float centreHz, float gainDb, float q, double sampleRate,
                                     float* dest) noexcept {
    synth::eq::writeBiquad(type, centreHz, gainDb, q, sampleRate, dest);
}

// The original four bands' channels were added over time (see getInputPortLabel), so they are listed, not computed.
int ParametricEQModule::bandCvChannel(int band, int field) noexcept {
    static constexpr int kFreq[kOriginalBands] = {6, 2, 4, 8};
    static constexpr int kGain[kOriginalBands] = {7, 3, 5, 9};
    if (band < 0 || band >= kMaxBands || field < 0 || field >= kBandCvFields)
        return -1;
    if (band >= kOriginalBands)
        return kFirstBandCvChannel + (band - kOriginalBands) * kBandCvFields + field;
    return field == 0 ? kFreq[band] : field == 1 ? kGain[band] : 10 + band;
}

juce::String ParametricEQModule::getInputPortLabel(int i) const {
    if (const auto snap = snapInputLabel(i, ownJackCount()))
        return *snap;
    // Appended after the original four (ch2-5) so saved patches that modulate B2/B3 keep working; see
    // docs/modules/modulation.md#every-continuous-parameter-is-a-target. Bands 5-24's channels follow Pan and have no
    // jack of their own; the keys' jacks follow Pan's on the card.
    const juce::String cv[] = {"B2 Freq", "B2 Gain", "B3 Freq", "B3 Gain", "B1 Freq", "B1 Gain", "B4 Freq", "B4 Gain",
                               "B1 Q",    "B2 Q",    "B3 Q",    "B4 Q",    "Output",  "Mix",     "Pan"};
    if (const int raw = i - kUndrawnJackBase; raw >= kFirstBandCvChannel && raw < kFirstKeyChannel) {
        const int slot = raw - kFirstBandCvChannel;
        static constexpr const char* kField[kBandCvFields] = {"Freq", "Gain", "Q"};
        return "B" + juce::String(kOriginalBands + 1 + slot / kBandCvFields) + " " + kField[slot % kBandCvFields];
    }
    const int firstKeyJack = stereoVisibleInputCount(kNumCvInputs);
    if (i < firstKeyJack)
        return stereoInputLabel(i, kNumCvInputs, cv);
    for (int raw = kFirstKeyChannel; raw < kTotalInputChannels; ++raw)
        if (mapInputChannel(raw).visibleJackIndex == i) {
            const juce::String name = "Key " + juce::String(sidechainKeyIndexOf(raw) + 1);
            return isDualIO() ? name + ((raw - kFirstKeyChannel) % 2 == 0 ? " L" : " R") : name;
        }
    return {};
}

// The two bell bands sweep with their own laws (applyFreqCV, applyGainCV); every other knob follows the default.
float ParametricEQModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    for (const int band : kBellBandIndex) {
        const auto hz = [](float v) { return juce::jlimit(kMinFreq, kMaxFreq, v); };
        if (&param == bands[(size_t)band].freq)
            return synth::modlaw::exponentialSweepCv(hz(base), hz(value), kMinFreq, kMaxFreq);
        if (&param == bands[(size_t)band].gain)
            return synth::modlaw::offsetCv(base, value, kMaxGainDb);
    }
    return ModuleBase::cvForModulatedValue(param, base, value);
}

// A band's Freq, Gain and Q are reached through the knobs of the card's selected-band row (and the pop-out window's),
// never through a gutter jack of their own, so none of them takes a gutter row whichever band the card shows. Output
// is the one knob that always stays on the card.
std::vector<ModulationTarget> ParametricEQModule::getModulationTargets() const {
    std::vector<ModulationTarget> targets;
    static constexpr const char* kField[kBandCvFields] = {"Freq", "Gain", "Q"};
    for (int b = 0; b < kMaxBands; ++b)
        for (int f = 0; f < kBandCvFields; ++f)
            targets.push_back({"B" + juce::String(b + 1) + " " + kField[f], bandCvChannel(b, f),
                               "band" + juce::String(b + 1) + kField[f], true});
    targets.push_back({"Output", 14, "outputGain"});
    targets.push_back({"Mix", kMixCvChannel, "mix", true});
    targets.push_back({"Pan", kPanCvChannel, "pan", true});
    // Channel order, as the four-band module listed them, so the lists that follow it keep their order.
    std::sort(targets.begin(), targets.end(),
              [](const ModulationTarget& a, const ModulationTarget& b) { return a.channelIndex < b.channelIndex; });
    return withSnapTargets(std::move(targets));
}

int ParametricEQModule::sidechainKeyIndexOf(int raw) const {
    return raw >= kFirstKeyChannel && raw < kTotalInputChannels ? (raw - kFirstKeyChannel) / 2 : -1;
}

juce::uint32 ParametricEQModule::getShownKeys() const noexcept {
    juce::uint32 shown = getSidechainKeyMask() & ((1u << kNumKeys) - 1u);
    for (int key = 0; key < kNumKeys; ++key)
        if ((shown & (1u << key)) == 0) {
            shown |= 1u << key;
            break;
        }
    return shown | 1u;
}

int ParametricEQModule::getVisibleInputPortCount() const { return ownJackCount() + snapJackCount(); }

int ParametricEQModule::ownJackCount() const {
    int keys = 0;
    for (auto shown = getShownKeys(); shown != 0; shown &= shown - 1)
        ++keys;
    return stereoVisibleInputCount(kNumCvInputs) + keys * (isDualIO() ? 2 : 1);
}

// Raw channels past Pan up to the keys are reached only through a band's knob: they never take a jack, so each maps to
// a jack index of its own past every jack, and so does a key that is not shown. The shown keys take the jacks after
// Pan in order, with no gap, each split or joined with the Dual I/O toggle as the audio pair is.
LogicalPort ParametricEQModule::mapInputChannel(int raw) const {
    if (const auto snap = snapInputPort(raw, ownJackCount()))
        return *snap;
    if (raw < kFirstBandCvChannel)
        return mapStereoPairInput(raw, kNumCvInputs);
    LogicalPort port;
    port.visibleJackIndex = kUndrawnJackBase + raw;
    port.role = PortRole::ModCV;
    port.isPolyGroupHead = true;
    port.polyVoiceSpan = 1;
    const int key = sidechainKeyIndexOf(raw);
    if (key < 0)
        return port;

    port.role = PortRole::Sidechain;
    const int leg = (raw - kFirstKeyChannel) % 2;
    if (!isDualIO()) {
        port.visibleJackIndex -= leg;
        port.isPolyGroupHead = leg == 0;
        port.polyVoiceSpan = leg == 0 ? 2 : 1;
    }
    const auto shown = getShownKeys();
    if ((shown & (1u << key)) != 0) {
        int before = 0;
        for (int k = 0; k < key; ++k)
            before += (int)((shown >> k) & 1u);
        port.visibleJackIndex = stereoVisibleInputCount(kNumCvInputs) + (isDualIO() ? before * 2 + leg : before);
    }
    return port;
}

// Values come from the parameters, so the curve tracks an edit even with no audio flowing; a band's live CV value is
// overlaid per parameter, only while that parameter's own jack is driving it.
ParametricEQModule::BandSnapshots ParametricEQModule::getBandSnapshots() const {
    BandSnapshots out{};
    for (int b = 0; b < kMaxBands; ++b) {
        auto& snap = out[(size_t)b];
        const auto& band = bands[(size_t)b];
        snap.type = typeOf(b);
        snap.slopeDbPerOct = slopeOf(b);
        snap.enabled = band.on->get();
        snap.shown = snap.enabled || kept[(size_t)b].load(std::memory_order_relaxed);
        snap.freqHz = freqCVActive[(size_t)b].load(std::memory_order_relaxed)
                          ? resolvedFreq[(size_t)b].load(std::memory_order_relaxed)
                          : band.freq->get();
        snap.gainDb = gainCVActive[(size_t)b].load(std::memory_order_relaxed)
                          ? resolvedGain[(size_t)b].load(std::memory_order_relaxed)
                          : band.gain->get();
        snap.q = qCVActive[(size_t)b].load(std::memory_order_relaxed)
                     ? resolvedQ[(size_t)b].load(std::memory_order_relaxed)
                     : band.q->get();
    }
    return out;
}

// A parameter no snapshot moves keeps its exact value: the way through 0..1 would round it.
ParametricEQModule::BandSnapshot ParametricEQModule::getBandToEdit(int band) const {
    auto out = getBandSnapshots()[(size_t)band];
    const auto& from = bands[(size_t)band];
    const auto rest = [band](const std::array<std::atomic<bool>, kMaxBands>& cvActive,
                             const juce::AudioParameterFloat& param, float& value) {
        if (!cvActive[(size_t)band].load(std::memory_order_relaxed) && synth::snapshotsDrive(param))
            value = param.convertFrom0to1(synth::shownValueOf(param));
    };
    rest(freqCVActive, *from.freq, out.freqHz);
    rest(gainCVActive, *from.gain, out.gainDb);
    rest(qCVActive, *from.q, out.q);
    return out;
}

// The module may go (an undo, a deletion) while the handle is still out.
std::shared_ptr<void> ParametricEQModule::holdBand(int band) {
    if (!isValidBand(band))
        return {};
    for (auto* param : {bands[(size_t)band].freq, bands[(size_t)band].gain, bands[(size_t)band].q})
        param->beginChangeGesture();
    return std::shared_ptr<void>(this, [weak = juce::WeakReference<ParametricEQModule>(this), band](void*) {
        if (auto* eq = weak.get())
            for (auto* param : {eq->bands[(size_t)band].freq, eq->bands[(size_t)band].gain, eq->bands[(size_t)band].q})
                param->endChangeGesture();
    });
}

int ParametricEQModule::getEnabledBandCount() const {
    int count = 0;
    for (const auto& band : bands)
        if (band.on->get())
            ++count;
    return count;
}

ParametricEQModule::BandType ParametricEQModule::typeOf(int band) const noexcept {
    const int index = bands[(size_t)band].type->getIndex();
    return static_cast<BandType>(juce::jlimit(0, synth::eq::kNumBandTypes - 1, index));
}

int ParametricEQModule::slopeOf(int band) const noexcept {
    return synth::eq::slopeDbFor(bands[(size_t)band].slope->getIndex());
}

ParametricEQModule::BandType ParametricEQModule::getBandType(int band) const {
    return isValidBand(band) ? typeOf(band) : bandTypeFor(band);
}

int ParametricEQModule::getBandSlope(int band) const {
    return isValidBand(band) ? slopeOf(band) : synth::eq::slopeDbFor(synth::eq::kDefaultSlopeIndex);
}

// Switching a band on or deleting it both end its "kept" mark. The mark is cleared after the write: the write's own
// listener call (parameterValueChanged) marks a band going off as kept, which a delete then undoes.
void ParametricEQModule::setBandEnabled(int band, bool enabled) {
    if (!isValidBand(band))
        return;
    bands[(size_t)band].on->setValueNotifyingHost(enabled ? 1.0f : 0.0f);
    kept[(size_t)band].store(false, std::memory_order_relaxed);
    // A deleted band's audition would otherwise sound again the moment its slot is reused.
    if (enabled)
        return;
    auto heard = audition.load(std::memory_order_relaxed);
    const auto without = [band](std::uint32_t now) {
        if (isListening(now))
            return listenedBand(now) == band ? 0u : now;
        return now & ~bandBit(band);
    };
    while (!audition.compare_exchange_weak(heard, without(heard), std::memory_order_relaxed)) {
    }
}

void ParametricEQModule::setBandSwitchedOff(int band) {
    if (!isValidBand(band))
        return;
    kept[(size_t)band].store(true, std::memory_order_relaxed);
    bands[(size_t)band].on->setValueNotifyingHost(0.0f);
}

// Every way a band's On goes to off (the power button, an automation lane, a MIDI controller, the host, a patch) only
// switches it off: the band stays shown and its slot is not reused. Deleting is setBandEnabled(band, false) alone. May
// run on the audio thread (automation): atomic stores, nothing else. Only a band that was on is marked: loading a
// project or a patch writes every band's On, and a free slot written off must stay free.
void ParametricEQModule::parameterValueChanged(int parameterIndex, float newValue) {
    for (size_t b = 0; b < bands.size(); ++b)
        if (bands[b].on != nullptr && bands[b].on->getParameterIndex() == parameterIndex) {
            const bool on = newValue >= 0.5f;
            if (!on && wasOn[b].exchange(on, std::memory_order_relaxed))
                kept[b].store(true, std::memory_order_relaxed);
            wasOn[b].store(on, std::memory_order_relaxed);
            return;
        }
}

bool ParametricEQModule::isBandShown(int band) const {
    return isValidBand(band) && (bands[(size_t)band].on->get() || kept[(size_t)band].load(std::memory_order_relaxed));
}

// Only an off band's mark is saved: an on band is shown by its parameter, and a fresh or older EQ saves nothing. The
// band and key numbers are 1-based, as the parameter ids and the jacks are.
juce::var ParametricEQModule::getExtraState() const {
    juce::Array<juce::var> off;
    for (int b = 0; b < kMaxBands; ++b)
        if (kept[(size_t)b].load(std::memory_order_relaxed) && !bands[(size_t)b].on->get())
            off.add(b + 1);
    juce::Array<juce::var> picked;
    for (int key = 0; key < kNumKeys; ++key)
        if (const auto& pick = pickedKeys[(size_t)key]; pick.sourceUuid.isNotEmpty()) {
            auto* entry = new juce::DynamicObject();
            entry->setProperty("key", key + 1);
            entry->setProperty("source", pick.sourceUuid);
            entry->setProperty("name", pick.sourceName);
            picked.add(juce::var(entry));
        }
    if (off.isEmpty() && picked.isEmpty())
        return {};
    auto* obj = new juce::DynamicObject();
    if (!off.isEmpty())
        obj->setProperty("keptOff", off);
    if (!picked.isEmpty())
        obj->setProperty("pickedKeys", picked);
    return juce::var(obj);
}

void ParametricEQModule::setExtraState(const juce::var& state) {
    for (auto& k : kept)
        k.store(false, std::memory_order_relaxed);
    if (const auto* list = state.getProperty("keptOff", {}).getArray())
        for (const auto& v : *list)
            if (const int b = (int)v - 1; isValidBand(b) && (v.isInt() || v.isInt64() || v.isDouble()))
                kept[(size_t)b].store(true, std::memory_order_relaxed);
    pickedKeys = {};
    if (const auto* list = state.getProperty("pickedKeys", {}).getArray())
        for (const auto& v : *list)
            setPickedKey((int)v.getProperty("key", 0) - 1,
                         {v.getProperty("source", {}).toString(), v.getProperty("name", {}).toString()});
}

ParametricEQModule::PickedKey ParametricEQModule::getPickedKey(int key) const {
    return key >= 0 && key < kNumKeys ? pickedKeys[(size_t)key] : PickedKey{};
}

void ParametricEQModule::setPickedKey(int key, const PickedKey& picked) {
    if (key >= 0 && key < kNumKeys)
        pickedKeys[(size_t)key] = picked;
}

void ParametricEQModule::setBandFreq(int band, float freqHz) {
    if (isValidBand(band))
        setFloat(bands[(size_t)band].freq, juce::jlimit(kMinFreq, kMaxFreq, freqHz));
}

void ParametricEQModule::setBandGain(int band, float gainDb) {
    if (isValidBand(band))
        setFloat(bands[(size_t)band].gain, juce::jlimit(-kMaxGainDb, kMaxGainDb, gainDb));
}

void ParametricEQModule::setBandQ(int band, float q) {
    if (isValidBand(band))
        setFloat(bands[(size_t)band].q, juce::jlimit(kMinQ, kMaxQ, q));
}

void ParametricEQModule::setBandType(int band, BandType type) {
    if (isValidBand(band))
        setChoice(bands[(size_t)band].type, static_cast<int>(type));
}

void ParametricEQModule::setBandSlope(int band, int slopeDbPerOct) {
    if (!isValidBand(band))
        return;
    int nearest = 0;
    for (int i = 1; i < (int)synth::eq::kSlopesDbPerOct.size(); ++i)
        if (std::abs(synth::eq::kSlopesDbPerOct[(size_t)i] - slopeDbPerOct) <
            std::abs(synth::eq::kSlopesDbPerOct[(size_t)nearest] - slopeDbPerOct))
            nearest = i;
    setChoice(bands[(size_t)band].slope, nearest);
}

// The disabled shown slot whose home frequency is closest on a log axis, so a click down low lands on the low shelf
// and one up top on the high shelf. Only the four home slots: slots 5-24 are picked by findFreeBand.
int ParametricEQModule::findBandForNewPoint(float freqHz) const {
    int best = -1;
    float bestDistance = 0.0f;
    const float target = std::log(juce::jlimit(kMinFreq, kMaxFreq, freqHz));
    for (int b = 0; b < kOriginalBands; ++b) {
        if (isBandShown(b))
            continue;
        const float distance = std::abs(target - std::log(defaultFreqFor(b)));
        if (best < 0 || distance < bestDistance) {
            best = b;
            bestDistance = distance;
        }
    }
    return best;
}

int ParametricEQModule::findFreeBand() const {
    for (int b = 0; b < kMaxBands; ++b)
        if (!isBandShown(b))
            return b;
    return -1;
}

// The slot's type and settings are written before it switches on, so the band never plays its old shape.
int ParametricEQModule::addBand(float freqHz, BandType type) {
    const int band = findFreeBand();
    if (band < 0)
        return -1;
    setBandType(band, type);
    setBandFreq(band, freqHz);
    setBandGain(band, 0.0f);
    setBandQ(band, kDefaultQ);
    resetBandDynamics(band);
    setBandEnabled(band, true);
    return band;
}

ParametricEQModule::BandType ParametricEQModule::bandTypeFor(int index) noexcept {
    if (index == 0)
        return BandType::LowShelf;
    if (index == kOriginalBands - 1)
        return BandType::HighShelf;
    return BandType::Peak;
}

juce::String ParametricEQModule::rowLabelFor(int index) {
    switch (bandTypeFor(index)) {
    case BandType::LowShelf:
        return juce::String(index + 1) + " Low Shelf";
    case BandType::HighShelf:
        return juce::String(index + 1) + " High Shelf";
    default:
        break;
    }
    return juce::String(index + 1) + " Peak";
}

// Slots 1-4 keep their four-band homes. Slots 5-24 spread evenly on a log axis from 40 Hz to 16 kHz, so a band added
// there without a frequency still lands somewhere distinct.
float ParametricEQModule::defaultFreqFor(int index) noexcept {
    constexpr float shown[kOriginalBands] = {100.0f, 500.0f, 3000.0f, 8000.0f};
    const int slot = juce::jlimit(0, kMaxBands - 1, index);
    if (slot < kOriginalBands)
        return shown[slot];
    const float t = static_cast<float>(slot - kOriginalBands) / static_cast<float>(kMaxBands - kOriginalBands - 1);
    return 40.0f * std::pow(16000.0f / 40.0f, t);
}

float ParametricEQModule::responseDb(const BandSnapshots& bands, float outputGainDb, float freq) noexcept {
    float total = outputGainDb;
    for (const auto& band : bands)
        if (band.enabled)
            total += synth::eq::bandMagnitudeDb(band.type, band.freqHz, band.gainDb, band.q, freq, band.slopeDbPerOct);
    return total;
}

// Matches FilterModule's cutoff-CV feel, so a single LFO drives both the same way.
float ParametricEQModule::applyFreqCV(float base, float cv) noexcept {
    base = juce::jlimit(kMinFreq, kMaxFreq, base);
    cv = juce::jlimit(-1.0f, 1.0f, cv);
    if (cv == 0.0f)
        return base;
    return juce::jlimit(kMinFreq, kMaxFreq, synth::modlaw::exponentialSweep(base, cv, kMinFreq, kMaxFreq));
}

float ParametricEQModule::applyGainCV(float baseDb, float cv) noexcept {
    cv = juce::jlimit(-1.0f, 1.0f, cv);
    return juce::jlimit(-kMaxGainDb, kMaxGainDb, baseDb + cv * kMaxGainDb);
}
