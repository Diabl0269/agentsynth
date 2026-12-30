// EQCompareLook.h -- the picture Compare adds behind the EQ window's curve: a line per compared channel and the red
// ranges where one clashes with the edited channel. It eases everything it draws, so nothing appears or leaves at
// once; painting reads its state and nothing else.
#pragma once

#include "AudioEngine/Listening/ChannelListener.h"
#include "EQCompareLabels.h"
#include "UI/Theme/Theme.h"
#include <array>
#include <optional>

namespace synth::ui {

class EQCompareLook {
public:
    static constexpr int kPoints = 512;
    static constexpr double kEaseMs = 160.0;
    static constexpr float kFloorDb = -80.0f;
    static constexpr float kHeatAlpha = 0.46f;

    struct Channel {
        juce::String id;
        juce::Colour colour;
    };
    /** The clash being pointed at: its channels stay lit, the others step back. */
    struct Hot {
        std::vector<juce::String> ids;
        float lowHz = 0.0f;
        float highHz = 0.0f;
        bool operator==(const Hot&) const = default;
    };

    /** One step of `dtMs`; every change lands at once when `animate` is false. `frame` may be null or older than
     *  `channels`. True when the picture changed. */
    bool step(const synth::ListenFrame* frame, const std::vector<Channel>& channels,
              const std::vector<CompareClashGroup>& clashes, const std::optional<Hot>& hot, double dtMs, bool animate);
    /** Nothing is drawn and nothing is on its way. */
    bool isEmpty() const noexcept { return traces_.empty() && !anyHeat_; }

    /** Draws into a plot of `w` x `h` at the origin. */
    void paint(juce::Graphics& g, float w, float h, const synth::theme::Colors& colors) const;

    /** Whether `p`, in the plot's coordinates, is on a red range. */
    bool isOnClash(juce::Point<float> p, float w, float h) const;

    /** How strongly channel `id` is drawn now, 0 to 1. */
    float traceAlpha(const juce::String& id) const;
    float heatAt(float hz) const;
    /** The outline of a measured spectrum: hills over its peaks instead of a comb of single harmonics, so several
     *  tracks can be told apart. A lone peak keeps its level. */
    static std::vector<float> outlineOf(const std::vector<float>& measuredDb);
    /** The line's opacity with this many channels drawn: many lines step back, never below a readable floor. */
    static float lineAlphaFor(int channels) noexcept;
    /** The line's thickness with `channels` drawn: thin from the third on. */
    static float lineWidthFor(float channels) noexcept;
    /** The opacity of the fill under a line, 0 from the third channel on. */
    static float fillAlphaFor(float channels) noexcept;

private:
    struct Trace {
        juce::String id;
        juce::Colour colour;
        std::vector<float> heard; // as the listener measured it
        std::vector<float> db;    // its outline, which is what is drawn
        float shown = 0.0f;
        float lit = 1.0f;
    };
    struct Ramp;
    bool takeLevels(const synth::ListenFrame* frame, const std::vector<Channel>& channels);
    bool easeTraces(const std::vector<Channel>& channels, const std::optional<Hot>& hot, const Ramp& ramp);
    bool easeHeat(const synth::ListenFrame* frame, const std::vector<CompareClashGroup>& clashes, const Ramp& ramp);
    void paintHeat(juce::Graphics& g, float w, float h, juce::Colour clash) const;
    void paintTraces(juce::Graphics& g, float w, float h) const;

    std::vector<Trace> traces_;
    std::vector<float> editedHeard_, edited_;
    std::array<float, kPoints> heat_{};
    std::array<float, kPoints> heatTopDb_{};
    bool anyHeat_ = false;
    Hot hot_; // kept while its emphasis eases out
    float hotAmount_ = 0.0f;
    float count_ = 0.0f; // the number of channels drawn, eased, so the lines thin smoothly
};

} // namespace synth::ui
