#pragma once

// LfoCurveAccess.h -- how an LFO's modulator row reads and replaces the shape the LFO plays, without seeing the graph.
#include "Modules/WavetableOscillatorModule/TableSketch.h"
#include <juce_audio_processors/juce_audio_processors.h>

class AppUndoManager;
class AudioEngine;

namespace synth::ui {

struct LfoCurveAccess {
    virtual ~LfoCurveAccess() = default;
    /** The shape the LFO `uuid` plays now, to draw on; an empty sketch when it has none to show (random steps). */
    virtual wavetable::TableSketch getShape(const juce::String& uuid) = 0;
    /** Makes `wave` the LFO's shape and picks Custom, as one undo step. */
    virtual void setShape(const juce::String& uuid, const synth::LfoCustomWave& wave) = 0;
};

/** The app's own: the LFOs in the engine's graph. */
class GraphLfoCurves final : public LfoCurveAccess {
public:
    GraphLfoCurves(AudioEngine& engine, AppUndoManager& undo)
        : engine_(engine)
        , undo_(undo) {}

    wavetable::TableSketch getShape(const juce::String& uuid) override;
    void setShape(const juce::String& uuid, const synth::LfoCustomWave& wave) override;

private:
    AudioEngine& engine_;
    AppUndoManager& undo_;
};

} // namespace synth::ui
