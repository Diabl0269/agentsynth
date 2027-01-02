#pragma once

// FrequencyFineGrid.h -- the frequency lines a zoomed log axis has room for between 100, 1k and 10k: 200, 300 ...
// first, then tenths of those steps, then hundredths, each kind easing in as its lines move apart. Shared by the EQ
// curve and the Custom filter's shape curve. Pure.
#include <cmath>
#include <juce_core/juce_core.h>
#include <vector>

namespace synth::ui {

struct FineFrequencyLine {
    float hz = 0.0f;
    juce::String label; ///< "300", "1.2k"
    float alpha = 0.0f;
    float labelAlpha = 0.0f;
};

/** The lines over `fromHz`..`toHz` with an octave drawn `pxPerOctave` wide, the decades themselves left out. */
inline std::vector<FineFrequencyLine> fineFrequencyLines(float fromHz, float toHz, double pxPerOctave) {
    constexpr double kLineStartsPx = 14.0, kLineWholePx = 28.0;
    constexpr double kLabelStartsPx = 40.0, kLabelWholePx = 60.0;
    std::vector<FineFrequencyLine> lines;
    if (!(fromHz > 0.0f) || !(toHz > fromHz) || pxPerOctave <= 0.0)
        return lines;
    const auto ramp = [](double px, double starts, double whole) {
        return (float)juce::jlimit(0.0, 1.0, (px - starts) / (whole - starts));
    };
    for (double decade = std::pow(10.0, std::floor(std::log10((double)fromHz))); decade <= (double)toHz;
         decade *= 10.0) {
        for (const int parts : {1, 10, 100}) { // a step of the decade, its tenths, its hundredths
            const double step = decade / parts;
            const int first = juce::jmax(parts, (int)std::ceil((double)fromHz / step));
            const int last = juce::jmin(10 * parts - 1, (int)std::floor((double)toHz / step));
            for (int k = first; k <= last; ++k) {
                if (k == parts || (parts > 1 && k % 10 == 0))
                    continue; // a coarser line
                const double hz = step * k;
                const double gapPx = std::log2((double)(k + 1) / (double)k) * pxPerOctave;
                const float alpha = ramp(gapPx, kLineStartsPx, kLineWholePx);
                if (alpha <= 0.0f)
                    break; // the gaps only shrink from here on
                juce::String label = hz >= 1000.0 ? juce::String(hz / 1000.0, 3) : juce::String(hz, 2);
                label = label.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
                lines.push_back(
                    {(float)hz, hz >= 1000.0 ? label + "k" : label, alpha, ramp(gapPx, kLabelStartsPx, kLabelWholePx)});
            }
        }
    }
    return lines;
}

/** Where to sample a response drawn `width` pixels wide, as places 0..1: `count` even ones, and between those on
 *  `shown` (the part that can be seen) as many more as keep the line round when it is drawn zoomed in. */
inline std::vector<double> zoomedSamples(int count, float width, juce::Range<float> shown) {
    constexpr double kSamplePx = 5.0;
    const double stepPx = (double)width / (double)(count - 1);
    const int finer = stepPx > 2.0 * kSamplePx ? (int)std::ceil(stepPx / kSamplePx) : 1;
    std::vector<double> places;
    places.reserve((size_t)count);
    for (int i = 0; i + 1 < count; ++i) {
        const bool shows = (i + 1) * stepPx >= (double)shown.getStart() && i * stepPx <= (double)shown.getEnd();
        const int parts = shows ? finer : 1;
        for (int part = 0; part < parts; ++part)
            places.push_back(((double)i + (double)part / (double)parts) / (double)(count - 1));
    }
    places.push_back(1.0);
    return places;
}

} // namespace synth::ui
