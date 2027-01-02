// SamplerModuleState.cpp -- the Sampler's parameters, jacks, saved state and sample publication.
#include "Modules/ModulationLaws.h"
#include "Modules/Sampler/SamplerChordVoices.h"
#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/Sampler/SamplerGrainFeed.h"
#include "Modules/Sampler/SamplerUnison.h"
#include "Modules/SamplerModule.h"

// Instrument-mode parameters sit after every older one (saved projects keep their order); time knobs are skewed.
void SamplerModule::addInstrumentParameters() {
    addParameter(attackParam = new juce::AudioParameterFloat("attack", "Attack",
                                                             juce::NormalisableRange<float>(0.001f, 2.0f, 0.0f, 0.3f),
                                                             0.002f, synth::secondsAttributes()));
    addParameter(releaseParam = new juce::AudioParameterFloat("release", "Release",
                                                              juce::NormalisableRange<float>(0.01f, 8.0f, 0.0f, 0.4f),
                                                              0.6f, synth::secondsAttributes()));
    addParameter(toneParam = synth::newFractionParameter("tone", "Tone", 1.0f));
    addParameter(feelParam = synth::newFractionParameter("feel", "Feel", 0.7f));
    addParameter(voicesParam = new juce::AudioParameterInt(juce::ParameterID("voices", 1), "Voices", 1,
                                                           synth::sampler::VoicePool::kMaxVoices, 16));
    addParameter(releaseSoundParam = new juce::AudioParameterBool("releaseSound", "Release Sound", true));
    addParameter(glideParam = new juce::AudioParameterFloat("glide", "Glide",
                                                            juce::NormalisableRange<float>(0.0f, 2.0f, 0.0f, 0.4f),
                                                            0.0f, synth::secondsAttributes()));
    addParameter(monoParam = new juce::AudioParameterBool("mono", "Mono", false));
}

// The Granular motion parameters sit after every older one, so saved projects keep their order. Chords is on for a
// new Sampler; a stored one without the key keeps one cloud (applyStoredParamDefaults).
// The grain clouds live behind pointers so this module's header, which much of the app includes, stays free of them.
void SamplerModule::GranularDelete::operator()(synth::sampler::GrainCloud* cloud) const noexcept { delete cloud; }
void SamplerModule::GranularDelete::operator()(synth::sampler::ChordVoices* voices) const noexcept { delete voices; }

void SamplerModule::addGranularMotionParameters() {
    grainCloud.reset(new synth::sampler::GrainCloud());
    chordVoices.reset(new synth::sampler::ChordVoices());
    grainFeed = std::make_shared<synth::sampler::GrainFeed>();
    grainCloud->setReporter(grainFeed.get(), 0);
    chordVoices->setReporter(*grainFeed);
    addParameter(pitchSpreadParam = synth::newRangedParameter("pitchSpread", "Pitch Spread", 0.0f, kMaxPitchSpread,
                                                              0.0f, synth::semitonesAttributes()));
    addParameter(stereoSpreadParam = synth::newFractionParameter("stereoSpread", "Stereo Spread", 0.0f));
    addParameter(scanParam = synth::newRangedParameter("scan", "Scan", -kMaxScanPercent, kMaxScanPercent, 0.0f,
                                                       synth::percentAttributes()));
    addParameter(grainShapeParam =
                     new juce::AudioParameterChoice("grainShape", "Grain Shape", {"Hann", "Smooth", "Sharp"}, 0));
    addParameter(chordsParam = new juce::AudioParameterBool("chords", "Chords", true));
}

void SamplerModule::applyStoredParamDefaults(const juce::NamedValueSet& storedParams, bool trusted) {
    restorePitchKey([&](const char* key) { return storedParams.contains(key); });
    if (trusted && !storedParams.contains("chords"))
        *chordsParam = false;
    // A state without them predates them: one copy and no slide, whatever this module holds now.
    if (trusted && !storedParams.contains("unison"))
        *unisonParam = 1;
    if (trusted && !storedParams.contains("sampleGlide"))
        *noteGlideParam = 0.0f;
}

