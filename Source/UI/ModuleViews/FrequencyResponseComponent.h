#pragma once

#include "FilterSpectrumAnalyser.h"
#include "FrequencyGrid.h"
#include "Modules/Filter/CustomFilterBlend.h"
#include "Modules/Filter/CustomFilterDrive.h"
#include "Modules/FilterModule.h"
#include "Modules/VisualBuffer.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {
bool isScrolledOutOfView(const juce::Component& component); // ScrolledOutOfView.h; not included, this header is wide
}

class FrequencyResponseComponent
    : public juce::Component
    , public juce::SettableTooltipClient
    , public juce::Timer {
public:
    FrequencyResponseComponent(FilterModule& filter)
        : filterModule(filter) {
        magnitudes.resize(numPoints, 0.0f);
        setTitle("Filter response");
        setDescription("Frequency response curve of the filter");
        setTooltip("Filter response: the filter's gain across 20 Hz to 20 kHz");
        // Timer starts only while showing — the Filter card hides this view by default, and a
        // free-running 30 Hz tick on every Filter instance would be wasted work (and a repaint
        // source) for a component the user has not opened.
    }

    ~FrequencyResponseComponent() override { stopTimer(); }

    void visibilityChanged() override {
        if (isVisible())
            startTimerHz(30);
        else
            stopTimer();
    }

    void setShowSpectrum(bool show) {
        showSpectrum = show;
        repaint();
    }
    bool getShowSpectrum() const { return showSpectrum; }

    // Caps peaks at kPeakCapDb, below the top of the view so the stroke, the peak dot and its frequency label stay
    // inside it at maximum resonance. Deep roll-off stays unclamped so paint can send the path below the view (no
    // horizontal floor stroke along the bottom edge).
    static float plotDb(float db) noexcept { return juce::jmin(kPeakCapDb, db); }

    // ---------- pure static helpers (unit-testable without constructing the GUI) ----------
    // The axis maths lives in synth::ui::FrequencyGrid so this view and EQCurveComponent
    // (Parametric EQ) plot on identical axes. These stay as the component's public API.

    // Returns the index of the maximum value in mags[0..numBins-1].
    // Returns -1 if numBins <= 0 or mags is nullptr.
    static int findPeakBin(const float* mags, int numBins) noexcept {
        return synth::ui::FrequencyGrid::findPeakBin(mags, numBins);
    }

    // Human-readable frequency label.
    // 100 -> "100Hz", 1000 -> "1kHz", 10000 -> "10kHz".
    // General rule: values >= 1000 are shown as "<N>kHz" (1 decimal if not integer);
    // values < 1000 are shown as "<N>Hz" (integer, no decimal).
    static juce::String formatHzLabel(float hz) { return synth::ui::FrequencyGrid::formatHzLabel(hz); }

    // Frequency (Hz) → x pixel in a log-scaled view of width `width`.
    // Mirrors freqToX() for use in unit tests (same constants: minFreq=20, maxFreq=20000).
    static float freqToXStatic(float freq, float width) noexcept {
        return synth::ui::FrequencyGrid::freqToX(freq, width);
    }

    // dB → y pixel in a view of height `height`.
    // Mirrors dbToY() for use in unit tests (same constants: minDb=-40, maxDb=70).
    static float dbToYStatic(float db, float height) noexcept {
        return synth::ui::FrequencyGrid::dbToY(db, height, minDb, maxDb);
    }

    static constexpr float minFreq = synth::ui::FrequencyGrid::kMinFreq;
    static constexpr float maxFreq = synth::ui::FrequencyGrid::kMaxFreq;
    // Asymmetric on purpose: a resonant ladder peak overshoots far above unity gain.
    static constexpr float minDb = -40.0f;
    static constexpr float maxDb = 70.0f;
    // The highest plotted level: 14 dB under the top of the view (about 19 px on the 150 px card), room for the peak
    // dot and the label above it.
    static constexpr float kPeakCapDb = 56.0f;

    // Side margin so the peak dot (3.5 px radius plus its 1 px outline) is whole at 20 Hz and 20 kHz; the whole plot
    // (grid, curve, spectrum, cutoff line, dot) shares it, so they stay aligned.
    static constexpr float kSideInset = 6.0f;
    static constexpr float kPeakDotRadius = 3.5f;
    static constexpr float kPeakLabelW = 44.0f;
    static constexpr float kPeakLabelH = 10.0f;

    /** Component x of `freq` on the plot: the shared log axis over the width less kSideInset on each side. */
    static float plotX(float freq, float width) noexcept {
        return kSideInset + synth::ui::FrequencyGrid::freqToX(freq, width - 2.0f * kSideInset);
    }

    /** The rectangles the axis labels occupy at this size (dB labels down the left edge, Hz labels along the bottom).
     */
    static std::vector<juce::Rectangle<float>> axisLabelRects(float width, float height) {
        std::vector<juce::Rectangle<float>> rects;
        for (float db : {20.0f, 0.0f, -20.0f})
            rects.emplace_back(3.0f, std::floor(dbToYStatic(db, height)) - 6.0f, 22.0f, 12.0f);
        const float labelY = std::floor(height) - 14.0f;
        rects.emplace_back(plotX(100.0f, width) + 3.0f, labelY, 30.0f, 12.0f);
        rects.emplace_back(plotX(1000.0f, width) + 3.0f, labelY, 24.0f, 12.0f);
        rects.emplace_back(plotX(10000.0f, width) - 25.0f, labelY, 28.0f, 12.0f);
        return rects;
    }

    /** Where the peak's frequency label goes: centred above the dot, inside the view, and clear of the axis labels;
     * when the dot sits at a far end under one of them, to the right (or left) of the dot instead. */
    static juce::Rectangle<float> peakLabelRect(float peakX, float peakY, float width, float height) {
        const auto avoid = axisLabelRects(width, height);
        const auto clear = [&](juce::Rectangle<float> r) {
            for (const auto& a : avoid)
                if (r.intersects(a))
                    return false;
            return true;
        };
        const auto inside = [&](juce::Rectangle<float> r) {
            return r.withX(juce::jlimit(0.0f, juce::jmax(0.0f, width - r.getWidth()), r.getX()))
                .withY(juce::jlimit(0.0f, juce::jmax(0.0f, height - r.getHeight()), r.getY()));
        };
        const float gap = kPeakDotRadius + 4.0f;
        const juce::Rectangle<float> above(peakX - kPeakLabelW * 0.5f, peakY - 14.0f, kPeakLabelW, kPeakLabelH);
        const juce::Rectangle<float> right(peakX + gap, peakY - kPeakLabelH * 0.5f, kPeakLabelW, kPeakLabelH);
        const juce::Rectangle<float> left(peakX - gap - kPeakLabelW, peakY - kPeakLabelH * 0.5f, kPeakLabelW,
                                          kPeakLabelH);
        for (const auto& candidate : {above, right, left}) {
            const auto r = inside(candidate);
            if (clear(r))
                return r;
        }
        return inside(above);
    }

    void timerCallback() override {
        if (synth::ui::isScrolledOutOfView(*this))
            return;
        // Every value is the modulated one (knob plus the last block's CV), so the curve shows what the filter does
        // now.
        float cutoff = filterModule.getCurrentCutoff();
        float resonance = filterModule.getModulatedResonance();
        float drive = filterModule.getModulatedDrive();
        int filterType = filterModule.getCurrentFilterType();

        const bool custom = filterType == FilterModule::kCustomTypeIndex;
        const CustomState customNow{filterModule.getModulatedMorphX(),
                                    filterModule.getModulatedMorphY(),
                                    filterModule.getModulatedShift(),
                                    filterModule.getModulatedDepth(),
                                    cutoff,
                                    resonance,
                                    filterModule.getCustomShapesGeneration(),
                                    filterModule.getResonanceMode()};
        if (cutoff != lastCutoff || resonance != lastResonance || drive != lastDrive || filterType != lastFilterType ||
            (custom && !(customNow == lastCustom))) {
            lastCutoff = cutoff;
            lastResonance = resonance;
            lastDrive = drive;
            lastFilterType = filterType;
            lastCustom = customNow;
            recomputeMagnitudes();
            ++recomputeCount;
            repaint();
        }

        // Update spectrum from audio data
        if (showSpectrum) {
            spectrum.analyse(filterModule.getSpectrumBuffer(), filterModule.getLastSampleRate(),
                             filterModule.isMuted() && !filterModule.isAuditionAudible());
            repaint();
        }
    }

    /** Custom type only: a double-click on the view (the card opens the shape editor on the nearest shape). */
    std::function<void()> onCustomDoubleClick;
    void mouseDoubleClick(const juce::MouseEvent&) override {
        if (lastFilterType == FilterModule::kCustomTypeIndex && onCustomDoubleClick)
            onCustomDoubleClick();
    }
    /** Test mode: the card's `filterSpectrumPeakDb` (-80 at the floor) and `filterSpectrumAtFloor`. */
    void addSpectrumTestState(juce::DynamicObject& into) const {
        const float peak = getSpectrumPeakDbForTest();
        into.setProperty("filterSpectrumPeakDb", (double)peak);
        into.setProperty("filterSpectrumAtFloor", peak <= synth::ui::FilterSpectrumAnalyser::kMinDb + 0.01f);
    }
    /** The loudest point of the spectrum, in dB (kMinDb at the floor), for tests and test mode. */
    float getSpectrumPeakDbForTest() const {
        const auto& db = spectrum.getDb();
        float peak = synth::ui::FilterSpectrumAnalyser::kMinDb;
        for (float v : db)
            peak = v > peak ? v : peak;
        return peak;
    }
    /** The smoothed spectrum points (1024 values in dB), for tests. */
    const std::vector<float>& getSpectrumDbForTest() const { return spectrum.getDb(); }
    /** How many times the curve was recomputed (and repainted for it), for tests. */
    int getRecomputeCountForTest() const { return recomputeCount; }
    /** The plotted dB at curve point `index` (of 1024), for tests. */
    float getMagnitudeDbForTest(int index) const { return magnitudes[(size_t)index]; }

    void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds().toFloat();
        float w = bounds.getWidth();
        float h = bounds.getHeight();

        juce::Colour bgColor = synth::theme::themeOf(*this).colors.bg1;
        juce::Colour gridColor = synth::theme::themeOf(*this).colors.border.withAlpha(0.4f);
        juce::Colour mutedText = synth::theme::themeOf(*this).colors.textMuted;

        // Dark background
        g.fillAll(bgColor);

        // Grid lines at 100Hz, 1kHz, 10kHz
        g.setColour(gridColor);
        for (float freq : {100.0f, 1000.0f, 10000.0f}) {
            float x = freqToX(freq, w);
            g.drawVerticalLine((int)x, 0.0f, h);
        }
        // dB horizontal grid lines at -20, 0, +20
        for (float db : {-20.0f, 0.0f, 20.0f}) {
            float y = dbToY(db, h);
            g.drawHorizontalLine((int)y, 0.0f, w);
        }
        // Hz axis labels at the vertical grid lines, along the bottom edge (3 px offset right): the card's icon toggles
        // sit over the picture's top-right corner, where the 10kHz label would read behind them.
        {
            g.setFont(juce::Font(9.5f));
            g.setColour(mutedText); // muted label colour
            const struct {
                float freq;
                const char* label;
            } hzLabels[] = {{100.0f, "100Hz"}, {1000.0f, "1kHz"}, {10000.0f, "10kHz"}};
            const int labelY = (int)h - 14;
            for (const auto& lbl : hzLabels) {
                float x = freqToX(lbl.freq, w);
                // 10kHz is the rightmost label — right-justify it so it stays inside the
                // component bounds at narrow widths; interior labels remain left-anchored.
                if (lbl.freq >= 10000.0f)
                    g.drawText(lbl.label, (int)x - 45, labelY, 48, 12, juce::Justification::right, false);
                else
                    g.drawText(lbl.label, (int)x + 3, labelY, 48, 12, juce::Justification::left, false);
            }
        }

        // dB axis labels at horizontal grid lines (left edge, vertically centred on line)
        {
            g.setFont(juce::Font(9.0f));
            g.setColour(mutedText);
            const struct {
                float db;
                const char* label;
            } dbLabels[] = {{20.0f, "+20"}, {0.0f, "0"}, {-20.0f, "-20"}};
            for (const auto& lbl : dbLabels) {
                float y = dbToY(lbl.db, h);
                g.drawText(lbl.label, 3, (int)y - 6, 28, 12, juce::Justification::left, false);
            }
        }

        // Build the path from magnitude data. Y is intentionally unclamped: once the response
        // falls past minDb the path continues below the component and is clipped by the paint
        // clip region. Clamping to h used to leave a flat "floor" stroke across the right side
        // of a resonant low-pass (and any other steep roll-off).
        juce::Path curvePath;
        juce::Path fillPath;

        bool first = true;
        for (int i = 0; i < numPoints; ++i) {
            float freq = indexToFreq(i);
            float x = freqToX(freq, w);
            float y = dbToY(magnitudes[i], h);

            if (first) {
                curvePath.startNewSubPath(x, y);
                fillPath.startNewSubPath(x, h); // bottom
                fillPath.lineTo(x, y);
                first = false;
            } else {
                curvePath.lineTo(x, y);
                fillPath.lineTo(x, y);
            }
        }

        // Close fill path
        fillPath.lineTo(freqToX(maxFreq, w), h);
        fillPath.closeSubPath();

        // Gradient fill under curve
        juce::Colour accent = synth::theme::themeOf(*this).colors.accent;
        juce::ColourGradient gradient(accent.withAlpha(0.375f), 0.0f, 0.0f, // 0x60 == 96/255 ≈ 0.375
                                      accent.withAlpha(0.063f), 0.0f, h,    // 0x10 == 16/255 ≈ 0.063
                                      false);
        g.setGradientFill(gradient);
        g.fillPath(fillPath);

        // Stroke the curve
        g.setColour(accent); // bright cyan
        g.strokePath(curvePath, juce::PathStrokeType(2.0f));

        // Resonance peak marker — filled dot + small callout at the magnitude peak
        {
            int peakBin = findPeakBin(magnitudes.data(), (int)magnitudes.size());
            if (peakBin >= 0) {
                float peakFreq = indexToFreq(peakBin);
                float peakX = freqToX(peakFreq, w);
                float peakY = juce::jlimit(0.0f, h, dbToY(magnitudes[peakBin], h));
                constexpr float dotRadius = kPeakDotRadius;
                // Filled dot in accent cyan with a dark outline for contrast
                g.setColour(bgColor);
                g.fillEllipse(peakX - dotRadius - 1.0f, peakY - dotRadius - 1.0f, (dotRadius + 1.0f) * 2.0f,
                              (dotRadius + 1.0f) * 2.0f);
                g.setColour(accent); // same accent as curve
                g.fillEllipse(peakX - dotRadius, peakY - dotRadius, dotRadius * 2.0f, dotRadius * 2.0f);
                // Peak frequency label beside the dot, clear of the axis labels and inside the view; skipped when the
                // component is narrower than the label.
                if (w >= kPeakLabelW) {
                    g.setFont(juce::Font(8.5f));
                    g.setColour(accent.withAlpha(0.8f)); // 0xcc == 204/255 ≈ 0.8
                    g.drawText(formatHzLabel(peakFreq), peakLabelRect(peakX, peakY, w, h).toNearestInt(),
                               juce::Justification::centred, false);
                }
            }
        }

        // Draw live spectrum (green) — uses its own dB range for visibility
        if (showSpectrum) {
            constexpr float specMinDb = synth::ui::FilterSpectrumAnalyser::kMinDb;
            constexpr float specMaxDb = synth::ui::FilterSpectrumAnalyser::kMaxDb;

            juce::Path specPath;
            juce::Path specFill;
            bool specFirst = true;
            for (int i = 0; i < numPoints; ++i) {
                float freq = indexToFreq(i);
                float x = freqToX(freq, w);
                // Map spectrum dB to full component height
                float normY = (spectrum.getDb()[(size_t)i] - specMaxDb) / (specMinDb - specMaxDb);
                float y = juce::jlimit(0.0f, h, normY * h);

                if (specFirst) {
                    specPath.startNewSubPath(x, y);
                    specFill.startNewSubPath(x, h);
                    specFill.lineTo(x, y);
                    specFirst = false;
                } else {
                    specPath.lineTo(x, y);
                    specFill.lineTo(x, y);
                }
            }
            specFill.lineTo(freqToX(maxFreq, w), h);
            specFill.closeSubPath();

            juce::Colour accent2 = synth::theme::themeOf(*this).colors.accent2;

            // Semi-transparent green fill
            juce::ColourGradient specGradient(accent2.withAlpha(0.188f), 0.0f, 0.0f, accent2.withAlpha(0.031f), 0.0f, h,
                                              false); // 0x30=48/255≈0.188, 0x08=8/255≈0.031
            g.setGradientFill(specGradient);
            g.fillPath(specFill);

            g.setColour(accent2.withAlpha(0.67f)); // 0xaa == 170/255 ≈ 0.67
            g.strokePath(specPath, juce::PathStrokeType(1.0f));
        }

        // Cutoff frequency marker (in Custom, where the resonant bell sits)
        float cutoffX = freqToX(lastCutoff, w);
        g.setColour(accent.withAlpha(0.25f)); // 0x40 == 64/255 ≈ 0.25
        g.drawVerticalLine((int)cutoffX, 0.0f, h);
    }

