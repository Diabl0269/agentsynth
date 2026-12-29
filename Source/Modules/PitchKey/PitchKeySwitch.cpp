#include "Modules/PitchKey/PitchKeySwitch.h"
#include "Modules/ModuleBase.h"
#include "Modules/Sequencer/SequencerModuleBase.h"
#include "Modules/Sequencer/SequencerScaleSnap.h"
#include "Transport/TransportService.h"

namespace synth {

namespace {
constexpr int kNoScale = 0; // sequencerScaleChoices()[0]
constexpr int kEveryNote = 0xFFF;
} // namespace

// The own key uses the Sequencer's Key and Scale lists, so a key means the same everywhere and one picker serves all.
void PitchKeySwitch::addParametersTo(juce::AudioProcessor& module) {
    namespace ids = pitch_key_ids;
    module.addParameter(switch_ = new juce::AudioParameterBool(ids::kSwitch, "Song Key", false));
    module.addParameter(follow_ = new juce::AudioParameterBool(ids::kFollow, "Follow Song Key", true));
    module.addParameter(root_ = new juce::AudioParameterChoice(
                            ids::kRoot, "Key", {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}, 0));
    module.addParameter(scale_ =
                            new juce::AudioParameterChoice(ids::kScale, "Scale", sequencerScaleChoices(), kNoScale));
    module.addParameter(customMask_ =
                            new juce::AudioParameterInt(ids::kCustomMask, "Scale Notes", 1, kEveryNote, kEveryNote));
}

void PitchKeySwitch::beginBlock(juce::AudioPlayHead* playHead) noexcept {
    key_ = {};
    if (!switch_->get() || *idleReason() != 0)
        return;
    if (follow_->get()) {
        const auto* transport = dynamic_cast<TransportService*>(playHead);
        const std::uint32_t packed = transport != nullptr ? transport->getSongKeyPacked() : 0u;
        if ((packed & (1u << 16)) != 0)
            key_ = {true, (int)((packed >> 12) & 0xF), (std::uint16_t)(packed & 0xFFF)};
        return;
    }
    const int scale = scale_->getIndex();
    if (scale == kNoScale)
        return;
    const auto& presets = builtInScalePresets();
    const bool preset = scale <= (int)presets.size();
    key_ = {true, root_->getIndex(), preset ? presets[(size_t)(scale - 1)].mask : (std::uint16_t)customMask_->get()};
}

std::optional<MusicalScale> PitchKeySwitch::getOwnKey() const {
    const int scale = scale_->getIndex();
    if (scale == kNoScale)
        return std::nullopt;
    auto key = sequencerScale(root_->getIndex(), scale, (std::uint16_t)customMask_->get());
    key.name = sequencerScaleChoices()[scale];
    return key;
}

std::optional<MusicalScale> PitchKeySwitch::resolvedKey(const std::optional<MusicalScale>& songKey) const {
    return followsSongKey() ? songKey : getOwnKey();
}

void PitchKeySwitch::setOwnKey(const std::optional<MusicalScale>& key) {
    const auto values = SequencerModuleBase::ownKeyValuesFor(key);
    const auto set = [](juce::RangedAudioParameter& param, float value) {
        param.setValueNotifyingHost(param.convertTo0to1(value));
    };
    if (values.customMask.has_value())
        set(*customMask_, (float)*values.customMask);
    set(*root_, (float)values.root);
    set(*scale_, (float)values.scaleIndex);
    set(*follow_, 0.0f);
}

void PitchKeySwitch::followSongKey() { follow_->setValueNotifyingHost(1.0f); }

void PitchKeySwitch::restoreMissing(const std::function<bool(const char* id)>& stored) {
    if (!stored(pitch_key_ids::kSwitch))
        *switch_ = false;
    if (!stored(pitch_key_ids::kFollow))
        *follow_ = scale_->getIndex() == kNoScale;
}

void PitchKeySwitchDelete::operator()(PitchKeySwitch* pitchKey) const noexcept { delete pitchKey; }

} // namespace synth

void ModuleBase::addPitchKey(const char* pitchParamId, float semitonesPerCv) {
    jassert(pitchKey_ == nullptr);
    pitchKey_.reset(new synth::PitchKeySwitch(pitchParamId, semitonesPerCv));
    pitchKey_->addParametersTo(*this);
}

void ModuleBase::restorePitchKey(const std::function<bool(const char* id)>& stored) {
    if (pitchKey_ != nullptr)
        pitchKey_->restoreMissing(stored);
}
