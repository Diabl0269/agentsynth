#pragma once

// What one Sample/Granular block reads once; shared by the files that render it.

#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/SamplerModule.h"

// Every value a Sample/Granular block reads once. `midiSemis` and `baseIncrement` change mid-block: a same-block
// Note-On (legato, or a loop-restart Note-Off+Note-On pair) retunes them so the new note plays at its own pitch.
struct SamplerModule::SampleBlock {
    int ns = 0;
    int sampleFrames = 0;
    const float* srcL = nullptr;
    const float* srcR = nullptr;
    double rateRatio = 1.0;
    float effectiveRootNote = 60.0f;
    float midiSemis = 0.0f;
    float basePitch = 0.0f;
    float baseFineSemis = 0.0f;
    float baseEnd = 1.0f;
    bool reverse = false;
    float baseStart = 0.0f;
    float baseGrainMs = 80.0f;
    float baseDensity = 20.0f;
    float baseSpray = 0.0f;
    float basePitchSpread = 0.0f;
    float baseStereoSpread = 0.0f;
    float baseScan = 0.0f;
    synth::sampler::GrainShape shape = synth::sampler::GrainShape::Hann;
    bool chords = false;
    bool granular = false;
    bool looping = true;
    float grainNorm = 1.0f;
    float cloudNorm = 1.0f; // grainNorm's Granular value in any mode: chord voices fading out after a mode switch
    double baseIncrement = 1.0;
    float releaseStep = 1.0f; // Granular envelope fall per sample (the one cloud and the chord voices)
    float modulatedStart = 0.0f;
    double lastRegionEnd = 0.0; // the region at the block's last sample, for the playhead readout
    double lastRegionLength = 0.0;
    const synth::PitchKey* key = nullptr; // what the Pitch cable and Spread land on, or none
    bool stacked = false;                 // Sample mode renders unison copies
};
