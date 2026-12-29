#include "EQCompareLook.h"
#include "UI/ModuleViews/FrequencyGrid.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kEdgeShare = 0.28f; // of a range's width: how far its red fades in from either side
constexpr float kOthersLit = 0.3f;  // a channel that is not in the clash being pointed at
constexpr float kOtherHeat = 0.35f; // the same for the red ranges
constexpr int kOutlineReach = 9;    // points to either side, about a sixth of an octave
constexpr float kSilentDb = EQCompareLook::kFloorDb + 0.5f;

float indexOf(float hz) {
    return FrequencyGrid::freqToX(juce::jlimit(FrequencyGrid::kMinFreq, FrequencyGrid::kMaxFreq, hz),
                                  (float)(EQCompareLook::kPoints - 1));
}

float yFor(float db, float h) {
    return FrequencyGrid::dbToY(juce::jlimit(EQCompareLook::kFloorDb, 0.0f, db), h, EQCompareLook::kFloorDb, 0.0f);
}

// 0 at the range's edges, 1 over its middle.
float rangeShape(float index, float low, float high) {
    if (index < low || index > high)
        return 0.0f;
    const float edge = std::max(1.0f, (high - low) * kEdgeShare);
    return std::min({1.0f, (index - low + 1.0f) / edge, (high - index + 1.0f) / edge});
}
} // namespace

struct EQCompareLook::Ramp {
    float step = 1.0f; // the most a value moves now

    /** Moves `value` toward `target`; true when it moved. */
    bool operator()(float& value, float target) const {
        if (value == target)
            return false;
        value = value < target ? std::min(target, value + step) : std::max(target, value - step);
        return true;
    }
};

std::vector<float> EQCompareLook::outlineOf(const std::vector<float>& measuredDb) {
    const int count = (int)measuredDb.size();
    // The highest level in reach, then two running averages: flat tops over the peaks, round shoulders beside them.
    std::vector<float> highest(measuredDb.size()), rounded(measuredDb.size());
    for (int i = 0; i < count; ++i)
        highest[(size_t)i] = *std::max_element(measuredDb.begin() + std::max(0, i - kOutlineReach),
                                               measuredDb.begin() + std::min(count, i + kOutlineReach + 1));
    constexpr int kHalf = kOutlineReach / 2;
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < count; ++i) {
            float sum = 0.0f;
            for (int k = i - kHalf; k <= i + kHalf; ++k)
                sum += highest[(size_t)juce::jlimit(0, count - 1, k)];
            rounded[(size_t)i] = sum / (float)(2 * kHalf + 1);
        }
        std::swap(highest, rounded);
    }
    return highest;
}

float EQCompareLook::lineAlphaFor(int channels) noexcept {
    return juce::jlimit(0.45f, 0.95f, 0.95f - 0.06f * (float)(channels - 2));
}

bool EQCompareLook::step(const synth::ListenFrame* frame, const std::vector<Channel>& channels,
                         const std::vector<CompareClashGroup>& clashes, const std::optional<Hot>& hot, double dtMs,
                         bool animate) {
    const Ramp ramp{animate ? (float)(dtMs / kEaseMs) : 1.0f};
    bool changed = takeLevels(frame, channels);
    changed = easeTraces(channels, hot, ramp) || changed;
    changed = easeHeat(frame, clashes, ramp) || changed;
    if (hot && !(*hot == hot_)) {
        hot_ = *hot;
        changed = true;
    }
    return ramp(hotAmount_, hot ? 1.0f : 0.0f) || changed;
}

bool EQCompareLook::takeLevels(const synth::ListenFrame* frame, const std::vector<Channel>& channels) {
    bool changed = false;
    for (const auto& channel : channels) {
        auto trace = std::find_if(traces_.begin(), traces_.end(), [&](const Trace& t) { return t.id == channel.id; });
        if (trace == traces_.end()) {
            traces_.push_back({channel.id, channel.colour, {}, {}, 0.0f, 1.0f});
            trace = std::prev(traces_.end());
        }
        changed = changed || trace->colour != channel.colour;
        trace->colour = channel.colour;
        if (frame == nullptr)
            continue;
        for (const auto& heard : frame->compared)
            if (heard.id == channel.id && heard.pointsDb != trace->heard) {
                trace->heard = heard.pointsDb;
                trace->db = outlineOf(trace->heard);
                changed = true;
            }
    }
    if (frame != nullptr && frame->edited.pointsDb != editedHeard_) {
        editedHeard_ = frame->edited.pointsDb;
        edited_ = outlineOf(editedHeard_);
    }
    return changed;
}

