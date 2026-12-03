#pragma once

#include "AI/SongSteps/SongSteps.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth {

// What a finished song card shows under its name (docs/ai/chat-component.md#the-song-card): three pills (tempo, key,
// track count), the sections as one strip whose fill follows each section's energy, and one dot per track in the
// colour the timeline gives that track.
class SongCardSummary : public juce::Component {
public:
    static constexpr int kPillHeight = 20;
    static constexpr int kPillGap = 6;
    static constexpr int kStripHeight = 8;
    static constexpr int kDotSize = 9;

    SongCardSummary();

    void setPlan(const songsteps::SongPlan& plan);

    /** The height this needs at `width`: the pills wrap onto a second row when they do not fit. */
    int heightFor(int width) const;

    void paint(juce::Graphics& g) override;

    // Test hooks.
    juce::StringArray pillTexts() const { return pills_; }
    /** Each section's fill strength (0.25 for energy 1 up to 1 for energy 5), in order. */
    std::vector<float> sectionStrengths() const;
    /** Each section's share of the strip width, in order (they add up to 1). */
    std::vector<float> sectionShares() const;
    std::vector<juce::Colour> trackDotColours() const { return dots_; }

private:
    struct Section {
        int bars = 1;
        int energy = 1;
    };
    static float strengthOf(int energy);
    std::vector<juce::Rectangle<int>> pillRects(int width) const;
    int stripY(int width) const;

    juce::StringArray pills_;
    std::vector<Section> sections_;
    std::vector<juce::Colour> dots_;
};

} // namespace synth