void SamplerModule::setStateInformation(const void* data, int sizeInBytes) {
    ModuleBase::setStateInformation(data, sizeInBytes);
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName("ModuleState"))
        return;
    restorePitchKey([&](const char* key) { return xml->hasAttribute(key); });
    if (!xml->hasAttribute("chords"))
        *chordsParam = false;
    if (!xml->hasAttribute("unison"))
        *unisonParam = 1;
    if (!xml->hasAttribute("sampleGlide"))
        *noteGlideParam = 0.0f;
}

// Fine's CV adds semitones (kFineCVCh in both render paths) to a knob held in cents.
float SamplerModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == fineParam)
        return synth::modlaw::offsetCv(base, value, synth::modlaw::kCentsPerCv);
    if (&param == detuneParam)
        return synth::modlaw::offsetCv(base, value, synth::modlaw::kCentsPerCv);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

std::vector<ModulationTarget> SamplerModule::getModulationTargets() const {
    // Trigger (ch 0) is deliberately absent: a gate must arrive un-attenuated, so it must not be auto-wrapped in an
    // attenuverter.
    return withSnapTargets(
        {{"Pitch", kPitchCVCh},
         {"Start", kPositionCVCh},
         {"Grain Size", kGrainSizeCVCh},
         {"Density", kDensityCVCh},
         {"Spray", kSprayCVCh},
         {"Level", kLevelCVCh},
         {"Root Note", kRootNoteCVCh, "rootNote"},
         {"End", kEndCVCh, "end"},
         {"Fine", kFineCVCh, "fine"},
         // Reached through their knobs only: the knobs show in Instrument mode, so no gutter jacks.
         {"Attack", kAttackCVCh, "attack", true},
         {"Release", kReleaseCVCh, "release", true},
         {"Tone", kToneCVCh, "tone", true},
         {"Feel", kFeelCVCh, "feel", true},
         {"Voices", kVoicesCVCh, "voices", true},
         {"Glide", kGlideCVCh, "glide", true},
         // The Granular motion knobs are on the card in every mode (dimmed outside Granular): reached through them.
         {"Pitch Spread", kPitchSpreadCVCh, "pitchSpread", true},
         {"Stereo Spread", kStereoSpreadCVCh, "stereoSpread", true},
         {"Scan", kScanCVCh, "scan", true},
         // Unison and Note Glide live in the More row: reached through their knobs only.
         {"Unison", kUnisonCVCh, "unison", true},
         {"Detune", kDetuneCVCh, "detune", true},
         {"Blend", kBlendCVCh, "blend", true},
         {"Width", kWidthCVCh, "width", true},
         {"Note Glide", kNoteGlideCVCh, "sampleGlide", true}});
}

juce::String SamplerModule::getInputPortLabel(int i) const {
    static const char* const labels[] = {"Trig",  "Pitch",     "Start",  "Grain Size", "Density",      "Spray",
                                         "Level", "Root Note", "End",    "Fine",       "Attack",       "Release",
                                         "Tone",  "Feel",      "Voices", "Glide",      "Pitch Spread", "Stereo Spread",
                                         "Scan",  "Unison",    "Detune", "Blend",      "Width",        "Note Glide"};
    static_assert(std::size(labels) == kNumChannels, "one label per input channel");
    if (const auto snap = snapInputLabel(i, kNumChannels))
        return *snap;
    return (i >= 0 && i < kNumChannels) ? juce::String(labels[i]) : ModuleBase::getInputPortLabel(i);
}

LogicalPort SamplerModule::mapInputChannel(int raw) const {
    if (raw >= 0 && raw < kNumChannels) {
        LogicalPort p;
        p.visibleJackIndex = raw;
        p.role = (raw == kTriggerCh) ? PortRole::Gate : PortRole::ModCV;
        p.isPolyGroupHead = true;
        p.polyVoiceSpan = 1;
        return p;
    }
    return snapInputPort(raw, kNumChannels).value_or(ModuleBase::mapInputChannel(raw));
}

// A file still decoding (a project opening) is what the module holds: a save or undo snapshot taken before it lands
// keeps it. So is a restored file that could not be read (an unplugged drive): saving must not forget it. The sample
// file and the instrument are both held; the play mode picks which one sounds.
juce::var SamplerModule::getExtraState() const {
    const juce::String path = pendingPath.isNotEmpty()   ? pendingPath
                              : missingPath.isNotEmpty() ? missingPath
                                                         : loadedPath;
    const auto& source = instrumentSlot.sourceToSave();
    if (path.isEmpty() && source.kind == synth::sampler::InstrumentSource::Kind::None)
        return {};
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    if (path.isNotEmpty())
        state->setProperty(synth::module_file_keys::kSampleFile, path);
    synth::sampler::writeInstrumentState(source, *state);
    return juce::var(state.get());
}

