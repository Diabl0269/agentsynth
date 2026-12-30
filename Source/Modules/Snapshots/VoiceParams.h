// VoiceParams.h -- how a module's render reads a knob for one voice: the voice's own value while its notes move the
// snapshot ring, else the live parameter exactly as get() gives it. Audio thread only.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace synth {

class ModuleSnapshots;
class SnapshotVoices;

class VoiceParams {
public:
    /** At the start of every block, whatever its mode; no voice is selected. */
    void begin(const ModuleSnapshots* snapshots) noexcept;
    /** False: every voice plays the live parameters, so the module takes its usual path. */
    bool perNote() const noexcept { return voices_ != nullptr; }
    /** Whose values get() gives from here on; -1 for the live parameters. */
    void select(int voice) noexcept { voice_ = voice; }

    float get(const juce::AudioParameterFloat& p) const noexcept { return isOwn(p) ? own(p) : p.get(); }
    int get(const juce::AudioParameterInt& p) const noexcept { return isOwn(p) ? juce::roundToInt(own(p)) : p.get(); }
    /** The chosen index. */
    int get(const juce::AudioParameterChoice& p) const noexcept {
        return isOwn(p) ? juce::roundToInt(own(p)) : p.getIndex();
    }
    bool get(const juce::AudioParameterBool& p) const noexcept { return isOwn(p) ? own(p) >= 0.5f : p.get(); }

private:
    bool isOwn(const juce::AudioProcessorParameter& p) const noexcept {
        return voices_ != nullptr && voice_ >= 0 && isDriven(p);
    }
    bool isDriven(const juce::AudioProcessorParameter& p) const noexcept;
    float own(const juce::AudioProcessorParameter& p) const noexcept;

    const ModuleSnapshots* snapshots_ = nullptr;
    const SnapshotVoices* voices_ = nullptr;
    int voice_ = -1;
};

} // namespace synth
