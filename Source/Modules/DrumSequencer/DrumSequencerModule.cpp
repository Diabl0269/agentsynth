#include "DrumSequencerModule.h"
#include "Modules/ParameterText.h"
#include "Transport/TransportService.h"

namespace synth {

namespace {
constexpr double kClockNoiseSamples = 1.0e-3;
}

// The knobs with their cables, read on the sample asked for.
class DrumSequencerModule::Reader : public DrumSequencerControlReader {
public:
    Reader(const DrumSequencerModule& module, const juce::AudioBuffer<float>& buffer) noexcept
        : module_(module)
        , buffer_(buffer) {}

    DrumSequencerControls at(int sample) const noexcept override {
        DrumSequencerControls controls;
        controls.density = valueOf(*module_.densityParam_, sample);
        controls.chance = valueOf(*module_.chanceParam_, sample);
        controls.variation = valueOf(*module_.variationParam_, sample);
        controls.swing = valueOf(*module_.swingParam_, sample);
        controls.pattern =
            juce::jlimit(0, kDrumSequencerPatterns - 1, juce::roundToInt(valueOf(*module_.patternParam_, sample)) - 1);
        return controls;
    }

private:
    float valueOf(const juce::RangedAudioParameter& param, int sample) const noexcept {
        return module_.mods_.valueAt(buffer_, param, sample);
    }
    const DrumSequencerModule& module_;
    const juce::AudioBuffer<float>& buffer_;
};

DrumSequencerModule::DrumSequencerModule()
    : ModuleBase("Drum Sequencer", (int)kModTargets.size(), 0) {
    namespace ids = drum_sequencer_ids;
    addParameter(runParam_ = new juce::AudioParameterBool(ids::kRun, "Run", false));
    addParameter(bpmParam_ = new juce::AudioParameterFloat(
                     ids::kBpm, "BPM", juce::NormalisableRange<float>(30.0f, 300.0f), 120.0f, synth::bpmAttributes()));
    addParameter(syncParam_ = new juce::AudioParameterBool(ids::kSync, "Follow Transport", false));
    addParameter(patternParam_ = new juce::AudioParameterInt(ids::kPattern, "Pattern", 1, kDrumSequencerPatterns, 1));
    addParameter(densityParam_ = newFractionParameter(ids::kDensity, "Density", 0.5f));
    addParameter(chanceParam_ = newFractionParameter(ids::kChance, "Chance", 1.0f));
    addParameter(variationParam_ = newFractionParameter(ids::kVariation, "Variation", 0.0f));
    addParameter(swingParam_ = newFractionParameter(ids::kSwing, "Swing", 0.0f));
    mods_.bind(*this);

    bank_ = DrumSequencerBank::empty((std::uint32_t)juce::Random::getSystemRandom().nextInt());
    publish();
}

const DrumSequencerPattern& DrumSequencerModule::getPattern(int index) const {
    return bank_.patterns[(size_t)juce::jlimit(0, kDrumSequencerPatterns - 1, index)];
}

std::shared_ptr<const DrumCandidates> DrumSequencerModule::getCandidates(int index) const {
    return candidates_[(size_t)juce::jlimit(0, kDrumSequencerPatterns - 1, index)];
}

bool DrumSequencerModule::setPatternClip(int index, const Clip& clip) {
    if (!juce::isPositiveAndBelow(index, kDrumSequencerPatterns))
        return false;
    auto usable = clipAsDrumPattern(clip);
    if (!usable)
        return false;
    bank_.patterns[(size_t)index].clip = std::move(*usable);
    candidates_[(size_t)index] = nullptr;
    publish();
    return true;
}

void DrumSequencerModule::setDrumAmounts(int index, int pitch, DrumAmounts amounts) {
    if (!juce::isPositiveAndBelow(index, kDrumSequencerPatterns) || !juce::isPositiveAndBelow(pitch, 128))
        return;
    amounts.density = juce::jlimit(0.0f, 1.0f, amounts.density);
    amounts.chance = juce::jlimit(0.0f, 1.0f, amounts.chance);
    auto& drums = bank_.patterns[(size_t)index].drums;
    if (amounts == DrumAmounts{})
        drums.erase(pitch);
    else
        drums[pitch] = amounts;
    publish();
}

// Rebuilds only the candidates that were cleared, so dragging a drum's Density costs no expansion.
void DrumSequencerModule::publish() {
    auto tables = std::make_unique<DrumSequencerTables>();
    tables->seed = bank_.seed;
    for (size_t i = 0; i < bank_.patterns.size(); ++i) {
        tables->patterns[i] = makeDrumSequencerTable(bank_.patterns[i], candidates_[i]);
        candidates_[i] = tables->patterns[i].candidates;
    }
    handoff_.publish(std::move(tables));
    generation_.fetch_add(1, std::memory_order_release);
}

// No state at all (an undo to a node saved without one) keeps the patterns, as the Sequencer does.
void DrumSequencerModule::setExtraState(const juce::var& state) {
    if (state.isVoid())
        return;
    bank_ = DrumSequencerBank::fromVar(state, bank_.seed);
    candidates_.fill(nullptr);
    publish();
}

void DrumSequencerModule::prepareToPlay(double sampleRate, int samplesPerBlock) {
    juce::ignoreUnused(samplesPerBlock);
    sampleRate_ = sampleRate;
    clock_.reset();
    flushOnNextBlock_ = true; // a hosted synth keeps its voices through a prepare, so the note-offs are still owed
}

void DrumSequencerModule::stopOutput(juce::MidiBuffer& midi) {
    player_.stop(midi);
    clock_.reset();
    playing_.store(false, std::memory_order_relaxed);
}

void DrumSequencerModule::processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    if (handoff_.adopt())
        player_.tablesChanged();
    if (flushOnNextBlock_) {
        flushOnNextBlock_ = false;
        player_.stop(midiMessages);
    }
    if (isBypassed() || !runParam_->get())
        stopOutput(midiMessages);
    else
        renderPattern(buffer, midiMessages);
    // The input channels carry cables; nothing of them may leave as sound.
    buffer.clear();
}

