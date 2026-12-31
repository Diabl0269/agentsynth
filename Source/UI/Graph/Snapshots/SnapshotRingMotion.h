#pragma once

// SnapshotRingMotion.h -- how far a ring that modulation moves takes a control from where it rests, for the rings drawn
// round a card's or a folded macro's knobs. Message thread only. See docs/modules/snapshots.md#on-the-card.
#include "AudioEngine/ModulationRoutingTypes.h"
#include "SnapshotKnobDisplay.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <vector>

class GraphEditor;

namespace synth {
class ModuleSnapshots;
}

namespace synth::ui {

/** One look at the canvas' modulation: make one per frame, ask it about every control. */
class SnapshotRingMotion {
public:
    explicit SnapshotRingMotion(GraphEditor& editor);
    bool movesAny() const noexcept { return !moved_.empty(); }
    /** A cable moves the ring of `map`, or that of a macro whose map moves `map`'s ring. */
    bool moves(const ModuleSnapshots& map) const;
    /** 0..1 of the control's range, from `shown`; nullopt for a control the ring leaves alone. `live` is the value
     *  without what its own cable adds. */
    std::optional<float> movementOf(const juce::AudioProcessorParameter& param, float live, float shown) const;
    /** Adds what the moved rings do to the visible knobs among `controls`: to the ring a knob's own cable has in
     *  `infos`, else as a ring of its own on ringChannelOf(). */
    void addTo(std::vector<ModulationDisplayInfo>& infos,
               const std::vector<SnapshotKnobDisplay::Control>& controls) const;

private:
    GraphEditor& editor_;
    std::vector<const ModuleSnapshots*> moved_;
};

/** Stands in for the input channel in the ring of a knob that no cable of its own moves; past every real one. */
int ringChannelOf(const juce::AudioProcessorParameter& param, bool hosted);

/** 0..1: what `control` shows of a parameter that snapshots drive, where its ring starts; nullopt for any other. */
std::optional<float> shownWhileDriven(const SnapshotKnobDisplay::Control& control);

/** The value the sound has for `param` without its own cable's modulation, which has a ring of its own. `module` is the
 *  processor the parameter belongs to. */
float liveValueWithoutCable(const juce::AudioProcessor* module, const juce::AudioProcessorParameter& param,
                            bool hosted);

} // namespace synth::ui
