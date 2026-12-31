// ClipLoudMark.cpp -- see the header.

#include "ClipLoudMark.h"
#include "Timeline/FadeCurve.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
float loudestOf(const std::pair<float, float>& column) {
    return std::max(std::abs(column.first), std::abs(column.second));
}
constexpr float kTintAtFullScale = 0.35f; // so a part only just over still reads
} // namespace

ClipLevelAlong ClipLevelAlong::of(const synth::Clip& clip) {
    ClipLevelAlong level;
    level.gain = std::pow(10.0, clip.gainDb / 20.0);
    if (clip.lengthBeats > 0.0) {
        level.fadeIn = clip.fadeInBeats / clip.lengthBeats;
        level.fadeOut = clip.fadeOutBeats / clip.lengthBeats;
    }
    level.curveIn = clip.fadeInCurve;
    level.curveOut = clip.fadeOutCurve;
    return level;
}

double ClipLevelAlong::at(double share) const {
    double now = gain;
    if (fadeIn > 0.0)
        now *= synth::fadeCurveGain(share / fadeIn, curveIn);
    if (fadeOut > 0.0)
        now *= synth::fadeCurveGain((1.0 - share) / fadeOut, curveOut);
    return now;
}

std::vector<float> loudEdgeStrengths(const std::vector<std::pair<float, float>>& columns, int firstColumn, int width,
                                     const ClipLevelAlong& level) {
    std::vector<float> lit(columns.size(), 0.0f);
    for (std::size_t i = 0; i < columns.size(); ++i) {
        const double plays =
            (double)loudestOf(columns[i]) * level.at(((double)firstColumn + (double)i + 0.5) / (double)width);
        if (!(plays > 1.0))
            continue;
        const float own = std::min(1.0f, (float)(20.0 * std::log10(plays)) / kLoudEdgeFullDb);
        const int last = (int)columns.size() - 1;
        for (int j = std::max(0, (int)i - kLoudEdgeReach); j <= std::min(last, (int)i + kLoudEdgeReach); ++j) {
            const int past = std::max(0, std::abs(j - (int)i) - kLoudEdgeSolidPx);
            const float reach = 1.0f - (float)past / (float)(kLoudEdgeFeatherPx + 1);
            lit[(std::size_t)j] = std::max(lit[(std::size_t)j], own * reach);
        }
    }
    return lit;
}

juce::Path overLevelArea(juce::Rectangle<int> bounds, int x0, int x1, const WaveformLevel& drawn,
                         const ClipLevelAlong& level) {
    juce::Path area;
    if (x1 <= x0 || bounds.isEmpty())
        return area;
    const float midY = (float)bounds.getCentreY();
    const float half = (float)bounds.getHeight() * 0.5f;
    // A sample plays at full scale when it is 1 / level; at silence, none does.
    const auto reachAt = [&](int x) {
        const double now = level.at(((double)(x - bounds.getX())) / (double)bounds.getWidth());
        return now > 1.0 ? std::min(half, drawn((float)(1.0 / now)) * half) : half;
    };
    for (const float side : {-1.0f, 1.0f}) {
        const float edge = midY + side * (half + 1.0f); // past the clip's edge: the caller's clip region cuts it
        area.startNewSubPath((float)x0, edge);
        for (int x = x0; x <= x1; ++x) {
            const float reach = reachAt(x);
            area.lineTo((float)x, reach >= half ? edge : midY + side * reach);
        }
        area.lineTo((float)x1, edge);
        area.closeSubPath();
    }
    return area;
}

juce::Path overLevelBarArea(juce::Rectangle<int> bounds, const std::vector<std::pair<float, float>>& columns,
                            const WaveformLevel& drawn, const ClipLevelAlong& level) {
    float peak = 0.0f;
    double plays = 0.0;
    for (std::size_t i = 0; i < columns.size(); ++i) {
        const float own = loudestOf(columns[i]);
        peak = std::max(peak, own);
        plays = std::max(plays, (double)own * level.at(((double)i + 0.5) / (double)columns.size()));
    }
    juce::Path area;
    if (!(plays > 1.0))
        return area;
    const float reach = drawn((float)((double)peak / plays)) * (float)bounds.getHeight() * 0.5f;
    const auto body = bounds.toFloat();
    const float midY = (float)bounds.getCentreY();
    area.addRectangle(body.withBottom(midY - reach));
    area.addRectangle(body.withTop(midY + reach));
    return area;
}

juce::ColourGradient overLevelTint(juce::Rectangle<int> bounds, juce::Colour ink, const WaveformLevel& drawn) {
    const auto body = bounds.toFloat();
    juce::ColourGradient tint(ink, body.getX(), body.getY(), ink, body.getX(), body.getBottom(), false);
    const double band = std::clamp(0.5 * (1.0 - (double)drawn.fullScaleHeight()), 0.001, 0.499);
    tint.addColour(band, ink.withMultipliedAlpha(kTintAtFullScale));
    tint.addColour(1.0 - band, ink.withMultipliedAlpha(kTintAtFullScale));
    return tint;
}

void paintLoudEdge(juce::Graphics& g, juce::Rectangle<float> body, float corner, float lineWidth, int x,
                   const std::vector<float>& strengths, juce::Colour ink) {
    if (std::none_of(strengths.begin(), strengths.end(), [](float s) { return s > 0.0f; }))
        return;
    const float width = std::min(lineWidth, kLoudEdgeMaxWidth);
    juce::Path outline;
    outline.addRoundedRectangle(body, corner);
    juce::Path line;
    juce::PathStrokeType(width).createStrokedPath(line, outline);
    juce::Graphics::ScopedSaveState state(g);
    if (!g.reduceClipRegion(line))
        return;
    // Only the outline's top and bottom, its corners included: never its sides.
    const float depth = corner + width;
    for (std::size_t from = 0; from < strengths.size();) {
        std::size_t to = from + 1;
        while (to < strengths.size() && strengths[to] == strengths[from])
            ++to;
        if (strengths[from] > 0.0f) {
            g.setColour(ink.withMultipliedAlpha(strengths[from] * kLoudEdgeAlpha));
            const auto run = juce::Rectangle<float>((float)x + (float)from, 0.0f, (float)(to - from), depth);
            g.fillRect(run.withY(body.getY() - width * 0.5f));
            g.fillRect(run.withY(body.getBottom() + width * 0.5f - depth));
        }
        from = to;
    }
}

} // namespace synth::ui