void SamplerModule::setExtraState(const juce::var& state) {
    const auto* obj = state.getDynamicObject();
    const auto path = obj ? obj->getProperty(synth::module_file_keys::kSampleFile).toString() : juce::String();
    if (path.isNotEmpty() && !deferSampleLoad(juce::File(path)))
        loadSampleFile(juce::File(path), /*fromRestoredState=*/true);
    else if (path.isEmpty() && (loadedPath.isNotEmpty() || pendingPath.isNotEmpty() || missingPath.isNotEmpty()))
        clearSample(); // a state with no file: undo of the first load drops the sample
    if (obj)
        instrumentSlot.restore(synth::sampler::readInstrumentState(*obj));
    else
        instrumentSlot.clear();
}

// A file the user just picked free-runs until something is patched in; one restored from saved state waits for a
// trigger or a note, so opening a project never makes a sound by itself.
bool SamplerModule::installSample(SampleData::Ptr loaded, bool fromRestoredState) {
    if (loaded == nullptr)
        return false;
    if (loaded->truncated) {
        // One line per load -- not a per-block/per-sample log, so it cannot spam the in-app console.
        juce::Logger::writeToLog("SamplerModule: '" + loaded->fileName + "' truncated to " +
                                 juce::String(kMaxSampleSeconds, 0) + "s.");
    }
    restoredFromState.store(fromRestoredState, std::memory_order_relaxed);
    publishSample(loaded);
    return true;
}

// Drops anything the audio thread has already let go of (refcount 1 == only this array holds it). Done here, on the
// message thread, so no destructor ever runs on the audio thread.
void SamplerModule::publishSample(SampleData::Ptr newSample) {
    for (int i = retainedSamples.size(); --i >= 0;)
        if (retainedSamples[i]->getReferenceCount() == 1)
            retainedSamples.remove(i);

    if (newSample != nullptr)
        retainedSamples.add(newSample);

    {
        const juce::SpinLock::ScopedLockType lock(sampleLock);
        activeSample = newSample;
    }

    missingPath.clear();
    loadedPath = newSample != nullptr ? newSample->filePath : juce::String();
    loadedName = newSample != nullptr ? newSample->fileName : juce::String();
    sampleGeneration.fetch_add(1);
    resetPlayback();
}

// Inside a project open on screen (DeferredAssetLoads::active()) the file decodes on a worker and is installed through
// installSample here later, unless something loaded or cleared the module since (the serial moved) or the module is
// gone (the weak reference). False outside such an open: the caller decodes now.
bool SamplerModule::deferSampleLoad(const juce::File& file) {
    auto* loads = synth::DeferredAssetLoads::active();
    if (loads == nullptr)
        return false;
    const int serial = ++fileLoadSerial;
    pendingPath = file.getFullPathName();
    juce::WeakReference<SamplerModule> self(this);
    loads->enqueue(synth::DeferredAssetLoads::Kind::Sample, this, [self, serial, file] {
        auto decoded = decodeSampleFile(file);
        return synth::DeferredAssetLoads::Install([self, serial, decoded, file] {
            auto* module = self.get();
            if (module == nullptr || module->fileLoadSerial != serial)
                return;
            module->pendingPath.clear();
            if (!module->installSample(decoded, /*fromRestoredState=*/true))
                module->missingPath = file.getFullPathName();
        });
    });
    return true;
}

void SamplerModule::resetPlayback() {
    playhead = -1.0;
    envelope = 0.0f;
    envelopeTarget = 0.0f;
    lastGate = false;
    triggerEverConnected = false;
    grainCloud->reset();
    scanOffset = 0.0;
    unison->stack.reset();
    unison->heads = {};
    unison->glide.reset();
    unison->glideTarget = 1.0f;
    chordVoices->reset();
    chordActive = false;
    chordTail = false;
    playheadNorm.store(0.0f);
    playingFlag.store(false);
}