private:
    FilterModule& filterModule;
    std::vector<float> magnitudes;
    static constexpr int numPoints = 1024;
    static constexpr int kNotchTypeIndex = 6;

    float lastCutoff = 0.0f;
    float lastResonance = 0.0f;
    float lastDrive = 0.0f;
    int lastFilterType = -1;
    int recomputeCount = 0;
    struct CustomState {
        float morphX = -1.0f, morphY = -1.0f, shift = 0.0f, depth = 0.0f, cutoff = 0.0f, resonance = 0.0f;
        int generation = -1;
        synth::customfilter::ResonanceMode mode = synth::customfilter::ResonanceMode::Peak;
        bool operator==(const CustomState&) const = default;
    } lastCustom;

    // Spectrum analyzer
    bool showSpectrum = false;
    synth::ui::FilterSpectrumAnalyser spectrum;
    static_assert(FilterModule::kSpectrumSamples == synth::ui::FilterSpectrumAnalyser::kFftSize);

    float indexToFreq(int i) const { return synth::ui::FrequencyGrid::indexToFreq(i, numPoints); }

    float freqToX(float freq, float width) const { return plotX(freq, width); }

    // 0 at top (maxDb), height at bottom (minDb)
    float dbToY(float db, float height) const { return synth::ui::FrequencyGrid::dbToY(db, height, minDb, maxDb); }

    void recomputeMagnitudes() {
        float cutoff = lastCutoff;
        float resonance = lastResonance;
        int filterType = lastFilterType;

        if (filterType == FilterModule::kCustomTypeIndex) {
            // The drawn shapes blended at the morph cursor, shifted (Shift and Cutoff), scaled, then given the
            // resonant bell: what the kernel is designed from.
            const auto db = synth::customfilter::responseGridDb(
                filterModule.getCustomShapes(), lastCustom.morphX, lastCustom.morphY, lastCustom.shift,
                lastCustom.depth, lastCustom.cutoff, lastCustom.resonance, lastCustom.mode);
            for (int i = 0; i < numPoints; ++i)
                magnitudes[(size_t)i] = plotDb(db[(size_t)i]);
            return;
        }

        if (cutoff < 20.0f)
            cutoff = 20.0f;

        float Q = 0.707f + resonance * 15.0f;
        // The ladder types (all but Notch) raise their level with Drive below the saturation (the Drive stage's
        // small-signal gain); Notch ignores it.
        const float driveDb = filterType == kNotchTypeIndex
                                  ? 0.0f
                                  : 20.0f * std::log10(synth::customfilterdrive::smallSignalGain(lastDrive));

        for (int i = 0; i < numPoints; ++i) {
            float freq = indexToFreq(i);
            float mag = computeMagnitude(freq, cutoff, Q, filterType);
            float db = 20.0f * std::log10(std::max(mag, 0.0001f)) + driveDb;
            magnitudes[i] = plotDb(db);
        }
    }

    float computeMagnitude(float freq, float cutoff, float Q, int filterType) const {
        float w = freq / cutoff;
        float w2 = w * w;
        float invQ = 1.0f / Q;
        float denom2 = (1.0f - w2) * (1.0f - w2) + w2 * invQ * invQ;
        float denom = std::sqrt(denom2);

        switch (filterType) {
        case 0: // LPF24
        {
            float lpf12 = 1.0f / denom;
            return lpf12 * lpf12;
        }
        case 1: // LPF12
            return 1.0f / denom;
        case 2: // HPF24
        {
            float hpf12 = w2 / denom;
            return hpf12 * hpf12;
        }
        case 3: // HPF12
            return w2 / denom;
        case 4: // BPF24
        {
            float bpf12 = (w * invQ) / denom;
            return bpf12 * bpf12;
        }
        case 5: // BPF12
            return (w * invQ) / denom;
        case 6: // Notch
            return std::abs(1.0f - w2) / denom;
        default:
            return 1.0f;
        }
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FrequencyResponseComponent)
};
