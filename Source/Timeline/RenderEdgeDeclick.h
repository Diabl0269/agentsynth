#pragma once

#include "Transport/TempoMap.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

namespace synth {

// The fades a rendered clip gets where it cuts a sounding signal (docs/timeline/render-to-audio.md#what-is-rendered).
struct RenderEdgeFades {
    double fadeInBeats = 0.0;
    double fadeOutBeats = 0.0;
};

// The edge fade: what other DAWs' "create fades on clip edges" uses at most.
constexpr double kRenderEdgeFadeSeconds = 0.004;
// An edge counts as sounding when the signal within this much of it reaches kRenderEdgeSilentPeak.
constexpr double kRenderEdgeWindowSeconds = 0.001;
constexpr float kRenderEdgeSilentPeak = 0.001f; // -60 dBFS

// Test seam: a test turns the fades off to measure the render's edges as they were without them. On by default.
bool& renderEdgeFadesEnabledForTest();

// Pure. The largest |sample| of any channel within +-halfWindowSeconds of `seconds` in the reader's file (the part that
// lies in the file; 0 when none does).
float peakAroundSeconds(juce::AudioFormatReader& reader, double seconds, double halfWindowSeconds);

// Pure. The fades for a clip that plays [startSeconds, endSeconds] of the reader's file: kRenderEdgeFadeSeconds at an
// edge whose window peaks above kRenderEdgeSilentPeak, converted to beats at that edge's tempo. `startBeat` and
// `endBeat` are the clip's span on the timeline.
RenderEdgeFades measureRenderEdgeFades(juce::AudioFormatReader& reader, const TempoMapData& tempo, double startBeat,
                                       double endBeat, double startSeconds, double endSeconds);

// The same for the WAV at `file`; none when it cannot be read.
RenderEdgeFades measureRenderEdgeFades(const juce::File& file, const TempoMapData& tempo, double startBeat,
                                       double endBeat, double startSeconds, double endSeconds);

} // namespace synth
