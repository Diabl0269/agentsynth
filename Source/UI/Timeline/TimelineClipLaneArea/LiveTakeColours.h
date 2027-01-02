// LiveTakeColours.h -- the inks of the clip surfaces that are not a clip yet (a take being recorded, the Draw tool's
// ghost, the Split line), all derived from the colour of the track they will land on, so nothing changes hue when the
// clip becomes real.
#pragma once

#include "UI/Timeline/TimelineClipLaneArea/WaveformDraw.h"
#include "UI/Timeline/TrackColour.h"

namespace synth::ui {

// A take's translucent body over the lane, its outline, and the ink of its note lines.
struct LiveTakeColours {
    juce::Colour fill, edge, ink, onLane; // `onLane` is the body as it shows over the lane background
};

// `track` is the drawn track colour (dimmed when muted, DrawnMuted.h); `laneBg` what the lane paints under a clip.
inline LiveTakeColours liveTakeColoursFor(juce::Colour track, juce::Colour laneBg) {
    LiveTakeColours out;
    out.fill = track.withMultipliedAlpha(0.12f);
    out.onLane = laneBg.overlaidWith(out.fill);
    out.ink = readableOn(track, out.onLane, kWaveformMinContrast);
    out.edge = out.ink.withAlpha(0.55f);
    return out;
}

// The waveform of a take being recorded: the track's own shade, not the near-lane shade the pale body would give.
inline WaveformInk liveTakeWaveformInk(const LiveTakeColours& take) {
    const auto target = colourLuminance(take.onLane) > 0.12f ? juce::Colours::black : juce::Colours::white;
    return {take.ink, take.ink.interpolatedWith(target, 0.45f), take.ink};
}

// The Split line over a clip that shows as `clipOnLane`: a shade of the clip's own track colour pushed toward black
// or white, whichever stands further from the clip.
inline juce::Colour splitLineInkFor(juce::Colour track, juce::Colour clipOnLane) {
    const auto solid = clipOnLane.overlaidWith(track);
    const auto target =
        colourContrast(juce::Colours::black, clipOnLane) > colourContrast(juce::Colours::white, clipOnLane)
            ? juce::Colours::black
            : juce::Colours::white;
    constexpr float kMinContrast = 4.5f; // above the waveform's own, so the line is not read as a spike
    for (int step = 3; step < 10; ++step) {
        const auto candidate = solid.interpolatedWith(target, (float)step * 0.1f);
        if (colourContrast(candidate, clipOnLane) >= kMinContrast)
            return candidate;
    }
    return target;
}

} // namespace synth::ui