bool EQCompareLook::easeTraces(const std::vector<Channel>& channels, const std::optional<Hot>& hot, const Ramp& ramp) {
    bool changed = false;
    for (auto& trace : traces_) {
        const bool wanted = !trace.db.empty() && std::any_of(channels.begin(), channels.end(),
                                                             [&](const Channel& c) { return c.id == trace.id; });
        const bool lit = !hot || std::find(hot->ids.begin(), hot->ids.end(), trace.id) != hot->ids.end();
        changed = ramp(trace.shown, wanted ? 1.0f : 0.0f) || changed;
        changed = ramp(trace.lit, lit ? 1.0f : kOthersLit) || changed;
    }
    std::erase_if(traces_, [&](const Trace& trace) {
        return trace.shown <= 0.0f &&
               std::none_of(channels.begin(), channels.end(), [&](const Channel& c) { return c.id == trace.id; });
    });
    const Ramp counting{ramp.step >= 1.0f ? 1000.0f
                                          : ramp.step * std::max(1.0f, std::abs((float)channels.size() - count_))};
    return counting(count_, (float)channels.size()) || changed;
}

bool EQCompareLook::easeHeat(const synth::ListenFrame* frame, const std::vector<CompareClashGroup>& clashes,
                             const Ramp& ramp) {
    std::array<float, kPoints> target{};
    if (frame != nullptr && edited_.size() == (size_t)kPoints)
        for (const auto& clash : clashes) {
            const float low = indexOf(clash.lowHz), high = indexOf(clash.highHz);
            for (int i = (int)std::floor(low); i <= std::min(kPoints - 1, (int)std::ceil(high)); ++i) {
                const float value = rangeShape((float)i, low, high) * (0.5f + 0.5f * clash.strength);
                if (value <= 0.0f)
                    continue;
                float loudest = kFloorDb;
                for (const auto& trace : traces_)
                    if (trace.db.size() == (size_t)kPoints &&
                        std::find(clash.ids.begin(), clash.ids.end(), trace.id) != clash.ids.end())
                        loudest = std::max(loudest, trace.db[(size_t)i]);
                // Up to where both are: the lower of the two.
                const float top = std::min(loudest, edited_[(size_t)i]);
                heatTopDb_[(size_t)i] = target[(size_t)i] > 0.0f ? std::max(heatTopDb_[(size_t)i], top) : top;
                target[(size_t)i] = std::max(target[(size_t)i], value);
            }
        }
    bool changed = false;
    anyHeat_ = false;
    for (int i = 0; i < kPoints; ++i) {
        changed = ramp(heat_[(size_t)i], target[(size_t)i]) || changed;
        anyHeat_ = anyHeat_ || heat_[(size_t)i] > 0.0f;
    }
    return changed;
}

void EQCompareLook::paint(juce::Graphics& g, float w, float h, const synth::theme::Colors& colors) const {
    if (w <= 0.0f || h <= 0.0f)
        return;
    if (anyHeat_)
        paintHeat(g, w, h, colors.error);
    paintTraces(g, w, h);
}

