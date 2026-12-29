#pragma once

#include "AI/SongSteps/SongSteps.h"
#include "SongSectionDetails.h"
#include "SongSectionStrip.h"
#include "SongTrackDots.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth {

// What a finished song card shows under its name (docs/ai/chat-component.md#the-song-card): three pills (tempo, key,
// track count), the sections as one strip whose fill follows each section's energy, and one dot per track in the
// colour the timeline gives that track. A section's details open between the strip and the dots.
class SongCardSummary : public juce::Component {
public:
    static constexpr int kPillHeight = 20;
    static constexpr int kPillGap = 6;
    /** The clear room on each side inside the component, so a ringed dot is not clipped; the owner widens it by this.
     */
    static constexpr int kSideRoom = (SongTrackDots::kCell - SongTrackDots::kDotSize) / 2;

    SongCardSummary();

    void setPlan(const songsteps::SongPlan& plan);
    void setTrackColourLookup(SongTrackDots::ColourLookup lookup) { trackDots_.setColourLookup(std::move(lookup)); }

    /** The height this needs for content `width` wide: the pills wrap onto a second row when they do not fit. */
    int heightFor(int width) const;

    /** The height changed (a section's details opened or closed). */
    std::function<void()> onLayoutChanged;
    SongSectionDetails& sectionDetails() { return details_; }

    void paint(juce::Graphics& g) override;
    void resized() override;

    // Test hooks.
    juce::StringArray pillTexts() const { return pills_; }
    /** Each section's fill strength (0.25 for energy 1 up to 1 for energy 5), in order. */
    std::vector<float> sectionStrengths() const;
    /** Each section's share of the strip width, in order (they add up to 1). */
    std::vector<float> sectionShares() const;
    std::vector<juce::Colour> trackDotColours() const;
    SongSectionStrip& sectionStrip() { return strip_; }
    SongTrackDots& trackDots() { return trackDots_; }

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
    SongSectionStrip strip_{SongSectionStrip::Look::Bar};
    SongSectionDetails details_{strip_};
    SongTrackDots trackDots_;
};

} // namespace synth