void DrumSequencerModule::renderPattern(const juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    const auto* tables = handoff_.current();
    if (tables == nullptr || buffer.getNumSamples() <= 0)
        return;

    // Locked only to our own transport; a foreign host's playhead falls back to the module's BPM.
    SequencerClockBlock block;
    DrumSequencerLoop loop;
    if (auto* transport = syncParam_->get() ? dynamic_cast<TransportService*>(getPlayHead()) : nullptr) {
        const auto& info = transport->getCurrentBlockInfo();
        if (!info.playing) {
            stopOutput(midiMessages);
            return;
        }
        block = clock_.synced(info, 1.0);
        if (info.looping)
            loop = {info.loopEndPpq - info.loopStartPpq, info.wrapsAtBlockEnd};
    } else {
        const double bpm = (double)mods_.valueAt(buffer, *bpmParam_, 0);
        block = clock_.freeRunning(buffer.getNumSamples(), bpm, sampleRate_, 1.0);
        // The clock's running total carries rounding noise: without this a hit due on the next block's first sample
        // could sound on this block's last.
        for (int i = 0; i < block.count; ++i)
            block.segments[(size_t)i].uEnd -= kClockNoiseSamples / block.segments[(size_t)i].samplesPerUnit;
    }

    const Reader reader(*this, buffer);
    player_.render(block, loop, *tables, reader, midiMessages, buffer.getNumSamples());
    storePlayback(reader.at(buffer.getNumSamples() - 1));
}

void DrumSequencerModule::storePlayback(const DrumSequencerControls& controls) noexcept {
    playingPattern_.store(player_.pattern(), std::memory_order_relaxed);
    playingPass_.store(player_.pass(), std::memory_order_relaxed);
    playingBeat_.store(player_.beatInPattern(), std::memory_order_relaxed);
    playingDensity_.store(controls.density, std::memory_order_relaxed);
    playingVariation_.store(controls.variation, std::memory_order_relaxed);
    playing_.store(true, std::memory_order_relaxed);
}

DrumSequencerModule::Playback DrumSequencerModule::getPlayback() const noexcept {
    return {playing_.load(std::memory_order_relaxed),        playingPattern_.load(std::memory_order_relaxed),
            playingPass_.load(std::memory_order_relaxed),    playingBeat_.load(std::memory_order_relaxed),
            playingDensity_.load(std::memory_order_relaxed), playingVariation_.load(std::memory_order_relaxed)};
}

} // namespace synth