// One filled shape per run of red, all in one gradient across the plot, so ranges that meet blend instead of stacking.
void EQCompareLook::paintHeat(juce::Graphics& g, float w, float h, juce::Colour clash) const {
    const float hotLow = indexOf(hot_.lowHz), hotHigh = indexOf(hot_.highHz);
    const auto isHot = [&](int i) { return (float)i >= hotLow && (float)i <= hotHigh; };
    const auto alphaAt = [&](int i) {
        const float dimmed = isHot(i) ? 1.0f : 1.0f - (1.0f - kOtherHeat) * hotAmount_;
        return kHeatAlpha * heat_[(size_t)i] * dimmed;
    };
    const auto xAt = [w](int i) { return w * (float)i / (float)(kPoints - 1); };

    juce::ColourGradient red(clash.withAlpha(alphaAt(0)), 0.0f, 0.0f, clash.withAlpha(alphaAt(kPoints - 1)), w, 0.0f,
                             false);
    for (int i = 4; i < kPoints - 1; i += 4)
        red.addColour((double)i / (kPoints - 1), clash.withAlpha(alphaAt(i)));

    juce::Path fill, edge;
    bool open = false, edgeOpen = false;
    for (int i = 0; i < kPoints; ++i) {
        const float x = xAt(i), y = yFor(heatTopDb_[(size_t)i], h);
        if (heat_[(size_t)i] > 0.0f) {
            if (!open)
                fill.startNewSubPath(x, h);
            fill.lineTo(x, y);
            open = true;
        }
        if (open && (heat_[(size_t)i] <= 0.0f || i == kPoints - 1)) {
            fill.lineTo(xAt(heat_[(size_t)i] > 0.0f ? i : i - 1), h);
            fill.closeSubPath();
            open = false;
        }
        const bool onEdge = hotAmount_ > 0.0f && isHot(i) && heat_[(size_t)i] > 0.0f;
        if (onEdge && edgeOpen)
            edge.lineTo(x, y);
        else if (onEdge)
            edge.startNewSubPath(x, y);
        edgeOpen = onEdge;
    }
    g.setGradientFill(red);
    g.fillPath(fill);
    g.setColour(clash.withAlpha(hotAmount_));
    g.strokePath(edge, juce::PathStrokeType(1.5f));
}

// Two channels get a faint fill; from three on only thin lines, so the curve in front stays the loudest thing.
float EQCompareLook::lineWidthFor(float channels) noexcept {
    return 1.5f - 0.4f * juce::jlimit(0.0f, 1.0f, channels - 2.0f);
}

float EQCompareLook::fillAlphaFor(float channels) noexcept {
    return 0.10f * (1.0f - juce::jlimit(0.0f, 1.0f, channels - 2.0f));
}

void EQCompareLook::paintTraces(juce::Graphics& g, float w, float h) const {
    const float width = lineWidthFor(count_);
    const float fill = fillAlphaFor(count_);
    const float lineAlpha = lineAlphaFor(juce::roundToInt(std::max(2.0f, count_)));
    const int stride = std::max(1, (int)std::floor((float)kPoints / std::max(1.0f, w)));
    for (const auto& trace : traces_) {
        const float alpha = trace.shown * trace.lit;
        if (alpha <= 0.0f || trace.db.size() != (size_t)kPoints ||
            *std::max_element(trace.db.begin(), trace.db.end()) <= kSilentDb)
            continue;
        juce::Path line;
        line.preallocateSpace(kPoints * 3 + 12);
        for (int i = 0; i < kPoints; i += stride) {
            const float x = w * (float)i / (float)(kPoints - 1), y = yFor(trace.db[(size_t)i], h);
            if (i == 0)
                line.startNewSubPath(x, y);
            else
                line.lineTo(x, y);
        }
        if (fill > 0.0f) {
            auto body = line;
            body.lineTo(w, h);
            body.lineTo(0.0f, h);
            body.closeSubPath();
            g.setColour(trace.colour.withAlpha(fill * alpha));
            g.fillPath(body);
        }
        g.setColour(trace.colour.withAlpha(lineAlpha * alpha));
        g.strokePath(line, juce::PathStrokeType(width));
    }
}

bool EQCompareLook::isOnClash(juce::Point<float> p, float w, float h) const {
    if (w <= 0.0f || p.x < 0.0f || p.x > w || p.y > h)
        return false;
    const auto i = (size_t)juce::jlimit(0, kPoints - 1, juce::roundToInt(p.x / w * (float)(kPoints - 1)));
    return heat_[i] > 0.15f && p.y >= yFor(heatTopDb_[i], h);
}

float EQCompareLook::traceAlpha(const juce::String& id) const {
    for (const auto& trace : traces_)
        if (trace.id == id)
            return trace.shown;
    return 0.0f;
}

float EQCompareLook::heatAt(float hz) const { return heat_[(size_t)juce::roundToInt(indexOf(hz))]; }

} // namespace synth::ui
